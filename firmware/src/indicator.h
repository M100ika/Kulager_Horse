#pragma once

// Светодиод ERROR и зуммер. ERROR: не горит — норма, мигает 1 Гц —
// предупреждение, горит — авария. Зуммер звучит только на переходах.
// Светодиод WIFI ведёт сетевая задача, ESPNOW пока не используется.

#include <Arduino.h>

#include "safety.h"

class Indicator {
 public:
  enum class Beep : uint8_t { kShort, kWarning, kFault };

  void begin();
  void lamp_test();  // все светодиоды и короткий сигнал на 0,5 с, блокирует
  void beep(Beep pattern);
  void update(uint32_t now_ms, safety::Level level);

 private:
  const uint16_t* pattern_ = nullptr;  // длительности: вкл, выкл, вкл...
  uint8_t pattern_len_ = 0;
  uint8_t step_ = 0;
  uint32_t step_start_ms_ = 0;
  bool start_pending_ = false;
};
