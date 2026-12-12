#pragma once

// Поиск моторов на шине, как test_bus_scan стенда Mega, но по тактам
// цикла управления, чтобы не останавливать его:
// 1. 1 с слушать шину без передачи: мотор в Servo-режиме сам шлёт
//    расширенные кадры, в MIT-режиме молчит;
// 2. на каждый ID 1..127 отправить вход в режим управления и ждать ответ.
//    Ответившему сразу уходят нулевой момент и выход из режима: вал
//    не двигается.
// Запускать только при выключенных моторах.

#include <stdint.h>

#include "can_bus.h"

class Mcp2515Bus;

class BusScan {
 public:
  void start(uint32_t now_ms);
  void abort();
  bool active() const { return phase_ != Phase::kIdle; }
  void step(Mcp2515Bus& bus, uint32_t now_ms);

 private:
  enum class Phase : uint8_t { kIdle, kListen, kSweep };

  void listen(Mcp2515Bus& bus, uint32_t now_ms);
  void sweep_one(Mcp2515Bus& bus);
  void finish(Mcp2515Bus& bus);

  Phase phase_ = Phase::kIdle;
  uint32_t listen_until_ms_ = 0;
  uint16_t heard_ = 0;
  uint8_t next_id_ = 1;
  uint8_t found_[16] = {};
  uint8_t found_count_ = 0;
  bool duplicate_ = false;
  uint16_t send_failures_ = 0;
};
