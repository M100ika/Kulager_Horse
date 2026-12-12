// Логика канала мотора: режимы, траектории, ограничение момента,
// заклинивание, предел позиции, статистика. pio test -e native.

#include <math.h>
#include <unity.h>

#include "motor_channel.h"

using mc::kDeg;

namespace {

ak80::Feedback at(float position, float torque = 0.0f) {
  ak80::Feedback fb = {};
  fb.motor_id = 1;
  fb.position = position;
  fb.torque = torque;
  fb.has_diag = true;
  fb.temperature_c = 30;
  return fb;
}

mc::Channel enabled_at(float position) {
  mc::Channel ch;
  ch.on_feedback(at(position));
  ch.enable();
  return ch;
}

// Идеальный мотор: вал сразу приходит в уставку. Возвращает время, мс.
uint32_t run_ideal(mc::Channel& ch, uint32_t from_ms, uint32_t for_ms) {
  uint32_t t = from_ms;
  for (; t < from_ms + for_ms; t += 5) {
    const ak80::Command cmd = ch.tick(t, 0.005f);
    ch.on_feedback(at(cmd.p_des));
  }
  return t;
}

int count_events(mc::Channel& ch, mc::EventType type, mc::Event* last) {
  int n = 0;
  mc::Event e;
  while (ch.pop_event(e)) {
    if (e.type == type) {
      n++;
      if (last) *last = e;
    }
  }
  return n;
}

}  // namespace

void setUp() {}
void tearDown() {}

static void test_new_channel_is_off_and_enable_releases() {
  mc::Channel ch;
  TEST_ASSERT_EQUAL(mc::Mode::kOff, ch.mode());
  TEST_ASSERT_FALSE(ch.enabled());
  ch.on_feedback(at(1.0f));
  ch.enable();
  TEST_ASSERT_EQUAL(mc::Mode::kLimp, ch.mode());
  TEST_ASSERT_FLOAT_WITHIN(1e-6f, 1.0f, ch.p_ref());
  const ak80::Command cmd = ch.tick(0, 0.005f);
  TEST_ASSERT_EQUAL_FLOAT(0.0f, cmd.kp);
  TEST_ASSERT_EQUAL_FLOAT(0.0f, cmd.kd);
  TEST_ASSERT_EQUAL_FLOAT(0.0f, cmd.t_ff);
}

static void test_motion_requires_enabled_motor() {
  mc::Channel ch;
  TEST_ASSERT_EQUAL(mc::Status::kNotEnabled, ch.move_to(0.5f, 0));
  TEST_ASSERT_EQUAL(mc::Status::kNotEnabled, ch.hold());
  TEST_ASSERT_EQUAL(mc::Status::kNotEnabled, ch.velocity(1.0f));
  TEST_ASSERT_EQUAL(mc::Status::kNotEnabled, ch.cycle(0.5f, 1, 0));
}

static void test_target_outside_soft_limit_is_rejected() {
  mc::Channel ch = enabled_at(0.0f);
  TEST_ASSERT_EQUAL(mc::Status::kOutOfRange, ch.move_to(12.5f, 0));
  ch.on_feedback(at(11.0f));
  TEST_ASSERT_EQUAL(mc::Status::kOutOfRange, ch.move_by(2.0f, 0));
  TEST_ASSERT_EQUAL(mc::Status::kOutOfRange, ch.cycle(-30.0f, 1, 0));
}

static void test_move_duration_follows_speed_and_accel() {
  // 90° при 90 °/с и 180 °/с²: оба предела дают T = π/2 с.
  mc::Channel ch = enabled_at(0.0f);
  TEST_ASSERT_EQUAL(mc::Status::kOk, ch.move_to(90.0f * kDeg, 0));
  TEST_ASSERT_EQUAL(mc::Mode::kMove, ch.mode());
  TEST_ASSERT_UINT32_WITHIN(2, 1571, ch.move_duration_ms());
}

static void test_move_midpoint_and_finish() {
  mc::Channel ch = enabled_at(0.0f);
  ch.move_to(90.0f * kDeg, 0);
  const uint32_t half = ch.move_duration_ms() / 2;
  ch.on_feedback(at(45.0f * kDeg));  // вал успевает, ограничение не срабатывает
  ak80::Command cmd = ch.tick(half, 0.005f);
  TEST_ASSERT_FLOAT_WITHIN(0.01f, 45.0f * kDeg, cmd.p_des);
  TEST_ASSERT_TRUE(cmd.v_des > 0.0f);

  run_ideal(ch, 0, ch.move_duration_ms() + 600);
  mc::Event e;
  TEST_ASSERT_EQUAL(1, count_events(ch, mc::EventType::kMoveDone, &e));
  TEST_ASSERT_EQUAL(mc::Mode::kHold, ch.mode());
  TEST_ASSERT_FLOAT_WITHIN(1e-4f, 90.0f * kDeg, ch.p_ref());
  TEST_ASSERT_FLOAT_WITHIN(1e-4f, 0.0f, e.move.err);
  TEST_ASSERT_EQUAL_UINT16(0, e.move.legs);
  TEST_ASSERT_EQUAL_UINT16(1, ch.stats().moves.n);
}

static void test_short_move_has_minimum_duration() {
  mc::Channel ch = enabled_at(0.0f);
  ch.move_to(0.1f * kDeg, 0);
  TEST_ASSERT_EQUAL_UINT32(200, ch.move_duration_ms());
}

static void test_move_by_is_relative_to_reference() {
  mc::Channel ch = enabled_at(0.2f);
  TEST_ASSERT_EQUAL(mc::Status::kOk, ch.move_by(0.3f, 0));
  run_ideal(ch, 0, ch.move_duration_ms() + 600);
  TEST_ASSERT_FLOAT_WITHIN(1e-4f, 0.5f, ch.p_ref());
}

static void test_torque_limit_pulls_setpoint_to_shaft() {
  // kp 30, maxt 15: уставка не дальше 0,5 рад от вала.
  mc::Channel ch = enabled_at(0.0f);
  ch.move_to(5.0f, 0);
  const ak80::Command cmd = ch.tick(2000, 0.005f);  // вал стоит в нуле
  TEST_ASSERT_FLOAT_WITHIN(1e-4f, 0.5f, cmd.p_des);
  TEST_ASSERT_EQUAL_FLOAT(0.0f, cmd.v_des);
  TEST_ASSERT_EQUAL_UINT32(1, ch.stats().clamps);
}

static void test_stall_releases_shaft() {
  mc::Channel ch = enabled_at(0.0f);
  ch.move_to(5.0f, 0);
  ak80::Command cmd = {};
  for (int i = 0; i < 100; i++) cmd = ch.tick(2000 + 5 * i, 0.005f);
  TEST_ASSERT_EQUAL(mc::Mode::kLimp, ch.mode());
  TEST_ASSERT_EQUAL_FLOAT(0.0f, cmd.kp);
  TEST_ASSERT_EQUAL(1, count_events(ch, mc::EventType::kStall, nullptr));
}

static void test_velocity_ramps_with_accel() {
  mc::Channel ch = enabled_at(0.0f);
  TEST_ASSERT_EQUAL(mc::Status::kOk, ch.velocity(90.0f * kDeg));
  const ak80::Command cmd = ch.tick(0, 0.01f);
  // 180 °/с² за 10 мс: 1,8 °/с.
  TEST_ASSERT_FLOAT_WITHIN(1e-4f, 1.8f * kDeg, cmd.v_des);
  TEST_ASSERT_EQUAL(mc::Mode::kVel, ch.mode());
}

static void test_velocity_brakes_before_soft_limit() {
  mc::Channel ch = enabled_at(11.99f);
  ch.velocity(90.0f * kDeg);
  run_ideal(ch, 0, 2000);
  TEST_ASSERT_TRUE(ch.p_ref() <= 12.0f);
  TEST_ASSERT_EQUAL(1, count_events(ch, mc::EventType::kLimitBrake, nullptr));
}

static void test_cycle_runs_all_legs_then_reports() {
  mc::Channel ch = enabled_at(0.0f);
  TEST_ASSERT_EQUAL(mc::Status::kOk, ch.cycle(10.0f * kDeg, 2, 0));
  run_ideal(ch, 0, 8000);
  mc::Event e;
  int moves = 0;
  int cycles = 0;
  while (ch.pop_event(e)) {
    if (e.type == mc::EventType::kMoveDone) {
      moves++;
      TEST_ASSERT_EQUAL_UINT16(4, e.move.legs);
      TEST_ASSERT_EQUAL_UINT16(moves, e.move.leg);
    } else if (e.type == mc::EventType::kCycleDone) {
      cycles++;
      TEST_ASSERT_EQUAL_UINT16(4, e.cycle.n);
    }
  }
  TEST_ASSERT_EQUAL(4, moves);
  TEST_ASSERT_EQUAL(1, cycles);
  TEST_ASSERT_FLOAT_WITHIN(1e-4f, 0.0f, ch.p_ref());
}

static void test_release_cancels_cycle() {
  mc::Channel ch = enabled_at(0.0f);
  ch.cycle(10.0f * kDeg, 5, 0);
  ch.release();
  TEST_ASSERT_EQUAL(mc::Mode::kLimp, ch.mode());
  run_ideal(ch, 0, 3000);
  TEST_ASSERT_EQUAL(0, count_events(ch, mc::EventType::kMoveDone, nullptr));
}

static void test_hold_takes_shaft_position() {
  mc::Channel ch = enabled_at(0.0f);
  ch.on_feedback(at(0.7f));
  TEST_ASSERT_EQUAL(mc::Status::kOk, ch.hold());
  TEST_ASSERT_EQUAL(mc::Mode::kHold, ch.mode());
  TEST_ASSERT_FLOAT_WITHIN(1e-6f, 0.7f, ch.p_ref());
}

static void test_feedback_updates_maxima() {
  mc::Channel ch = enabled_at(0.0f);
  ch.on_feedback(at(0.0f, -3.5f));
  TEST_ASSERT_FLOAT_WITHIN(1e-6f, 3.5f, ch.stats().torque_abs_max);
  TEST_ASSERT_EQUAL_INT16(30, ch.stats().temp_max);
  ch.reset_stats();
  TEST_ASSERT_EQUAL_FLOAT(0.0f, ch.stats().torque_abs_max);
}

static void test_disable_turns_off() {
  mc::Channel ch = enabled_at(0.0f);
  ch.hold();
  ch.disable();
  TEST_ASSERT_EQUAL(mc::Mode::kOff, ch.mode());
  ch.release();
  TEST_ASSERT_EQUAL(mc::Mode::kOff, ch.mode());
}

static void test_position_control_refused_outside_range() {
  // Вал повернули рукой за предел: позиция в ответе может быть неверной,
  // удержание по ней дёрнуло бы вал.
  mc::Channel ch = enabled_at(12.2f);
  TEST_ASSERT_EQUAL(mc::Status::kShaftOutOfRange, ch.hold());
  TEST_ASSERT_EQUAL(mc::Status::kShaftOutOfRange, ch.move_to(0.0f, 0));
  TEST_ASSERT_EQUAL(mc::Status::kShaftOutOfRange, ch.velocity(-1.0f));
  TEST_ASSERT_EQUAL(mc::Mode::kLimp, ch.mode());
}

static void test_position_overrun_releases_shaft() {
  mc::Channel ch = enabled_at(0.0f);
  ch.hold();
  ch.on_feedback(at(12.4f));
  const ak80::Command cmd = ch.tick(0, 0.005f);
  TEST_ASSERT_EQUAL(mc::Mode::kLimp, ch.mode());
  TEST_ASSERT_EQUAL_FLOAT(0.0f, cmd.kp);
  TEST_ASSERT_EQUAL(1, count_events(ch, mc::EventType::kPositionLimit, nullptr));
}

static void test_damping_clamp_is_not_stall() {
  // kd·|v_des| > maxt ограничивает v_des, но вал успевает: это не заклинивание.
  mc::Channel ch = enabled_at(0.0f);
  ch.settings().kd = 5.0f;
  ch.settings().accel = 1000.0f * kDeg;
  ch.velocity(300.0f * kDeg);
  run_ideal(ch, 0, 2000);
  TEST_ASSERT_EQUAL(0, count_events(ch, mc::EventType::kStall, nullptr));
  TEST_ASSERT_EQUAL(mc::Mode::kVel, ch.mode());
}

static void test_mode_codes() {
  TEST_ASSERT_EQUAL_CHAR('O', mc::mode_code(mc::Mode::kOff));
  TEST_ASSERT_EQUAL_CHAR('L', mc::mode_code(mc::Mode::kLimp));
  TEST_ASSERT_EQUAL_CHAR('H', mc::mode_code(mc::Mode::kHold));
  TEST_ASSERT_EQUAL_CHAR('M', mc::mode_code(mc::Mode::kMove));
  TEST_ASSERT_EQUAL_CHAR('V', mc::mode_code(mc::Mode::kVel));
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_new_channel_is_off_and_enable_releases);
  RUN_TEST(test_motion_requires_enabled_motor);
  RUN_TEST(test_target_outside_soft_limit_is_rejected);
  RUN_TEST(test_move_duration_follows_speed_and_accel);
  RUN_TEST(test_move_midpoint_and_finish);
  RUN_TEST(test_short_move_has_minimum_duration);
  RUN_TEST(test_move_by_is_relative_to_reference);
  RUN_TEST(test_torque_limit_pulls_setpoint_to_shaft);
  RUN_TEST(test_stall_releases_shaft);
  RUN_TEST(test_velocity_ramps_with_accel);
  RUN_TEST(test_velocity_brakes_before_soft_limit);
  RUN_TEST(test_cycle_runs_all_legs_then_reports);
  RUN_TEST(test_release_cancels_cycle);
  RUN_TEST(test_hold_takes_shaft_position);
  RUN_TEST(test_feedback_updates_maxima);
  RUN_TEST(test_disable_turns_off);
  RUN_TEST(test_position_control_refused_outside_range);
  RUN_TEST(test_position_overrun_releases_shaft);
  RUN_TEST(test_damping_clamp_is_not_stall);
  RUN_TEST(test_mode_codes);
  return UNITY_END();
}
