#include "indicator.h"

#include "board_pins.h"

namespace {
const uint16_t kShortBeep[] = {100};
const uint16_t kWarningBeep[] = {150};
const uint16_t kFaultBeep[] = {400, 200, 400, 200, 400};
}  // namespace

void Indicator::begin() {
  for (uint8_t pin : {pins::kLedWifi, pins::kLedEspNow, pins::kLedError, pins::kBuzzer}) {
    pinMode(pin, OUTPUT);
    digitalWrite(pin, LOW);
  }
}

void Indicator::lamp_test() {
  for (uint8_t pin : {pins::kLedWifi, pins::kLedEspNow, pins::kLedError}) {
    digitalWrite(pin, HIGH);
  }
  digitalWrite(pins::kBuzzer, HIGH);
  delay(100);
  digitalWrite(pins::kBuzzer, LOW);
  delay(400);
  for (uint8_t pin : {pins::kLedWifi, pins::kLedEspNow, pins::kLedError}) {
    digitalWrite(pin, LOW);
  }
}

void Indicator::beep(Beep pattern) {
  switch (pattern) {
    case Beep::kShort:
      pattern_ = kShortBeep;
      pattern_len_ = sizeof(kShortBeep) / sizeof(kShortBeep[0]);
      break;
    case Beep::kWarning:
      pattern_ = kWarningBeep;
      pattern_len_ = sizeof(kWarningBeep) / sizeof(kWarningBeep[0]);
      break;
    case Beep::kFault:
      pattern_ = kFaultBeep;
      pattern_len_ = sizeof(kFaultBeep) / sizeof(kFaultBeep[0]);
      break;
  }
  step_ = 0;
  start_pending_ = true;
}

void Indicator::update(uint32_t now_ms, safety::Level level) {
  bool error_led = false;
  switch (level) {
    case safety::Level::kNormal: error_led = false; break;
    case safety::Level::kWarning: error_led = (now_ms / 500) % 2 == 0; break;
    case safety::Level::kFault: error_led = true; break;
  }
  digitalWrite(pins::kLedError, error_led ? HIGH : LOW);

  if (pattern_ == nullptr) return;
  if (start_pending_) {
    start_pending_ = false;
    step_start_ms_ = now_ms;
  }
  while (pattern_ != nullptr && now_ms - step_start_ms_ >= pattern_[step_]) {
    step_start_ms_ += pattern_[step_];
    if (++step_ >= pattern_len_) pattern_ = nullptr;
  }
  // Чётные шаги — звук, нечётные — пауза.
  digitalWrite(pins::kBuzzer, pattern_ != nullptr && step_ % 2 == 0 ? HIGH : LOW);
}
