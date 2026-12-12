#pragma once

// Защиты платы: по входам каждого такта решает «норма / предупреждение /
// авария». Авария защёлкивается и держится до reset(), сброс возможен,
// только когда ни одно условие аварии не выполняется. Освобождение валов
// и вывод сообщений делает цикл управления.
//
// Обязательны для работы MCP2515, связь с моторами и VBAT. Отказ
// необязательной периферии (INA226, DS18B20, OLED) даёт предупреждение.

#include <stddef.h>
#include <stdint.h>

namespace safety {

enum class Level : uint8_t { kNormal, kWarning, kFault };

enum class Cause : uint8_t {
  kNone,
  // аварии
  kCanInit,       // MCP2515 не отвечает
  kMotorMissing,  // мотор не ответил при запуске
  kLinkLost,      // команды подряд без ответа
  kMotorError,    // код ошибки драйвера
  kMotorHot,
  kStall,          // вал не догоняет уставку
  kPositionRange,  // вал вышел за предел позиции при управлении
  kVbatLow,
  kVbatHigh,
  kBoardHot,
  kLoopGap,  // перерыв в цикле управления
  // предупреждения
  kMotorWarm,
  kVbatWarnLow,
  kBoardWarm,
  kInaMissing,
  kTempSensorMissing,
  kOledMissing,
  kSensorsStale,
};

struct Issue {
  Cause cause = Cause::kNone;
  uint8_t motor = 0;  // 0 — плата, 1 или 2 — мотор
  float value = 0.0f;
  bool active() const { return cause != Cause::kNone; }
};

struct Thresholds {
  float vbat_fault_low = 33.0f;
  float vbat_fault_high = 45.0f;
  float vbat_warn_low = 34.0f;
  float vbat_warn_clear = 34.5f;
  uint32_t vbat_hold_ms = 500;
  int16_t motor_warn_c = 60;
  int16_t motor_fault_c = 70;
  float board_warn_c = 60.0f;
  float board_fault_c = 75.0f;
  uint32_t loop_gap_ms = 20;
  uint16_t link_lost_misses = 10;
};

struct MotorInput {
  bool polled = false;  // мотор в режиме управления и опрашивается
  uint16_t miss_streak = 0;
  bool has_diag = false;
  uint8_t error = 0;
  int16_t temp_c = 0;
};

struct Inputs {
  bool can_ok = true;
  MotorInput motor[2];
  bool vbat_valid = false;
  float vbat_v = 0.0f;
  bool board_temp_valid = false;
  float board_temp_c = 0.0f;
  bool sensors_fresh = true;
  bool ina_ok[2] = {true, true};
  bool temp_sensor_ok = true;
  bool oled_ok = true;
  uint32_t loop_gap_ms = 0;
};

class Monitor {
 public:
  explicit Monitor(const Thresholds& t = Thresholds()) : t_(t) {}

  // true, если авария защёлкнулась в этом вызове.
  bool update(const Inputs& in, uint32_t now_ms);
  // Авария, найденная вне монитора: заклинивание, мотор не ответил.
  bool trip(const Issue& issue);
  // false, если условие аварии ещё действует; оно попадает в *blocking.
  bool reset(Issue* blocking);

  Level level() const;
  const Issue& fault() const { return fault_; }      // первая причина
  const Issue& warning() const { return warning_; }  // текущее предупреждение
  uint32_t fault_count() const { return fault_count_; }
  const Thresholds& thresholds() const { return t_; }

 private:
  Issue find_fault(const Inputs& in, uint32_t now_ms);
  Issue find_warning(const Inputs& in, uint32_t now_ms);
  bool latch(const Issue& issue);

  Thresholds t_;
  bool latched_ = false;
  Issue fault_;
  Issue warning_;
  Issue active_fault_;  // условие аварии в последнем update()
  uint32_t fault_count_ = 0;
  bool vbat_bad_ = false;
  uint32_t vbat_bad_since_ = 0;
  bool vbat_low_pending_ = false;
  uint32_t vbat_low_since_ = 0;
  bool vbat_warn_ = false;
};

// Полный текст для консоли, например «M2 нет ответа 12 команд подряд».
void describe(const Issue& issue, const Thresholds& t, char* buf, size_t n);
// Короткая надпись для OLED, например «M2 связь».
void short_text(const Issue& issue, char* buf, size_t n);

}  // namespace safety
