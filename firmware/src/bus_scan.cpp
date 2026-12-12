#include "bus_scan.h"

#include <Arduino.h>
#include <stdio.h>
#include <string.h>

#include "ak80_mit.h"
#include "mcp2515_bus.h"
#include "output.h"

namespace {

constexpr uint32_t kListenMs = 1000;
constexpr uint8_t kMaxId = 127;
constexpr uint32_t kReplyWindowUs = 2000;
constexpr uint8_t kMaxLoggedFrames = 10;

can::Frame std_frame(uint8_t id, const uint8_t data[8]) {
  can::Frame f;
  f.id = id;
  f.len = 8;
  memcpy(f.data, data, 8);
  return f;
}

void log_frame(const can::Frame& f) {
  char line[160];
  size_t n = snprintf(line, sizeof(line), "Кадр на шине: %s ID 0x%lX, DLC %u, данные",
                      f.extended ? "расширенный" : "стандартный",
                      static_cast<unsigned long>(f.id), f.len);
  for (uint8_t i = 0; i < f.len && n + 4 < sizeof(line); i++) {
    n += snprintf(line + n, sizeof(line) - n, " %02X", f.data[i]);
  }
  out::line(line);
}

void release_motor(Mcp2515Bus& bus, uint8_t id) {
  uint8_t data[8];
  ak80::pack_command({0.0f, 0.0f, 0.0f, 0.0f, 0.0f}, data);
  bus.send(std_frame(id, data));
  delayMicroseconds(500);
  ak80::make_exit_motor_mode(data);
  bus.send(std_frame(id, data));
  delayMicroseconds(500);
  can::Frame f;
  while (bus.receive(f)) {
  }
}

}  // namespace

void BusScan::start(uint32_t now_ms) {
  phase_ = Phase::kListen;
  listen_until_ms_ = now_ms + kListenMs;
  heard_ = 0;
  next_id_ = 1;
  found_count_ = 0;
  duplicate_ = false;
  send_failures_ = 0;
  out::line("Поиск: 1 с слушаю шину, затем опрашиваю ID 1–127 (около 2 с)");
}

void BusScan::abort() {
  if (phase_ == Phase::kIdle) return;
  phase_ = Phase::kIdle;
  out::line("Поиск прерван");
}

void BusScan::step(Mcp2515Bus& bus, uint32_t now_ms) {
  switch (phase_) {
    case Phase::kIdle:
      return;
    case Phase::kListen:
      listen(bus, now_ms);
      return;
    case Phase::kSweep:
      sweep_one(bus);
      if (next_id_ > kMaxId) finish(bus);
      return;
  }
}

void BusScan::listen(Mcp2515Bus& bus, uint32_t now_ms) {
  can::Frame f;
  while (bus.receive(f)) {
    if (heard_ < kMaxLoggedFrames) log_frame(f);
    heard_++;
  }
  if (static_cast<int32_t>(now_ms - listen_until_ms_) < 0) return;
  if (heard_ == 0) {
    out::line("Шина молчит: моторов в Servo-режиме нет");
  } else {
    out::linef("Услышано кадров: %u. Расширенные кадры — мотор в Servo-режиме, "
               "его нужно перевести в MIT в программе CubeMars", heard_);
  }
  phase_ = Phase::kSweep;
}

void BusScan::sweep_one(Mcp2515Bus& bus) {
  const uint8_t id = next_id_++;
  uint8_t data[8];
  ak80::make_enter_motor_mode(data);
  if (!bus.send(std_frame(id, data))) {
    send_failures_++;
    delayMicroseconds(kReplyWindowUs);
    can::Frame drop;
    while (bus.receive(drop)) {
    }
    return;
  }

  uint8_t replies = 0;
  ak80::Feedback fb = {};
  const uint32_t t0 = micros();
  can::Frame f;
  while (micros() - t0 < kReplyWindowUs) {
    if (!bus.receive(f)) continue;
    ak80::Feedback reply;
    if (f.extended || f.rtr || !ak80::unpack_reply(f.data, f.len, reply)) continue;
    if (reply.motor_id != id) continue;
    replies++;
    fb = reply;
  }
  if (replies == 0) return;

  release_motor(bus, id);
  if (found_count_ < sizeof(found_)) found_[found_count_++] = id;
  out::linef("Найден мотор ID %u: позиция %.1f°, %d °C, %s", id,
             fb.position * 57.29578f, fb.temperature_c,
             ak80::error_to_string(fb.error));
  if (replies > 1) {
    duplicate_ = true;
    out::linef("! ID %u ответил %u раза: на шине несколько моторов с этим ID. "
               "Подключайте моторы по одному и смените ID в программе CubeMars",
               id, replies);
  }
}

void BusScan::finish(Mcp2515Bus& bus) {
  phase_ = Phase::kIdle;
  const Mcp2515Bus::Errors e = bus.errors();
  bus.restart();  // кадры без подтверждения не должны висеть в передаче
  if (found_count_ == 0) {
    out::linef("Ни один мотор не ответил. Ошибки CAN: TEC=%u, REC=%u, EFLG=0x%02X. "
               "Проверьте питание моторов, CAN_H/CAN_L, терминаторы, кварц",
               e.tec, e.rec, e.eflg);
    if (send_failures_ > 0) {
      out::linef("Кадры не уходили %u раз: на шине нет ни одного узла, "
                 "подтверждающего передачу", send_failures_);
    }
    return;
  }
  char ids[64] = "";
  size_t n = 0;
  for (uint8_t i = 0; i < found_count_ && n + 6 < sizeof(ids); i++) {
    n += snprintf(ids + n, sizeof(ids) - n, "%s%u", i ? ", " : "", found_[i]);
  }
  out::linef("Поиск завершён, ответили ID: %s. Ошибки CAN: TEC=%u, REC=%u", ids,
             e.tec, e.rec);
  out::line("Назначить: 1 id <N> и 2 id <N>, затем reset");
  if (duplicate_) out::line("! Есть повторяющиеся ID, см. выше");
}
