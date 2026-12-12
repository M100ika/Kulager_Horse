#pragma once

// Разбор строк консоли: «<мотор> <команда> [аргументы]», мотор 1, 2 или *.
// Команды движения и настройки без номера мотора не принимаются;
// исключение — x, который без номера освобождает оба вала.
// Углы в градусах выходного вала, дробные числа через точку или запятую.

#include <stddef.h>
#include <stdint.h>

namespace console {

enum class Target : uint8_t { kNone, kMotor1, kMotor2, kBoth };

enum class Verb : uint8_t {
  // общие
  kHelp,
  kStatus,
  kStop,
  kStats,
  kStatsReset,
  kStream,
  kScan,
  kReset,
  kWifi,
  kI2cScan,
  kCanDiag,
  kSpi,
  kDebugHang,
  // мотора
  kOn,
  kOff,
  kHold,
  kMove,
  kRel,
  kVel,
  kCycle,
  kSpeed,
  kAccel,
  kKp,
  kKd,
  kMaxTorque,
  kZero,
  kId,
};

struct Command {
  Target target = Target::kNone;
  Verb verb = Verb::kHelp;
  float a = 0.0f;
  float b = 0.0f;
};

enum class Error : uint8_t {
  kNone,
  kEmpty,
  kUnknown,
  kNeedMotor,
  kNoMotorAllowed,
  kBothNotAllowed,
  kMissingArg,
  kBadNumber,
  kNotInteger,
  kOutOfRange,
  kExtraArg,
};

struct Result {
  Error error = Error::kNone;
  Command cmd;
  float lo = 0.0f;  // допустимый диапазон для сообщения об ошибке
  float hi = 0.0f;
};

constexpr size_t kMaxLine = 96;
constexpr float kPositionLimitDeg = 687.5494f;  // 12 рад
constexpr float kSpeedLimitDps = 300.0f;
constexpr float kAccelLimitDps2 = 1000.0f;

Result parse(const char* line);
bool is_motion(Verb v);  // команда может сдвинуть вал
void describe_error(const Result& r, char* buf, size_t n);

}  // namespace console
