#include "controller.h"

#include "board_pins.h"
#include "config.h"
#include "nvs_store.h"
#include "output.h"

namespace {

const ak80::Command kLimp = {0.0f, 0.0f, 0.0f, 0.0f, 0.0f};

safety::Thresholds thresholds() {
  safety::Thresholds t;
  t.vbat_fault_low = cfg::kVbatFaultLowV;
  t.vbat_fault_high = cfg::kVbatFaultHighV;
  t.vbat_warn_low = cfg::kVbatWarnLowV;
  t.vbat_warn_clear = cfg::kVbatWarnClearV;
  t.vbat_hold_ms = cfg::kVbatHoldMs;
  t.motor_warn_c = cfg::kMotorWarnC;
  t.motor_fault_c = cfg::kMotorFaultC;
  t.board_warn_c = cfg::kBoardWarnC;
  t.board_fault_c = cfg::kBoardFaultC;
  t.loop_gap_ms = cfg::kLoopGapFaultMs;
  t.link_lost_misses = cfg::kLinkLostMisses;
  return t;
}

mc::Settings initial_settings() {
  mc::Settings s;
  s.speed = cfg::kSpeedDps * mc::kDeg;
  s.accel = cfg::kAccelDps2 * mc::kDeg;
  s.kp = cfg::kKp;
  s.kd = cfg::kKd;
  s.max_torque = cfg::kMaxTorqueNm;
  return s;
}

const sensors::Divider kVbatDivider = {cfg::kVbatRTopOhm, cfg::kVbatRBottomOhm,
                                       cfg::kVbatCalibration};

void control_task(void*) {
  static Controller controller;
  controller.begin();
  TickType_t wake = xTaskGetTickCount();
  for (;;) {
    controller.tick();
    shared::heartbeat();
    vTaskDelayUntil(&wake, pdMS_TO_TICKS(cfg::kControlPeriodMs));
  }
}

}  // namespace

void control_start() {
  xTaskCreatePinnedToCore(control_task, "control", 8192, nullptr, 20, nullptr, 1);
}

Controller::Controller()
    : bus_(pins::kCanCs, pins::kCanInt, cfg::kCanUseIntPin),
      links_{{bus_, cfg::kDefaultMotorId[0]}, {bus_, cfg::kDefaultMotorId[1]}},
      monitor_(thresholds()),
      vbat_(0.05f) {}

void Controller::begin() {
  indicator_.begin();
  uint8_t ids[2];
  nvs_store::load_motor_ids(ids);
  for (uint8_t i = 0; i < 2; i++) {
    links_[i].set_id(ids[i]);
    ch_[i].settings() = initial_settings();
  }

  analogSetPinAttenuation(pins::kVbatAdc, ADC_11db);
  SPI.begin(pins::kCanSck, pins::kCanMiso, pins::kCanMosi, pins::kCanCs);
  const bool ok = bus_.begin(SPI, nvs_store::load_spi_hz(), cfg::kMcpCrystalMhz);
  // После перезагрузки ESP32 мотор мог остаться в режиме управления
  // и выполнять последнюю команду: первым делом — выход из режима.
  if (ok) {
    for (uint8_t i = 0; i < 2; i++) {
      if (installed(i)) transact(i, Special::kExit);
    }
  }
  indicator_.lamp_test();

  out::linef("CAN: MCP2515 %s, кварц %u МГц, SPI %lu кГц, 1 Мбит/с, линия INT %s",
             ok ? "отвечает" : "НЕ ОТВЕЧАЕТ по SPI", cfg::kMcpCrystalMhz,
             static_cast<unsigned long>(bus_.spi_hz() / 1000),
             cfg::kCanUseIntPin ? "используется" : "не используется");
  if (!ok) out::line("Проверка SPI по шагам: команда can");
  out::linef("Моторы: M1 — ID %u (CN1), M2 — ID %u (CN2); ID 0 — мотор не подключён",
             ids[0], ids[1]);
  if (ok) start_probe(millis());
  indicator_.beep(Indicator::Beep::kShort);
}

void Controller::tick() {
  const uint32_t now_us = micros();
  const uint32_t now_ms = millis();
  uint32_t gap_ms = 0;
  float dt = cfg::kControlPeriodMs / 1000.0f;
  if (started_) {
    const uint32_t d = now_us - last_tick_us_;
    dt = d * 1e-6f;
    if (dt > 0.02f) dt = 0.02f;
    // Время, которое прошлый такт сам потратил на команды (вход в режим,
    // выход, ноль — до 6 мс на мотор), не перерыв цикла.
    const uint32_t own = handled_us_ < d ? handled_us_ : d;
    if (!skip_gap_) {
      gap_ms = (d - own) / 1000;
      if (gap_ms > gap_max_ms_) gap_max_ms_ = gap_ms;
    }
  }
  started_ = true;
  skip_gap_ = false;
  last_tick_us_ = now_us;

  // Освобождение по событию сети — раньше команд из очереди.
  const Note note = shared::take_release();
  if (note != Note::kNone) release_by_note(note);
  if (shared::web_take_timeout(now_ms, cfg::kWebTimeoutMs)) {
    release_by_note(Note::kWebTimeout);
  }

  const uint32_t handle_start = micros();
  ControlRequest req;
  for (uint8_t k = 0; k < 4 && shared::take(req); k++) handle(req, now_ms);
  handled_us_ = micros() - handle_start;

  if (scan_.active()) {
    scan_.step(bus_, now_ms);
    if (!scan_.active()) skip_gap_ = true;  // в конце поиска MCP2515 перезапущен
  } else if (probe_.active) {
    step_probe(now_ms);
  } else {
    exchange(now_ms, dt);
  }

  vbat_.update(sensors::vbat_from_adc_mv(analogReadMilliVolts(pins::kVbatAdc),
                                         kVbatDivider));
  if (bus_.int_broken() && !int_warned_) {
    int_warned_ = true;
    out::line("! Линия INT MCP2515 не работает (U6, GPIO4): кадры читаются опросом по SPI");
  }

  drain_events();
  if (monitor_.update(gather_inputs(now_ms, gap_ms), now_ms)) on_fault_latched();
  report_warning();
  indicator_.update(now_ms, monitor_.level());
  publish(now_ms);

  const uint32_t took = micros() - now_us;
  if (took > tick_max_us_) tick_max_us_ = took;
}

// Ждёт ответы открытых обменов не дольше окна, кадры раздаёт обоим моторам.
// Окно проверяется на каждой итерации: поток чужих кадров не задержит такт.
void Controller::collect(uint32_t window_us) {
  const uint32_t t0 = micros();
  can::Frame f;
  while ((links_[0].waiting() || links_[1].waiting()) && micros() - t0 < window_us) {
    if (bus_.receive(f)) {
      const uint32_t now = micros();
      if (!links_[0].accept(f, now)) links_[1].accept(f, now);
    }
  }
}

// Опоздавшие и чужие кадры, оставшиеся в MCP2515 с прошлого такта, не должны
// попасть в новый обмен как свежий ответ.
void Controller::drain_rx() {
  can::Frame f;
  for (uint8_t k = 0; k < 4 && bus_.receive(f); k++) {
    const uint32_t now = micros();
    if (!links_[0].accept(f, now)) links_[1].accept(f, now);
  }
}

void Controller::release_by_note(Note note) {
  ControlRequest r;
  r.cmd.verb = console::Verb::kStop;
  r.cmd.target = console::Target::kBoth;
  r.source = Source::kSystem;
  r.note = note;
  handle_stop(r);
}

bool Controller::transact(uint8_t i, Special what) {
  drain_rx();
  const uint32_t t = micros();
  switch (what) {
    case Special::kEnter: links_[i].send_enter(t); break;
    case Special::kExit: links_[i].send_exit(t); break;
    case Special::kZero: links_[i].send_zero(t); break;
  }
  collect(cfg::kReplyWindowUs);
  const bool ok = links_[i].close();
  if (ok) ch_[i].on_feedback(links_[i].feedback());
  return ok;
}

bool Controller::motor_on(uint8_t i) {
  if (ch_[i].enabled()) return true;
  if (!installed(i)) {
    out::linef("M%u не подключён (ID 0). Задать ID: %u id <N>", i + 1, i + 1);
    return false;
  }
  if (!bus_.ok()) {
    out::line("CAN не работает, см. reset");
    return false;
  }
  for (uint8_t k = 0; k < 3; k++) {
    if (transact(i, Special::kEnter)) {
      ch_[i].enable();
      lost_[i] = false;
      rearm_[i] = false;
      out::linef("M%u (ID %u) в режиме управления, вал свободен", i + 1, links_[i].id());
      return true;
    }
  }
  // Ответ мог опоздать, а мотор — войти в режим: вывести его обратно.
  transact(i, Special::kExit);
  out::linef("M%u (ID %u) не отвечает: питание мотора, CAN, ID (scan)", i + 1,
             links_[i].id());
  return false;
}

// Выход из режима отправляется всегда, даже если канал считает мотор
// выключенным: мотор мог войти в режим по опоздавшему ответу.
void Controller::motor_off(uint8_t i) {
  if (!installed(i)) {
    out::linef("M%u не подключён (ID 0)", i + 1);
    return;
  }
  const bool was_on = ch_[i].enabled();
  ch_[i].disable();
  lost_[i] = false;
  rearm_[i] = false;
  if (was_on) {
    drain_rx();
    links_[i].send_command(kLimp, micros());
    collect(cfg::kReplyWindowUs);
    links_[i].close();
  }
  const bool ok = transact(i, Special::kExit);
  out::linef("M%u вышел из режима управления%s", i + 1,
             ok ? "" : " (ответ не получен)");
}

void Controller::exchange(uint32_t now_ms, float dt) {
  drain_rx();
  const uint32_t t = micros();
  bool any = false;
  for (uint8_t i = 0; i < 2; i++) {
    if (!ch_[i].enabled()) continue;
    any = true;
    if (rearm_[i]) {
      links_[i].send_enter(t);
    } else {
      links_[i].send_command(ch_[i].tick(now_ms, dt), t);
    }
  }
  if (!any) return;
  collect(cfg::kReplyWindowUs);

  for (uint8_t i = 0; i < 2; i++) {
    if (!ch_[i].enabled()) continue;
    if (links_[i].close()) {
      ch_[i].on_feedback(links_[i].feedback());
      if (rearm_[i]) {
        rearm_[i] = false;
        out::linef("M%u снова в режиме управления, вал свободен", i + 1);
      } else if (lost_[i]) {
        // Мотор мог перезагрузиться и выйти из режима управления.
        lost_[i] = false;
        rearm_[i] = true;
        out::linef("M%u связь восстановлена, возвращаю в режим управления", i + 1);
      }
    } else if (links_[i].miss_streak() >= cfg::kLinkLostMisses) {
      lost_[i] = true;
    }
  }
}

void Controller::start_probe(uint32_t now_ms) {
  probe_ = Probe();
  probe_.active = true;
  probe_.start_ms = now_ms;
  probe_.next_ms = now_ms;
  for (uint8_t i = 0; i < 2; i++) {
    if (installed(i)) continue;
    probe_.found[i] = true;
    out::linef("M%u не подключён (ID 0), не проверяется", i + 1);
  }
  out::linef("Проверка моторов: жду ответа до %lu мс",
             static_cast<unsigned long>(cfg::kBootProbeMs));
}

void Controller::step_probe(uint32_t now_ms) {
  if (static_cast<int32_t>(now_ms - probe_.next_ms) >= 0) {
    probe_.next_ms = now_ms + 100;
    for (uint8_t i = 0; i < 2; i++) {
      if (probe_.found[i] || !transact(i, Special::kExit)) continue;
      probe_.found[i] = true;
      const ak80::Feedback& fb = links_[i].feedback();
      out::linef("M%u (ID %u) на связи: позиция %.1f°, %d °C, %s", i + 1,
                 links_[i].id(), fb.position / mc::kDeg, fb.temperature_c,
                 ak80::error_to_string(fb.error));
    }
  }
  if (probe_.found[0] && probe_.found[1]) {
    probe_.active = false;
    for (auto& l : links_) l.reset_stats();
    out::line("Моторы на связи, валы свободны. Список команд: help");
    return;
  }
  if (now_ms - probe_.start_ms < cfg::kBootProbeMs) return;
  probe_.active = false;
  for (uint8_t i = 0; i < 2; i++) {
    if (probe_.found[i]) continue;
    out::linef("M%u: ID %u не ответил", i + 1, links_[i].id());
    safety::Issue issue;
    issue.cause = safety::Cause::kMotorMissing;
    issue.motor = i + 1;
    if (monitor_.trip(issue)) on_fault_latched();
  }
  for (auto& l : links_) l.reset_stats();
}

safety::Inputs Controller::gather_inputs(uint32_t now_ms, uint32_t gap_ms) {
  safety::Inputs in;
  in.can_ok = bus_.ok();
  for (uint8_t i = 0; i < 2; i++) {
    safety::MotorInput& m = in.motor[i];
    const ak80::Feedback& fb = links_[i].feedback();
    m.polled = ch_[i].enabled();
    m.miss_streak = links_[i].miss_streak();
    m.has_diag = m.polled && links_[i].fresh() && fb.has_diag;
    m.error = fb.error;
    m.temp_c = fb.temperature_c;
  }
  in.vbat_valid = vbat_.valid();
  in.vbat_v = vbat_.value();

  const SensorSnapshot s = shared::sensors();
  // Знаковая разность: снимок мог прийти позже начала такта. Задача
  // датчиков стартует позже: первые 5 с без снимка — не устаревание.
  in.sensors_fresh = s.valid ? static_cast<int32_t>(now_ms - s.t_ms) <
                                   static_cast<int32_t>(cfg::kSensorsStaleMs)
                             : now_ms < 5000;
  if (s.valid && in.sensors_fresh) {
    in.board_temp_valid = s.temp_ok;
    in.board_temp_c = s.board_c;
    in.ina_ok[0] = s.ina_ok[0];
    in.ina_ok[1] = s.ina_ok[1];
    in.temp_sensor_ok = s.temp_ok;
    in.oled_ok = s.oled_ok;
  }
  in.loop_gap_ms = gap_ms;
  return in;
}

void Controller::release_all() {
  for (auto& c : ch_) c.release();
}

void Controller::on_fault_latched() {
  release_all();
  // Кадры без подтверждения могли зависнуть в передаче: после возврата
  // связи они ушли бы мотору с опозданием.
  if (monitor_.fault().cause == safety::Cause::kLinkLost) {
    bus_.restart();
    skip_gap_ = true;
  }
  char text[160];
  safety::describe(monitor_.fault(), monitor_.thresholds(), text, sizeof(text));
  out::linef("АВАРИЯ: %s. Оба вала свободны, движение запрещено до reset", text);
  indicator_.beep(Indicator::Beep::kFault);
}

void Controller::report_warning() {
  const safety::Issue& w = monitor_.warning();
  if (w.cause == last_warning_ && w.motor == last_warning_motor_) return;
  const bool was = last_warning_ != safety::Cause::kNone;
  last_warning_ = w.cause;
  last_warning_motor_ = w.motor;
  if (w.active()) {
    char text[160];
    safety::describe(w, monitor_.thresholds(), text, sizeof(text));
    out::linef("Предупреждение: %s", text);
    if (!was && monitor_.level() != safety::Level::kFault) {
      indicator_.beep(Indicator::Beep::kWarning);
    }
  } else if (was) {
    out::line("Предупреждение снято");
  }
}

void Controller::drain_events() {
  for (uint8_t i = 0; i < 2; i++) {
    mc::Event e;
    while (ch_[i].pop_event(e)) {
      switch (e.type) {
        case mc::EventType::kMoveDone:
          print_move(i, e.move);
          break;
        case mc::EventType::kCycleDone:
          print_move_stats(i, "Цикл завершён", e.cycle);
          break;
        case mc::EventType::kLimitBrake:
          out::linef("M%u предел позиции, торможение", i + 1);
          break;
        case mc::EventType::kStall:
        case mc::EventType::kPositionLimit: {
          safety::Issue issue;
          issue.cause = e.type == mc::EventType::kStall ? safety::Cause::kStall
                                                        : safety::Cause::kPositionRange;
          issue.motor = i + 1;
          if (monitor_.trip(issue)) on_fault_latched();
          break;
        }
      }
    }
  }
}

void Controller::publish(uint32_t now_ms) {
  ControlSnapshot s;
  s.valid = true;
  s.t_ms = now_ms;
  s.level = monitor_.level();
  const safety::Issue& issue =
      s.level == safety::Level::kFault ? monitor_.fault() : monitor_.warning();
  if (issue.active()) {
    safety::short_text(issue, s.issue_short, sizeof(s.issue_short));
    safety::describe(issue, monitor_.thresholds(), s.issue_text, sizeof(s.issue_text));
  }
  s.vbat_valid = vbat_.valid();
  s.vbat_v = vbat_.value();
  s.can_ok = bus_.ok();
  s.scanning = scan_.active();
  for (uint8_t i = 0; i < 2; i++) {
    MotorView& m = s.m[i];
    const ak80::Feedback& fb = ch_[i].feedback();
    m.id = links_[i].id();
    m.mode = mc::mode_code(ch_[i].mode());
    m.polled = ch_[i].enabled();
    m.has_fb = ch_[i].has_feedback();
    m.p_ref = ch_[i].p_ref();
    m.pos = fb.position;
    m.vel = fb.velocity;
    m.torque = fb.torque;
    m.temp_c = fb.temperature_c;
    m.err = fb.error;
    m.miss_streak = links_[i].miss_streak();
    m.loss_percent = links_[i].stats().loss_percent();
  }
  shared::publish(s);
}
