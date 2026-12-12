#include "parser.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

namespace console {

namespace {

enum class MotorRule : uint8_t { kForbidden, kRequired, kOptional, kSingle };

struct ArgSpec {
  float lo, hi;
  bool integer;
};

struct VerbSpec {
  const char* name;
  const char* alias;
  Verb verb;
  MotorRule motor;
  uint8_t nargs;
  ArgSpec args[2];
};

constexpr float L = kPositionLimitDeg;

const VerbSpec kVerbs[] = {
    {"help", "?", Verb::kHelp, MotorRule::kForbidden, 0, {}},
    {"s", "status", Verb::kStatus, MotorRule::kForbidden, 0, {}},
    {"x", "stop", Verb::kStop, MotorRule::kOptional, 0, {}},
    {"stream", nullptr, Verb::kStream, MotorRule::kForbidden, 1, {{0, 100, false}}},
    {"scan", nullptr, Verb::kScan, MotorRule::kForbidden, 0, {}},
    {"reset", nullptr, Verb::kReset, MotorRule::kForbidden, 0, {}},
    {"wifi", nullptr, Verb::kWifi, MotorRule::kForbidden, 0, {}},
    {"i2c", nullptr, Verb::kI2cScan, MotorRule::kForbidden, 0, {}},
    {"can", nullptr, Verb::kCanDiag, MotorRule::kForbidden, 0, {}},
    {"spi", nullptr, Verb::kSpi, MotorRule::kForbidden, 1, {{50, 10000, true}}},
    {"on", nullptr, Verb::kOn, MotorRule::kRequired, 0, {}},
    {"off", nullptr, Verb::kOff, MotorRule::kRequired, 0, {}},
    {"hold", nullptr, Verb::kHold, MotorRule::kRequired, 0, {}},
    {"zero", nullptr, Verb::kZero, MotorRule::kRequired, 0, {}},
    {"m", "move", Verb::kMove, MotorRule::kRequired, 1, {{-L, L, false}}},
    {"r", "rel", Verb::kRel, MotorRule::kRequired, 1, {{-2 * L, 2 * L, false}}},
    {"v", "vel", Verb::kVel, MotorRule::kRequired, 1,
     {{-kSpeedLimitDps, kSpeedLimitDps, false}}},
    {"c", "cycle", Verb::kCycle, MotorRule::kRequired, 2,
     {{-2 * L, 2 * L, false}, {1, 1000, true}}},
    {"speed", nullptr, Verb::kSpeed, MotorRule::kRequired, 1,
     {{1, kSpeedLimitDps, false}}},
    {"accel", nullptr, Verb::kAccel, MotorRule::kRequired, 1,
     {{10, kAccelLimitDps2, false}}},
    {"kp", nullptr, Verb::kKp, MotorRule::kRequired, 1, {{1, 200, false}}},
    {"kd", nullptr, Verb::kKd, MotorRule::kRequired, 1, {{0, 5, false}}},
    {"maxt", nullptr, Verb::kMaxTorque, MotorRule::kRequired, 1, {{1, 60, false}}},
    // 0 — мотор не подключён: не опрашивается и не вызывает аварию.
    {"id", nullptr, Verb::kId, MotorRule::kSingle, 1, {{0, 127, true}}},
};

bool eq(const char* a, const char* b) { return b && strcmp(a, b) == 0; }

const VerbSpec* find_verb(const char* word) {
  for (const VerbSpec& v : kVerbs) {
    if (eq(word, v.name) || eq(word, v.alias)) return &v;
  }
  return nullptr;
}

Error parse_arg(const char* s, const ArgSpec& spec, float& out, Result& r) {
  r.lo = spec.lo;
  r.hi = spec.hi;
  if (s == nullptr) return Error::kMissingArg;
  char* end = nullptr;
  const float x = strtof(s, &end);
  if (end == s || *end != '\0' || !isfinite(x)) return Error::kBadNumber;
  if (spec.integer && floorf(x) != x) return Error::kNotInteger;
  if (x < spec.lo || x > spec.hi) return Error::kOutOfRange;
  out = x;
  return Error::kNone;
}

Result fail(Result r, Error e) {
  r.error = e;
  return r;
}

// Подкоманды без числовых аргументов: stats [reset], debug hang.
bool parse_word_command(const char* verb, char* const* rest, int nrest,
                        Result& r) {
  if (eq(verb, "stats")) {
    if (nrest == 0) {
      r.cmd.verb = Verb::kStats;
    } else if (nrest == 1 && eq(rest[0], "reset")) {
      r.cmd.verb = Verb::kStatsReset;
    } else {
      r.error = Error::kUnknown;
    }
    return true;
  }
  if (eq(verb, "debug")) {
    if (nrest == 1 && eq(rest[0], "hang")) {
      r.cmd.verb = Verb::kDebugHang;
    } else {
      r.error = Error::kUnknown;
    }
    return true;
  }
  return false;
}

}  // namespace

Result parse(const char* line) {
  Result r;
  char buf[kMaxLine];
  strncpy(buf, line ? line : "", sizeof(buf) - 1);
  buf[sizeof(buf) - 1] = '\0';
  for (char* c = buf; *c; c++) {
    if (*c == ',') {
      *c = '.';
    } else if (*c >= 'A' && *c <= 'Z') {
      *c = static_cast<char>(*c - 'A' + 'a');
    }
  }

  // strtok_r: разбор вызывают несколько задач одновременно.
  char* tok[6];
  int n = 0;
  char* save = nullptr;
  for (char* t = strtok_r(buf, " \t\r\n", &save); t && n < 6;
       t = strtok_r(nullptr, " \t\r\n", &save)) {
    tok[n++] = t;
  }
  if (n == 0) return fail(r, Error::kEmpty);

  int i = 0;
  if (eq(tok[0], "1")) {
    r.cmd.target = Target::kMotor1;
  } else if (eq(tok[0], "2")) {
    r.cmd.target = Target::kMotor2;
  } else if (eq(tok[0], "*")) {
    r.cmd.target = Target::kBoth;
  }
  if (r.cmd.target != Target::kNone) i = 1;
  if (i >= n) return fail(r, Error::kNeedMotor);

  const char* word = tok[i];
  char* const* rest = tok + i + 1;
  const int nrest = n - i - 1;

  if (parse_word_command(word, rest, nrest, r)) {
    if (r.error == Error::kNone && r.cmd.target != Target::kNone) {
      r.error = Error::kNoMotorAllowed;
    }
    return r;
  }

  const VerbSpec* spec = find_verb(word);
  if (spec == nullptr) return fail(r, Error::kUnknown);
  r.cmd.verb = spec->verb;

  switch (spec->motor) {
    case MotorRule::kForbidden:
      if (r.cmd.target != Target::kNone) return fail(r, Error::kNoMotorAllowed);
      break;
    case MotorRule::kRequired:
      if (r.cmd.target == Target::kNone) return fail(r, Error::kNeedMotor);
      break;
    case MotorRule::kOptional:
      if (r.cmd.target == Target::kNone) r.cmd.target = Target::kBoth;
      break;
    case MotorRule::kSingle:
      if (r.cmd.target == Target::kNone) return fail(r, Error::kNeedMotor);
      if (r.cmd.target == Target::kBoth) return fail(r, Error::kBothNotAllowed);
      break;
  }

  float* out[2] = {&r.cmd.a, &r.cmd.b};
  for (uint8_t k = 0; k < spec->nargs; k++) {
    const char* s = k < nrest ? rest[k] : nullptr;
    const Error e = parse_arg(s, spec->args[k], *out[k], r);
    if (e != Error::kNone) return fail(r, e);
  }
  if (nrest > spec->nargs) return fail(r, Error::kExtraArg);
  return r;
}

bool is_motion(Verb v) {
  switch (v) {
    case Verb::kOn:
    case Verb::kHold:
    case Verb::kMove:
    case Verb::kRel:
    case Verb::kVel:
    case Verb::kCycle:
      return true;
    default:
      return false;
  }
}

void describe_error(const Result& r, char* buf, size_t n) {
  const bool integer = r.error == Error::kNotInteger;
  switch (r.error) {
    case Error::kNone:
    case Error::kEmpty:
      buf[0] = '\0';
      break;
    case Error::kUnknown:
      snprintf(buf, n, "Неизвестная команда, список: help");
      break;
    case Error::kNeedMotor:
      snprintf(buf, n, "Укажите мотор: 1, 2 или *, например 1 m 90");
      break;
    case Error::kNoMotorAllowed:
      snprintf(buf, n, "Эта команда без номера мотора");
      break;
    case Error::kBothNotAllowed:
      snprintf(buf, n, "Только для одного мотора: 1 id <N> или 2 id <N>");
      break;
    case Error::kExtraArg:
      snprintf(buf, n, "Лишние аргументы, см. help");
      break;
    case Error::kMissingArg:
    case Error::kBadNumber:
    case Error::kNotInteger:
    case Error::kOutOfRange:
      snprintf(buf, n, "Нужно %s от %.1f до %.1f", integer ? "целое число" : "число",
               r.lo, r.hi);
      break;
  }
}

}  // namespace console
