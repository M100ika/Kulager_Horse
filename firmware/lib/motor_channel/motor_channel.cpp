#include "motor_channel.h"

#include <math.h>

namespace mc {

namespace {

const ak80::Command kLimp = {0.0f, 0.0f, 0.0f, 0.0f, 0.0f};

float max_f(float a, float b) { return a > b ? a : b; }
float clamp_f(float x, float lo, float hi) {
  return x < lo ? lo : (x > hi ? hi : x);
}

void add_move(MoveStats& s, float err, float lag, float torque_peak) {
  s.n++;
  const float d = err - s.err_mean;
  s.err_mean += d / s.n;
  s.err_m2 += d * (err - s.err_mean);
  s.err_abs_max = max_f(s.err_abs_max, fabsf(err));
  s.lag_max = max_f(s.lag_max, lag);
  s.torque_peak = max_f(s.torque_peak, torque_peak);
}

}  // namespace

char mode_code(Mode m) {
  static const char kCodes[] = "OLHMV";
  return kCodes[static_cast<uint8_t>(m)];
}

const char* mode_name(Mode m) {
  switch (m) {
    case Mode::kOff: return "не в режиме управления";
    case Mode::kLimp: return "вал свободен";
    case Mode::kHold: return "удержание";
    case Mode::kMove: return "ход";
    case Mode::kVel: return "вращение";
  }
  return "?";
}

float MoveStats::err_sd() const {
  return n > 1 ? sqrtf(err_m2 / (n - 1)) : 0.0f;
}

void Channel::enable() {
  if (mode_ != Mode::kOff) return;
  mode_ = Mode::kLimp;
  p_ref_ = fb_.position;
  stall_count_ = 0;
}

void Channel::disable() {
  cycle_.legs = 0;
  stall_count_ = 0;
  mode_ = Mode::kOff;
}

void Channel::release() {
  cycle_.legs = 0;
  stall_count_ = 0;
  if (mode_ != Mode::kOff) mode_ = Mode::kLimp;
}

// Из свободного вала уставка берётся с текущей позиции, иначе остаётся
// прежней, чтобы вал не дёрнулся. Вал за пределом позиции (повернули
// рукой) не берётся под управление: позиция в ответе может быть неверной.
Status Channel::begin_position_control() {
  if (mode_ == Mode::kOff) return Status::kNotEnabled;
  if (mode_ == Mode::kLimp) {
    if (!in_range(fb_.position)) return Status::kShaftOutOfRange;
    p_ref_ = fb_.position;
  }
  return Status::kOk;
}

bool Channel::in_range(float target) const {
  return fabsf(target) <= limits_.soft_limit;
}

Status Channel::hold() {
  if (mode_ == Mode::kOff) return Status::kNotEnabled;
  if (!in_range(fb_.position)) return Status::kShaftOutOfRange;
  cycle_.legs = 0;
  p_ref_ = fb_.position;
  mode_ = Mode::kHold;
  return Status::kOk;
}

Status Channel::move_to(float target, uint32_t now_ms) {
  if (mode_ == Mode::kOff) return Status::kNotEnabled;
  if (!in_range(target)) return Status::kOutOfRange;
  const Status st = begin_position_control();
  if (st != Status::kOk) return st;
  cycle_.legs = 0;
  start_move(target, now_ms);
  return Status::kOk;
}

Status Channel::move_by(float delta, uint32_t now_ms) {
  const Status st = begin_position_control();
  if (st != Status::kOk) return st;
  if (!in_range(p_ref_ + delta)) return Status::kOutOfRange;
  cycle_.legs = 0;
  start_move(p_ref_ + delta, now_ms);
  return Status::kOk;
}

Status Channel::velocity(float v) {
  const Status st = begin_position_control();
  if (st != Status::kOk) return st;
  cycle_.legs = 0;
  if (mode_ != Mode::kVel) v_ref_ = 0.0f;
  v_target_ = v;
  mode_ = Mode::kVel;
  return Status::kOk;
}

Status Channel::cycle(float delta, uint16_t n, uint32_t now_ms) {
  const Status st = begin_position_control();
  if (st != Status::kOk) return st;
  if (!in_range(p_ref_ + delta)) return Status::kOutOfRange;
  cycle_.legs = static_cast<uint16_t>(2 * n);
  cycle_.leg = 1;
  cycle_.a = p_ref_;
  cycle_.b = p_ref_ + delta;
  cycle_stats_ = MoveStats();
  start_move(cycle_.b, now_ms);
  return Status::kOk;
}

void Channel::start_move(float to, uint32_t now_ms) {
  move_.from = p_ref_;
  move_.to = to;
  // Косинусный профиль на ходе d за время T: пиковая скорость π·d/(2T),
  // пиковое ускорение π²·d/(2T²). T выбирается по более жёсткому пределу.
  const float d = fabsf(to - p_ref_);
  const float duration_s = max_f(
      limits_.min_move_s, max_f(kPi * d / (2.0f * settings_.speed),
                                kPi * sqrtf(d / (2.0f * settings_.accel))));
  move_.duration_ms = static_cast<uint32_t>(duration_s * 1000.0f);
  move_.start_ms = now_ms;
  move_.settling = false;
  move_.lag_max = 0.0f;
  move_.torque_peak = 0.0f;
  mode_ = Mode::kMove;
}

void Channel::finish_move(uint32_t now_ms) {
  const float err = fb_.position - move_.to;
  add_move(stats_.moves, err, move_.lag_max, move_.torque_peak);
  if (cycle_.legs) add_move(cycle_stats_, err, move_.lag_max, move_.torque_peak);

  Event e;
  e.type = EventType::kMoveDone;
  e.move.leg = cycle_.legs ? cycle_.leg : 0;
  e.move.legs = cycle_.legs;
  e.move.from = move_.from;
  e.move.to = move_.to;
  e.move.duration_s = move_.duration_ms / 1000.0f;
  e.move.err = err;
  e.move.lag_max = move_.lag_max;
  e.move.torque_peak = move_.torque_peak;
  push_event(e);

  mode_ = Mode::kHold;
  p_ref_ = move_.to;
  if (!cycle_.legs) return;
  if (cycle_.leg < cycle_.legs) {
    cycle_.leg++;
    start_move(cycle_.leg % 2 ? cycle_.b : cycle_.a, now_ms);
  } else {
    Event done;
    done.type = EventType::kCycleDone;
    done.cycle = cycle_stats_;
    push_event(done);
    cycle_.legs = 0;
  }
}

void Channel::update_move(uint32_t now_ms, ak80::Command& cmd) {
  const uint32_t t = now_ms - move_.start_ms;
  if (t < move_.duration_ms) {
    const float phase = kPi * t / move_.duration_ms;
    const float d = move_.to - move_.from;
    p_ref_ = move_.from + d * (0.5f - 0.5f * cosf(phase));
    cmd.v_des = d * 0.5f * kPi / (move_.duration_ms / 1000.0f) * sinf(phase);
  } else if (!move_.settling) {
    move_.settling = true;
    move_.settle_ms = now_ms;
    p_ref_ = move_.to;
  } else if (now_ms - move_.settle_ms >= limits_.settle_ms) {
    finish_move(now_ms);
  }
  cmd.p_des = p_ref_;
}

// Уставка движется с заданной скоростью, разгон и торможение плавные.
// Перед пределом позиции вращение тормозит само.
void Channel::update_velocity(float dt, ak80::Command& cmd) {
  const float limit = limits_.soft_limit;
  const float brake = v_ref_ * v_ref_ / (2.0f * settings_.accel);
  if (v_target_ != 0.0f && ((v_ref_ > 0.0f && p_ref_ + brake >= limit) ||
                            (v_ref_ < 0.0f && p_ref_ - brake <= -limit))) {
    v_target_ = 0.0f;
    Event e;
    e.type = EventType::kLimitBrake;
    push_event(e);
  }
  const float dv = settings_.accel * dt;
  v_ref_ += clamp_f(v_target_ - v_ref_, -dv, dv);
  p_ref_ = clamp_f(p_ref_ + v_ref_ * dt, -limit, limit);
  cmd.p_des = p_ref_;
  cmd.v_des = v_ref_;
}

// Момент при заклиненном вале: kp * (p_des - p) + kd * v_des. Если он может
// превысить maxt, уставка подтягивается к валу, а v_des обнуляется.
void Channel::limit_torque(ak80::Command& cmd) {
  const float e = cmd.p_des - fb_.position;
  if (settings_.kp * fabsf(e) + settings_.kd * fabsf(cmd.v_des) <=
      settings_.max_torque) {
    stall_count_ = 0;
    return;
  }
  const float lead = settings_.max_torque / settings_.kp;
  const bool lagging = fabsf(e) > lead;
  if (lagging) cmd.p_des = fb_.position + (e > 0.0f ? lead : -lead);
  cmd.v_des = 0.0f;
  stats_.clamps++;
  if (mode_ == Mode::kVel) p_ref_ = cmd.p_des;  // не копить уставку впереди вала
  // Заклинивание — когда вал отстаёт от уставки, а не когда предел
  // сработал только из-за kd·|v_des|.
  if (!lagging) {
    stall_count_ = 0;
    return;
  }
  if (++stall_count_ >= limits_.stall_cycles) {
    release();
    Event ev;
    ev.type = EventType::kStall;
    push_event(ev);
    cmd = kLimp;
  }
}

ak80::Command Channel::tick(uint32_t now_ms, float dt) {
  ak80::Command cmd = {p_ref_, 0.0f, settings_.kp, settings_.kd, 0.0f};
  if (mode_ != Mode::kOff && mode_ != Mode::kLimp &&
      fabsf(fb_.position) > limits_.soft_limit + limits_.overrun) {
    release();
    Event e;
    e.type = EventType::kPositionLimit;
    push_event(e);
    return kLimp;
  }
  switch (mode_) {
    case Mode::kOff:
    case Mode::kLimp:
      return kLimp;
    case Mode::kHold:
      break;
    case Mode::kMove:
      update_move(now_ms, cmd);
      break;
    case Mode::kVel:
      update_velocity(dt, cmd);
      break;
  }
  if (mode_ == Mode::kLimp) return kLimp;  // ход завершился освобождением
  limit_torque(cmd);
  return cmd;
}

void Channel::on_feedback(const ak80::Feedback& fb) {
  fb_ = fb;
  has_fb_ = true;
  const float torque = fabsf(fb.torque);
  stats_.torque_abs_max = max_f(stats_.torque_abs_max, torque);
  stats_.speed_abs_max = max_f(stats_.speed_abs_max, fabsf(fb.velocity));
  if (fb.has_diag && fb.temperature_c > stats_.temp_max) {
    stats_.temp_max = fb.temperature_c;
  }
  if (mode_ == Mode::kMove) {
    move_.lag_max = max_f(move_.lag_max, fabsf(p_ref_ - fb.position));
    move_.torque_peak = max_f(move_.torque_peak, torque);
  }
}

void Channel::push_event(const Event& e) {
  if (ev_count_ == kEventCap) {  // переполнение: старое событие теряется
    ev_head_ = (ev_head_ + 1) % kEventCap;
    ev_count_--;
  }
  events_[(ev_head_ + ev_count_) % kEventCap] = e;
  ev_count_++;
}

bool Channel::pop_event(Event& e) {
  if (ev_count_ == 0) return false;
  e = events_[ev_head_];
  ev_head_ = (ev_head_ + 1) % kEventCap;
  ev_count_--;
  return true;
}

}  // namespace mc
