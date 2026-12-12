#include "safety.h"

#include <stdio.h>

#include "ak80_mit.h"

namespace safety {

namespace {

Issue make(Cause cause, uint8_t motor, float value) {
  Issue i;
  i.cause = cause;
  i.motor = motor;
  i.value = value;
  return i;
}

}  // namespace

Issue Monitor::find_fault(const Inputs& in, uint32_t now_ms) {
  if (!in.can_ok) return make(Cause::kCanInit, 0, 0);

  for (uint8_t i = 0; i < 2; i++) {
    const MotorInput& m = in.motor[i];
    if (!m.polled) continue;
    const uint8_t n = i + 1;
    if (m.miss_streak >= t_.link_lost_misses) {
      return make(Cause::kLinkLost, n, m.miss_streak);
    }
    if (m.has_diag && m.error != 0) return make(Cause::kMotorError, n, m.error);
    if (m.has_diag && m.temp_c >= t_.motor_fault_c) {
      return make(Cause::kMotorHot, n, m.temp_c);
    }
  }

  // VBAT: условие должно продержаться vbat_hold_ms, короткие просадки
  // под нагрузкой не считаются.
  const bool low = in.vbat_valid && in.vbat_v < t_.vbat_fault_low;
  const bool high = in.vbat_valid && in.vbat_v > t_.vbat_fault_high;
  if (low || high) {
    if (!vbat_bad_) {
      vbat_bad_ = true;
      vbat_bad_since_ = now_ms;
    }
    if (now_ms - vbat_bad_since_ >= t_.vbat_hold_ms) {
      return make(low ? Cause::kVbatLow : Cause::kVbatHigh, 0, in.vbat_v);
    }
  } else {
    vbat_bad_ = false;
  }

  if (in.board_temp_valid && in.board_temp_c >= t_.board_fault_c) {
    return make(Cause::kBoardHot, 0, in.board_temp_c);
  }
  if (in.loop_gap_ms > t_.loop_gap_ms) {
    return make(Cause::kLoopGap, 0, static_cast<float>(in.loop_gap_ms));
  }
  return Issue();
}

Issue Monitor::find_warning(const Inputs& in, uint32_t now_ms) {
  // Предупреждение VBAT с гистерезисом: включается после vbat_hold_ms ниже
  // vbat_warn_low, снимается выше vbat_warn_clear.
  if (in.vbat_valid) {
    if (vbat_warn_) {
      if (in.vbat_v > t_.vbat_warn_clear) vbat_warn_ = false;
    } else if (in.vbat_v < t_.vbat_warn_low) {
      if (!vbat_low_pending_) {
        vbat_low_pending_ = true;
        vbat_low_since_ = now_ms;
      }
      if (now_ms - vbat_low_since_ >= t_.vbat_hold_ms) vbat_warn_ = true;
    } else {
      vbat_low_pending_ = false;
    }
  }

  for (uint8_t i = 0; i < 2; i++) {
    const MotorInput& m = in.motor[i];
    if (m.polled && m.has_diag && m.temp_c >= t_.motor_warn_c) {
      return make(Cause::kMotorWarm, i + 1, m.temp_c);
    }
  }
  if (vbat_warn_) return make(Cause::kVbatWarnLow, 0, in.vbat_v);
  if (in.board_temp_valid && in.board_temp_c >= t_.board_warn_c) {
    return make(Cause::kBoardWarm, 0, in.board_temp_c);
  }
  if (!in.sensors_fresh) return make(Cause::kSensorsStale, 0, 0);
  for (uint8_t i = 0; i < 2; i++) {
    if (!in.ina_ok[i]) return make(Cause::kInaMissing, i + 1, 0);
  }
  if (!in.temp_sensor_ok) return make(Cause::kTempSensorMissing, 0, 0);
  if (!in.oled_ok) return make(Cause::kOledMissing, 0, 0);
  return Issue();
}

bool Monitor::latch(const Issue& issue) {
  if (latched_ || !issue.active()) return false;
  latched_ = true;
  fault_ = issue;
  fault_count_++;
  return true;
}

bool Monitor::update(const Inputs& in, uint32_t now_ms) {
  active_fault_ = find_fault(in, now_ms);
  warning_ = find_warning(in, now_ms);
  return latch(active_fault_);
}

bool Monitor::trip(const Issue& issue) { return latch(issue); }

bool Monitor::reset(Issue* blocking) {
  if (active_fault_.active()) {
    if (blocking) *blocking = active_fault_;
    return false;
  }
  latched_ = false;
  fault_ = Issue();
  return true;
}

Level Monitor::level() const {
  if (latched_) return Level::kFault;
  return warning_.active() ? Level::kWarning : Level::kNormal;
}

void describe(const Issue& i, const Thresholds& t, char* buf, size_t n) {
  const int m = i.motor;
  switch (i.cause) {
    case Cause::kNone:
      snprintf(buf, n, "нет");
      break;
    case Cause::kCanInit:
      snprintf(buf, n, "MCP2515 не отвечает по SPI: питание 5 В модуля, "
                       "преобразователи уровней, кварц");
      break;
    case Cause::kMotorMissing:
      snprintf(buf, n, "M%d не ответил: питание мотора, CAN, ID (scan)", m);
      break;
    case Cause::kLinkLost:
      snprintf(buf, n, "M%d нет ответа %d команд подряд", m,
               static_cast<int>(i.value));
      break;
    case Cause::kMotorError:
      snprintf(buf, n, "M%d ошибка драйвера: %s", m,
               ak80::error_to_string(static_cast<uint8_t>(i.value)));
      break;
    case Cause::kMotorHot:
      snprintf(buf, n, "M%d перегрев драйвера %d °C, предел %d °C", m,
               static_cast<int>(i.value), t.motor_fault_c);
      break;
    case Cause::kStall:
      snprintf(buf, n, "M%d вал не догоняет уставку: заклинен, перегружен "
                       "или мотор не в режиме управления", m);
      break;
    case Cause::kPositionRange:
      snprintf(buf, n, "M%d вал вышел за предел позиции ±687°: освободить, "
                       "повернуть ближе к нулю или задать ноль (zero)", m);
      break;
    case Cause::kVbatLow:
      snprintf(buf, n, "VBAT %.1f В ниже %.1f В", i.value, t.vbat_fault_low);
      break;
    case Cause::kVbatHigh:
      snprintf(buf, n, "VBAT %.1f В выше %.1f В", i.value, t.vbat_fault_high);
      break;
    case Cause::kBoardHot:
      snprintf(buf, n, "плата %.0f °C, предел %.0f °C", i.value,
               t.board_fault_c);
      break;
    case Cause::kLoopGap:
      snprintf(buf, n, "перерыв цикла управления %.0f мс", i.value);
      break;
    case Cause::kMotorWarm:
      snprintf(buf, n, "M%d нагрелся до %d °C", m, static_cast<int>(i.value));
      break;
    case Cause::kVbatWarnLow:
      snprintf(buf, n, "VBAT %.1f В, батарея садится", i.value);
      break;
    case Cause::kBoardWarm:
      snprintf(buf, n, "плата нагрелась до %.0f °C", i.value);
      break;
    case Cause::kInaMissing:
      snprintf(buf, n, "INA226 мотора %d не отвечает", m);
      break;
    case Cause::kTempSensorMissing:
      snprintf(buf, n, "DS18B20 не отвечает");
      break;
    case Cause::kOledMissing:
      snprintf(buf, n, "OLED не отвечает");
      break;
    case Cause::kSensorsStale:
      snprintf(buf, n, "данные датчиков устарели");
      break;
  }
}

void short_text(const Issue& i, char* buf, size_t n) {
  const int m = i.motor;
  switch (i.cause) {
    case Cause::kNone: snprintf(buf, n, "-"); break;
    case Cause::kCanInit: snprintf(buf, n, "CAN"); break;
    case Cause::kMotorMissing: snprintf(buf, n, "M%d нет", m); break;
    case Cause::kLinkLost: snprintf(buf, n, "M%d связь", m); break;
    case Cause::kMotorError: snprintf(buf, n, "M%d ошибка", m); break;
    case Cause::kMotorHot: snprintf(buf, n, "M%d перегрев", m); break;
    case Cause::kStall: snprintf(buf, n, "M%d заклин", m); break;
    case Cause::kPositionRange: snprintf(buf, n, "M%d предел", m); break;
    case Cause::kVbatLow: snprintf(buf, n, "VBAT низко"); break;
    case Cause::kVbatHigh: snprintf(buf, n, "VBAT высоко"); break;
    case Cause::kBoardHot: snprintf(buf, n, "плата горячая"); break;
    case Cause::kLoopGap: snprintf(buf, n, "цикл"); break;
    case Cause::kMotorWarm: snprintf(buf, n, "M%d нагрев", m); break;
    case Cause::kVbatWarnLow: snprintf(buf, n, "VBAT садится"); break;
    case Cause::kBoardWarm: snprintf(buf, n, "плата тёплая"); break;
    case Cause::kInaMissing: snprintf(buf, n, "INA M%d", m); break;
    case Cause::kTempSensorMissing: snprintf(buf, n, "DS18B20"); break;
    case Cause::kOledMissing: snprintf(buf, n, "OLED"); break;
    case Cause::kSensorsStale: snprintf(buf, n, "датчики"); break;
  }
}

}  // namespace safety
