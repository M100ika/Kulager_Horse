// Команды консоли в задаче управления.

#include "config.h"
#include "controller.h"
#include "nvs_store.h"
#include "output.h"

using console::Target;
using console::Verb;

namespace {

bool targets(Target t, uint8_t i) {
  return t == Target::kBoth || (t == Target::kMotor1 && i == 0) ||
         (t == Target::kMotor2 && i == 1);
}

}  // namespace

void Controller::handle(const ControlRequest& r, uint32_t now_ms) {
  const console::Command& c = r.cmd;
  switch (c.verb) {
    case Verb::kStop:
      handle_stop(r);
      return;
    case Verb::kStatus:
      print_status();
      return;
    case Verb::kStats:
      print_stats();
      return;
    case Verb::kStatsReset:
      for (uint8_t i = 0; i < 2; i++) {
        links_[i].reset_stats();
        ch_[i].reset_stats();
      }
      tick_max_us_ = 0;
      gap_max_ms_ = 0;
      out::line("Статистика сброшена");
      return;
    case Verb::kScan:
      if (ch_[0].enabled() || ch_[1].enabled()) {
        out::line("Сначала выключите моторы: * off");
      } else if (probe_.active) {
        out::line("Идёт проверка моторов после запуска, подождите 3 с");
      } else if (!bus_.ok()) {
        out::line("CAN не работает: MCP2515 не отвечает по SPI");
      } else if (!scan_.active()) {
        scan_.start(now_ms);
      }
      return;
    case Verb::kReset:
      handle_reset(now_ms);
      return;
    case Verb::kCanDiag:
      handle_can_diag();
      return;
    case Verb::kSpi:
      handle_spi(static_cast<uint32_t>(c.a));
      return;
    case Verb::kDebugHang:
      out::linef("debug hang: цикл управления завис, через %lu мс плата "
                 "перезагрузится", static_cast<unsigned long>(cfg::kHangRestartMs));
      vTaskDelay(pdMS_TO_TICKS(50));  // дать выводу уйти
      for (volatile uint32_t spin = 0;; spin = spin + 1) {
      }
    default:
      break;
  }

  if (console::is_motion(c.verb) && !motion_allowed()) return;
  for (uint8_t i = 0; i < 2; i++) {
    if (targets(c.target, i)) handle_motor(i, c, now_ms);
  }
}

void Controller::handle_stop(const ControlRequest& r) {
  if (scan_.active()) scan_.abort();
  for (uint8_t i = 0; i < 2; i++) {
    if (targets(r.cmd.target, i)) ch_[i].release();
  }
  switch (r.note) {
    case Note::kTcpClosed:
      out::line("TCP-клиент отключился: оба вала свободны");
      return;
    case Note::kWebTimeout:
      out::linef("Веб-страница не отвечает дольше %lu мс: оба вала свободны",
                 static_cast<unsigned long>(cfg::kWebTimeoutMs));
      return;
    case Note::kNone:
      break;
  }
  if (r.cmd.target == Target::kBoth) {
    out::line("Оба вала свободны");
  } else {
    out::linef("M%u вал свободен", r.cmd.target == Target::kMotor1 ? 1 : 2);
  }
}

bool Controller::motion_allowed() {
  if (monitor_.level() == safety::Level::kFault) {
    char text[160];
    safety::describe(monitor_.fault(), monitor_.thresholds(), text, sizeof(text));
    out::linef("Авария: %s. Движение запрещено, сначала reset", text);
    return false;
  }
  if (scan_.active()) {
    out::line("Идёт поиск ID, подождите");
    return false;
  }
  if (probe_.active) {
    out::line("Идёт проверка моторов после запуска, подождите 3 с");
    return false;
  }
  return true;
}

void Controller::handle_motor(uint8_t i, const console::Command& c, uint32_t now_ms) {
  mc::Settings& s = ch_[i].settings();
  switch (c.verb) {
    case Verb::kOn:
      motor_on(i);
      return;
    case Verb::kOff:
      motor_off(i);
      return;
    case Verb::kHold:
    case Verb::kMove:
    case Verb::kRel:
    case Verb::kVel:
    case Verb::kCycle:
      handle_motion(i, c, now_ms);
      return;
    case Verb::kSpeed:
      s.speed = c.a * mc::kDeg;
      break;
    case Verb::kAccel:
      s.accel = c.a * mc::kDeg;
      break;
    case Verb::kKp:
      s.kp = c.a;
      break;
    case Verb::kKd:
      s.kd = c.a;
      break;
    case Verb::kMaxTorque:
      s.max_torque = c.a;
      break;
    case Verb::kZero:
      handle_zero(i);
      return;
    case Verb::kId:
      handle_id(i, static_cast<uint8_t>(c.a));
      return;
    default:
      return;
  }
  print_settings(i);
}

void Controller::handle_motion(uint8_t i, const console::Command& c, uint32_t now_ms) {
  if (!motor_on(i)) return;
  mc::Channel& ch = ch_[i];
  const unsigned n = i + 1;
  mc::Status st = mc::Status::kOk;
  switch (c.verb) {
    case Verb::kHold:
      st = ch.hold();
      if (st == mc::Status::kOk) out::linef("M%u удержание в %.1f°", n, ch.p_ref() / mc::kDeg);
      break;
    case Verb::kMove:
      st = ch.move_to(c.a * mc::kDeg, now_ms);
      break;
    case Verb::kRel:
      st = ch.move_by(c.a * mc::kDeg, now_ms);
      break;
    case Verb::kVel:
      st = ch.velocity(c.a * mc::kDeg);
      if (st == mc::Status::kOk) out::linef("M%u вращение %.1f °/с", n, c.a);
      break;
    case Verb::kCycle:
      st = ch.cycle(c.a * mc::kDeg, static_cast<uint16_t>(c.b), now_ms);
      if (st == mc::Status::kOk) {
        out::linef("M%u цикл: %u раз на %.1f° и обратно", n,
                   static_cast<unsigned>(c.b), c.a);
      }
      break;
    default:
      return;
  }
  if ((c.verb == Verb::kMove || c.verb == Verb::kRel) && st == mc::Status::kOk) {
    out::linef("M%u ход %.1f° → %.1f°, %.2f с", n, ch.p_ref() / mc::kDeg,
               ch.move_target() / mc::kDeg, ch.move_duration_ms() / 1000.0f);
  }
  if (st == mc::Status::kOutOfRange) {
    out::linef("M%u цель вне диапазона ±%.0f°", n, ch.soft_limit() / mc::kDeg);
  } else if (st == mc::Status::kShaftOutOfRange) {
    out::linef("M%u вал за пределом ±%.0f° (позиция %.0f°), управление не начато. "
               "Повернуть вал ближе к нулю или задать ноль: %u zero",
               n, ch.soft_limit() / mc::kDeg, ch.feedback().position / mc::kDeg, n);
  }
}

void Controller::handle_zero(uint8_t i) {
  if (!installed(i)) {
    out::linef("M%u не подключён (ID 0)", i + 1);
    return;
  }
  const mc::Mode mode = ch_[i].mode();
  if (mode != mc::Mode::kOff && mode != mc::Mode::kLimp) {
    out::linef("M%u сначала освободите вал: %u x", i + 1, i + 1);
    return;
  }
  if (!bus_.ok() || !transact(i, Special::kZero)) {
    out::linef("M%u не ответил", i + 1);
    return;
  }
  ch_[i].sync_reference();
  out::linef("M%u ноль задан, позиция %.2f°", i + 1,
             ch_[i].feedback().position / mc::kDeg);
}

void Controller::handle_id(uint8_t i, uint8_t id) {
  if (ch_[i].enabled()) {
    out::linef("Сначала выключите мотор: %u off", i + 1);
    return;
  }
  const uint8_t other = i == 0 ? 1 : 0;
  if (id != 0 && links_[other].id() == id) {
    out::linef("ID %u уже у M%u: у моторов на одной шине ID должны быть разные. "
               "Поменять местами: сначала %u id 0", id, other + 1, other + 1);
    return;
  }
  links_[i].set_id(id);
  const bool saved = nvs_store::save_motor_id(i, id);
  skip_gap_ = true;  // запись во flash останавливает оба ядра на миллисекунды
  const char* where = saved ? ", сохранён в плате" : " (НЕ сохранён в плате)";
  if (id == 0) {
    out::linef("M%u отмечен как не подключённый%s", i + 1, where);
  } else {
    out::linef("M%u: CAN ID %u%s. Проверка: %u on или reset после аварии", i + 1, id,
               where, i + 1);
  }
}

namespace {

// Что значат байты, прочитанные при самой медленной частоте.
const char* explain_probe(const Mcp2515Bus::Probe& p) {
  const bool all_ff = p.canstat == 0xFF && p.canctrl == 0xFF && p.echo_55 == 0xFF &&
                      p.echo_aa == 0xFF;
  const bool all_00 = p.canstat == 0x00 && p.canctrl == 0x00 && p.echo_55 == 0x00 &&
                      p.echo_aa == 0x00;
  const bool reads_ok = (p.canstat & 0xE0) == 0x80 && p.canctrl == 0x87;
  if (p.ok()) return "SPI исправен";
  if (all_ff) {
    return "MISO всё время 1: MCP2515 не отвечает. Проверить 5 В на самом модуле "
           "(VCC–GND), ориентацию модуля на плате, CS (D5 → U7 LV4/HV4 → CS), "
           "MISO (SO → U7 HV3/LV3 → D19), питание U7 (LV 3,3 В, HV 5 В)";
  }
  if (all_00 && p.mirror == 0xA5) {
    return "MISO повторяет MOSI: замыкание SI–SO (выводы 3–4 модуля, HV2–HV3 или "
           "LV2–LV3 у U7, D23–D19)";
  }
  if (all_00) {
    return "MISO всё время 0: MISO замкнут на GND, выход SO модуля неисправен "
           "или у U7 нет 3,3 В на LV";
  }
  if (reads_ok) return "чтение работает, запись нет: MOSI (D23 → U7 LV2/HV2 → SI)";
  return "данные искажены: SCK (D18 → U7 LV1/HV1 → SCK), пайка, скорость";
}

}  // namespace

void Controller::handle_can_diag() {
  if (ch_[0].enabled() || ch_[1].enabled()) {
    out::line("Сначала выключите моторы: * off");
    return;
  }
  if (scan_.active()) scan_.abort();
  out::line("Проверка SPI MCP2515: сброс, CANSTAT (ожидается 0x80), CANCTRL (0x87), "
            "запись в CNF1 0x55 и 0xAA с чтением обратно");
  const uint32_t speeds[] = {1000000, 500000, 250000, 125000, 50000};
  uint32_t fastest = 0;
  Mcp2515Bus::Probe slowest;
  for (uint32_t hz : speeds) {
    const Mcp2515Bus::Probe p = bus_.probe(hz);
    out::linef("  SPI %4lu кГц: CANSTAT 0x%02X, CANCTRL 0x%02X, CNF1 0x%02X/0x%02X, "
               "пустой 0xA5 → 0x%02X — %s",
               static_cast<unsigned long>(hz / 1000), p.canstat, p.canctrl, p.echo_55,
               p.echo_aa, p.mirror, p.ok() ? "исправно" : "ошибка");
    if (p.ok() && fastest == 0) fastest = hz;
    slowest = p;
  }
  if (fastest == 0) {
    out::linef("Итог: %s", explain_probe(slowest));
  } else {
    // Запас вдвое от наибольшей работающей частоты.
    const uint32_t advice = fastest > 50000 ? fastest / 2 : fastest;
    out::linef("Итог: SPI работает до %lu кГц. Рекомендую spi %lu, затем reset",
               static_cast<unsigned long>(fastest / 1000),
               static_cast<unsigned long>(advice / 1000));
  }
  const bool ok = bus_.restart();
  skip_gap_ = true;
  out::linef("MCP2515 на текущей частоте %lu кГц: %s",
             static_cast<unsigned long>(bus_.spi_hz() / 1000),
             ok ? "настроен" : "не настраивается");
}

void Controller::handle_spi(uint32_t khz) {
  if (ch_[0].enabled() || ch_[1].enabled()) {
    out::line("Сначала выключите моторы: * off");
    return;
  }
  if (scan_.active()) scan_.abort();
  const bool ok = bus_.set_spi_hz(khz * 1000);
  const bool saved = nvs_store::save_spi_hz(khz * 1000);
  skip_gap_ = true;
  out::linef("SPI %lu кГц%s, MCP2515 %s", static_cast<unsigned long>(khz),
             saved ? " (сохранено в плате)" : "", ok ? "настроен" : "НЕ ОТВЕЧАЕТ");
  if (ok && monitor_.level() == safety::Level::kFault) out::line("Теперь reset");
}

void Controller::handle_reset(uint32_t now_ms) {
  if (monitor_.level() != safety::Level::kFault) {
    out::line("Аварии нет");
    return;
  }
  const safety::Cause cause = monitor_.fault().cause;
  if (!bus_.ok()) {
    bus_.restart();
    skip_gap_ = true;
  }
  monitor_.update(gather_inputs(now_ms, 0), now_ms);  // свежая оценка входов

  safety::Issue blocking;
  if (!monitor_.reset(&blocking)) {
    char text[160];
    safety::describe(blocking, monitor_.thresholds(), text, sizeof(text));
    out::linef("Сброс невозможен, причина действует: %s", text);
    if (blocking.cause == safety::Cause::kLinkLost) {
      out::linef("Если мотор отключён намеренно: %u off, затем reset", blocking.motor);
    }
    return;
  }
  last_warning_ = safety::Cause::kNone;
  out::line("Авария сброшена. Валы свободны, команды движения принимаются");
  if (cause == safety::Cause::kMotorMissing || cause == safety::Cause::kCanInit) {
    if (bus_.ok()) start_probe(now_ms);
  }
}
