// Защиты платы: пороги, фильтр по времени, защёлка аварии, сброс,
// обязательная и необязательная периферия. pio test -e native.

#include <string.h>
#include <unity.h>

#include "safety.h"

using safety::Cause;
using safety::Level;

namespace {

safety::Inputs normal() {
  safety::Inputs in;
  in.can_ok = true;
  for (auto& m : in.motor) {
    m.polled = true;
    m.miss_streak = 0;
    m.has_diag = true;
    m.error = 0;
    m.temp_c = 30;
  }
  in.vbat_valid = true;
  in.vbat_v = 36.0f;
  in.board_temp_valid = true;
  in.board_temp_c = 30.0f;
  return in;
}

}  // namespace

void setUp() {}
void tearDown() {}

static void test_normal_inputs_give_normal_level() {
  safety::Monitor mon;
  TEST_ASSERT_FALSE(mon.update(normal(), 0));
  TEST_ASSERT_EQUAL(Level::kNormal, mon.level());
  TEST_ASSERT_EQUAL(Cause::kNone, mon.fault().cause);
  TEST_ASSERT_EQUAL(Cause::kNone, mon.warning().cause);
}

static void test_link_loss_latches_fault() {
  safety::Monitor mon;
  safety::Inputs in = normal();
  in.motor[1].miss_streak = 10;
  TEST_ASSERT_TRUE(mon.update(in, 100));
  TEST_ASSERT_EQUAL(Level::kFault, mon.level());
  TEST_ASSERT_EQUAL(Cause::kLinkLost, mon.fault().cause);
  TEST_ASSERT_EQUAL_UINT8(2, mon.fault().motor);
  TEST_ASSERT_FALSE(mon.update(in, 105));  // уже защёлкнута
  in.motor[1].miss_streak = 0;
  mon.update(in, 110);
  TEST_ASSERT_EQUAL(Level::kFault, mon.level());  // держится до reset
  TEST_ASSERT_EQUAL_UINT32(1, mon.fault_count());
}

static void test_link_below_threshold_is_ok() {
  safety::Monitor mon;
  safety::Inputs in = normal();
  in.motor[0].miss_streak = 9;
  TEST_ASSERT_FALSE(mon.update(in, 0));
  TEST_ASSERT_EQUAL(Level::kNormal, mon.level());
}

static void test_motor_not_polled_is_ignored() {
  safety::Monitor mon;
  safety::Inputs in = normal();
  in.motor[0].polled = false;
  in.motor[0].miss_streak = 50;
  in.motor[0].error = 3;
  TEST_ASSERT_FALSE(mon.update(in, 0));
}

static void test_motor_error_and_temperature() {
  safety::Monitor a;
  safety::Inputs in = normal();
  in.motor[0].error = 2;
  TEST_ASSERT_TRUE(a.update(in, 0));
  TEST_ASSERT_EQUAL(Cause::kMotorError, a.fault().cause);

  safety::Monitor b;
  in = normal();
  in.motor[0].temp_c = 60;
  TEST_ASSERT_FALSE(b.update(in, 0));
  TEST_ASSERT_EQUAL(Level::kWarning, b.level());
  TEST_ASSERT_EQUAL(Cause::kMotorWarm, b.warning().cause);
  in.motor[0].temp_c = 70;
  TEST_ASSERT_TRUE(b.update(in, 5));
  TEST_ASSERT_EQUAL(Cause::kMotorHot, b.fault().cause);
}

static void test_short_vbat_dip_is_filtered() {
  safety::Monitor mon;
  safety::Inputs in = normal();
  in.vbat_v = 32.0f;
  TEST_ASSERT_FALSE(mon.update(in, 1000));
  TEST_ASSERT_FALSE(mon.update(in, 1400));
  in.vbat_v = 36.0f;
  TEST_ASSERT_FALSE(mon.update(in, 1450));
  in.vbat_v = 32.0f;
  TEST_ASSERT_FALSE(mon.update(in, 1500));
  TEST_ASSERT_FALSE(mon.update(in, 1999));
  TEST_ASSERT_TRUE(mon.update(in, 2000));
  TEST_ASSERT_EQUAL(Cause::kVbatLow, mon.fault().cause);
}

static void test_vbat_high_fault() {
  safety::Monitor mon;
  safety::Inputs in = normal();
  in.vbat_v = 46.0f;
  mon.update(in, 0);
  TEST_ASSERT_TRUE(mon.update(in, 500));
  TEST_ASSERT_EQUAL(Cause::kVbatHigh, mon.fault().cause);
}

static void test_vbat_warning_has_hysteresis() {
  safety::Monitor mon;
  safety::Inputs in = normal();
  in.vbat_v = 33.8f;
  mon.update(in, 0);
  TEST_ASSERT_EQUAL(Level::kNormal, mon.level());
  mon.update(in, 500);
  TEST_ASSERT_EQUAL(Cause::kVbatWarnLow, mon.warning().cause);
  in.vbat_v = 34.2f;
  mon.update(in, 600);
  TEST_ASSERT_EQUAL(Cause::kVbatWarnLow, mon.warning().cause);
  in.vbat_v = 34.6f;
  mon.update(in, 700);
  TEST_ASSERT_EQUAL(Level::kNormal, mon.level());
}

static void test_board_temperature() {
  safety::Monitor mon;
  safety::Inputs in = normal();
  in.board_temp_c = 61.0f;
  mon.update(in, 0);
  TEST_ASSERT_EQUAL(Cause::kBoardWarm, mon.warning().cause);
  in.board_temp_valid = false;
  in.board_temp_c = 90.0f;
  TEST_ASSERT_FALSE(mon.update(in, 5));
  in.board_temp_valid = true;
  TEST_ASSERT_TRUE(mon.update(in, 10));
  TEST_ASSERT_EQUAL(Cause::kBoardHot, mon.fault().cause);
}

static void test_loop_gap_and_can() {
  safety::Monitor a;
  safety::Inputs in = normal();
  in.loop_gap_ms = 25;
  TEST_ASSERT_TRUE(a.update(in, 0));
  TEST_ASSERT_EQUAL(Cause::kLoopGap, a.fault().cause);

  safety::Monitor b;
  in = normal();
  in.can_ok = false;
  TEST_ASSERT_TRUE(b.update(in, 0));
  TEST_ASSERT_EQUAL(Cause::kCanInit, b.fault().cause);
}

static void test_reset_blocked_while_cause_active() {
  safety::Monitor mon;
  safety::Inputs in = normal();
  in.motor[0].error = 5;
  mon.update(in, 0);
  safety::Issue blocking;
  TEST_ASSERT_FALSE(mon.reset(&blocking));
  TEST_ASSERT_EQUAL(Cause::kMotorError, blocking.cause);
  TEST_ASSERT_EQUAL(Level::kFault, mon.level());

  in.motor[0].error = 0;
  mon.update(in, 5);
  TEST_ASSERT_TRUE(mon.reset(&blocking));
  TEST_ASSERT_EQUAL(Level::kNormal, mon.level());
  TEST_ASSERT_EQUAL(Cause::kNone, mon.fault().cause);
}

static void test_external_trip_and_first_cause_kept() {
  safety::Monitor mon;
  mon.update(normal(), 0);
  safety::Issue stall;
  stall.cause = Cause::kStall;
  stall.motor = 1;
  TEST_ASSERT_TRUE(mon.trip(stall));
  safety::Inputs in = normal();
  in.motor[1].error = 1;
  TEST_ASSERT_FALSE(mon.update(in, 5));
  TEST_ASSERT_EQUAL(Cause::kStall, mon.fault().cause);
  TEST_ASSERT_EQUAL_UINT8(1, mon.fault().motor);
}

static void test_position_range_trip_text() {
  safety::Monitor mon;
  safety::Issue issue;
  issue.cause = Cause::kPositionRange;
  issue.motor = 2;
  TEST_ASSERT_TRUE(mon.trip(issue));
  char buf[200];
  safety::describe(mon.fault(), mon.thresholds(), buf, sizeof(buf));
  TEST_ASSERT_NOT_NULL(strstr(buf, "M2"));
  safety::short_text(mon.fault(), buf, sizeof(buf));
  TEST_ASSERT_EQUAL_STRING("M2 предел", buf);
}

static void test_trip_reset_without_active_cause() {
  safety::Monitor mon;
  mon.update(normal(), 0);
  safety::Issue missing;
  missing.cause = Cause::kMotorMissing;
  missing.motor = 2;
  mon.trip(missing);
  TEST_ASSERT_TRUE(mon.reset(nullptr));
  TEST_ASSERT_EQUAL(Level::kNormal, mon.level());
}

static void test_optional_peripherals_only_warn() {
  safety::Monitor mon;
  safety::Inputs in = normal();
  in.ina_ok[1] = false;
  in.temp_sensor_ok = false;
  in.oled_ok = false;
  in.board_temp_valid = false;
  TEST_ASSERT_FALSE(mon.update(in, 0));
  TEST_ASSERT_EQUAL(Level::kWarning, mon.level());
  TEST_ASSERT_EQUAL(Cause::kInaMissing, mon.warning().cause);
  TEST_ASSERT_EQUAL_UINT8(2, mon.warning().motor);

  in = normal();
  in.sensors_fresh = false;
  mon.update(in, 5);
  TEST_ASSERT_EQUAL(Cause::kSensorsStale, mon.warning().cause);
}

static void test_describe_mentions_motor() {
  safety::Monitor mon;
  safety::Inputs in = normal();
  in.motor[1].miss_streak = 12;
  mon.update(in, 0);
  char buf[160];
  safety::describe(mon.fault(), mon.thresholds(), buf, sizeof(buf));
  TEST_ASSERT_NOT_NULL(strstr(buf, "M2"));
  TEST_ASSERT_NOT_NULL(strstr(buf, "12"));
  safety::short_text(mon.fault(), buf, sizeof(buf));
  TEST_ASSERT_EQUAL_STRING("M2 связь", buf);
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_normal_inputs_give_normal_level);
  RUN_TEST(test_link_loss_latches_fault);
  RUN_TEST(test_link_below_threshold_is_ok);
  RUN_TEST(test_motor_not_polled_is_ignored);
  RUN_TEST(test_motor_error_and_temperature);
  RUN_TEST(test_short_vbat_dip_is_filtered);
  RUN_TEST(test_vbat_high_fault);
  RUN_TEST(test_vbat_warning_has_hysteresis);
  RUN_TEST(test_board_temperature);
  RUN_TEST(test_loop_gap_and_can);
  RUN_TEST(test_reset_blocked_while_cause_active);
  RUN_TEST(test_external_trip_and_first_cause_kept);
  RUN_TEST(test_position_range_trip_text);
  RUN_TEST(test_trip_reset_without_active_cause);
  RUN_TEST(test_optional_peripherals_only_warn);
  RUN_TEST(test_describe_mentions_motor);
  return UNITY_END();
}
