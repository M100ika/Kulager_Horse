// Вывод состояния, настроек и статистики задачи управления.

#include <stdio.h>

#include "config.h"
#include "controller.h"
#include "output.h"

namespace {

const char* yes_no(bool ok) { return ok ? "есть" : "НЕТ"; }

float deg(float rad) { return rad / mc::kDeg; }

}  // namespace

void Controller::print_settings(uint8_t i) {
  const mc::Settings& s = ch_[i].settings();
  out::linef("M%u настройки: speed %.0f °/с, accel %.0f °/с², kp %.1f, kd %.2f, "
             "maxt %.1f Н·м, предел позиции ±%.0f°",
             i + 1, deg(s.speed), deg(s.accel), s.kp, s.kd, s.max_torque,
             deg(ch_[i].soft_limit()));
}

void Controller::print_status() {
  char text[160];
  switch (monitor_.level()) {
    case safety::Level::kNormal:
      out::line("Состояние: норма");
      break;
    case safety::Level::kWarning:
      safety::describe(monitor_.warning(), monitor_.thresholds(), text, sizeof(text));
      out::linef("Состояние: предупреждение, %s", text);
      break;
    case safety::Level::kFault:
      safety::describe(monitor_.fault(), monitor_.thresholds(), text, sizeof(text));
      out::linef("Состояние: АВАРИЯ, %s. Сброс: reset", text);
      break;
  }

  const SensorSnapshot s = shared::sensors();
  const Mcp2515Bus::Errors e = bus_.errors();
  char board_t[24] = "нет данных";
  if (s.valid && s.temp_ok) snprintf(board_t, sizeof(board_t), "%.1f °C", s.board_c);
  out::linef("Плата: VBAT %.2f В, температура %s, CAN %s (TEC %u, REC %u, EFLG 0x%02X)",
             vbat_.value(), board_t, bus_.ok() ? "исправен" : "НЕ РАБОТАЕТ", e.tec,
             e.rec, e.eflg);
  out::linef("Датчики: мультиплексор %s, INA226 M1 %s, M2 %s, DS18B20 %s, OLED %s",
             yes_no(s.mux_ok), yes_no(s.ina_ok[0]), yes_no(s.ina_ok[1]),
             yes_no(s.temp_ok), yes_no(s.oled_ok));
  if (bus_.int_broken()) out::line("Линия INT MCP2515 не работает, опрос по SPI");

  for (uint8_t i = 0; i < 2; i++) {
    const mc::Channel& ch = ch_[i];
    const unsigned n = i + 1;
    if (!installed(i)) {
      out::linef("M%u не подключён (ID 0). Задать ID: %u id <N>", n, n);
      continue;
    }
    if (ch.mode() == mc::Mode::kHold || ch.mode() == mc::Mode::kMove ||
        ch.mode() == mc::Mode::kVel) {
      out::linef("M%u (ID %u): %s, уставка %.1f°", n, links_[i].id(),
                 mc::mode_name(ch.mode()), deg(ch.p_ref()));
    } else {
      out::linef("M%u (ID %u): %s", n, links_[i].id(), mc::mode_name(ch.mode()));
    }
    if (ch.has_feedback()) {
      const ak80::Feedback& fb = ch.feedback();
      out::linef("   %sпозиция %.1f°, скорость %.1f °/с, момент %.2f Н·м, %d °C, %s",
                 ch.enabled() ? "" : "последний ответ: ", deg(fb.position),
                 deg(fb.velocity), fb.torque, fb.temperature_c,
                 ak80::error_to_string(fb.error));
    } else {
      out::linef("   ответов ещё не было: %u on", n);
    }
    if (s.valid && s.ina_ok[i]) {
      const char* note = s.current_saturated[i] ? " (упёрлось в предел измерения)"
                         : cfg::kShuntCalibrated ? ""
                                                 : " (недостоверно: шунт не откалиброван)";
      out::linef("   ток %.3f А%s", s.current_a[i], note);
    }
    out::linef("   связь: потери %.2f %%, подряд без ответа %u",
               links_[i].stats().loss_percent(), links_[i].miss_streak());
    print_settings(i);
  }
}

void Controller::print_move(uint8_t i, const mc::MoveResult& m) {
  char leg[16] = "";
  if (m.legs) snprintf(leg, sizeof(leg), " %u/%u", m.leg, m.legs);
  out::linef("M%u Ход%s: %.1f° → %.1f° за %.2f с, ошибка %.2f°, отставание до %.1f°, "
             "пик момента %.2f Н·м",
             i + 1, leg, deg(m.from), deg(m.to), m.duration_s, deg(m.err),
             deg(m.lag_max), m.torque_peak);
}

void Controller::print_move_stats(uint8_t i, const char* label, const mc::MoveStats& s) {
  out::linef("M%u %s: ходов %u, ошибка в конце: средняя %.2f°, СКО %.2f°, "
             "наибольшая %.2f°; отставание до %.1f°, пик момента %.2f Н·м",
             i + 1, label, s.n, deg(s.err_mean), deg(s.err_sd()), deg(s.err_abs_max),
             deg(s.lag_max), s.torque_peak);
}

void Controller::print_stats() {
  for (uint8_t i = 0; i < 2; i++) {
    const motorlink::Stats& l = links_[i].stats();
    const mc::Stats& c = ch_[i].stats();
    const unsigned n = i + 1;
    out::linef("M%u связь: команд %lu, ответов %lu (потери %.2f %%), задержка средняя "
               "%lu мкс, наибольшая %lu мкс, подряд без ответа до %u, опоздавших %lu, "
               "не отправлено %lu",
               n, static_cast<unsigned long>(l.sent), static_cast<unsigned long>(l.replies),
               l.loss_percent(), static_cast<unsigned long>(l.rtt_mean_us()),
               static_cast<unsigned long>(l.rtt_max_us), l.miss_streak_max,
               static_cast<unsigned long>(l.late),
               static_cast<unsigned long>(l.send_failures));
    if (c.moves.n == 0) {
      out::linef("M%u ходов не было", n);
    } else {
      print_move_stats(i, "ходы", c.moves);
    }
    char temp[32] = "нет данных";  // кириллица в UTF-8 — 2 байта на букву
    if (c.temp_max != INT16_MIN) snprintf(temp, sizeof(temp), "%d °C", c.temp_max);
    out::linef("M%u наибольшие: момент %.2f Н·м, скорость %.1f °/с, температура %s; "
               "ограничение момента %lu тактов",
               n, c.torque_abs_max, deg(c.speed_abs_max), temp,
               static_cast<unsigned long>(c.clamps));
  }
  out::linef("Цикл управления: наибольший такт %lu мкс, наибольший перерыв %lu мс; "
             "аварий %lu; пропущено строк USB %lu, TCP %lu",
             static_cast<unsigned long>(tick_max_us_),
             static_cast<unsigned long>(gap_max_ms_),
             static_cast<unsigned long>(monitor_.fault_count()),
             static_cast<unsigned long>(out::dropped(out::Sink::kUsb)),
             static_cast<unsigned long>(out::dropped(out::Sink::kTcp)));
}
