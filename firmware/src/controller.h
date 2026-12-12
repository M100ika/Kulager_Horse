#pragma once

// Цикл управления двумя моторами. Работает в своей задаче на ядре 1
// каждые 5 мс: команды из очереди, обмен по CAN с обоими моторами,
// VBAT, защиты, индикация, снимок состояния для остальных задач.
//
// controller.cpp — такт, обмен, защиты;
// controller_commands.cpp — команды консоли;
// controller_print.cpp — вывод состояния и статистики.

#include <Arduino.h>

#include "bus_scan.h"
#include "indicator.h"
#include "mcp2515_bus.h"
#include "motor_channel.h"
#include "motor_link.h"
#include "safety.h"
#include "sensor_math.h"
#include "shared.h"

class Controller {
 public:
  Controller();
  void begin();
  void tick();

 private:
  enum class Special : uint8_t { kEnter, kExit, kZero };

  struct Probe {
    bool active = false;
    uint32_t start_ms = 0;
    uint32_t next_ms = 0;
    bool found[2] = {false, false};
  };

  // ID 0 — мотор не подключён: не опрашивается и не вызывает аварию.
  bool installed(uint8_t i) const { return links_[i].id() != 0; }

  // controller.cpp
  void collect(uint32_t window_us);
  void drain_rx();
  void release_by_note(Note note);
  bool transact(uint8_t i, Special what);
  bool motor_on(uint8_t i);
  void motor_off(uint8_t i);
  void exchange(uint32_t now_ms, float dt);
  void start_probe(uint32_t now_ms);
  void step_probe(uint32_t now_ms);
  safety::Inputs gather_inputs(uint32_t now_ms, uint32_t gap_ms);
  void on_fault_latched();
  void report_warning();
  void release_all();
  void drain_events();
  void publish(uint32_t now_ms);

  // controller_commands.cpp
  void handle(const ControlRequest& r, uint32_t now_ms);
  void handle_stop(const ControlRequest& r);
  void handle_motor(uint8_t i, const console::Command& c, uint32_t now_ms);
  void handle_motion(uint8_t i, const console::Command& c, uint32_t now_ms);
  void handle_zero(uint8_t i);
  void handle_id(uint8_t i, uint8_t id);
  void handle_reset(uint32_t now_ms);
  void handle_can_diag();
  void handle_spi(uint32_t khz);
  bool motion_allowed();

  // controller_print.cpp
  void print_status();
  void print_stats();
  void print_settings(uint8_t i);
  void print_move(uint8_t i, const mc::MoveResult& m);
  void print_move_stats(uint8_t i, const char* label, const mc::MoveStats& s);

  Mcp2515Bus bus_;
  motorlink::MotorLink links_[2];
  mc::Channel ch_[2];
  safety::Monitor monitor_;
  sensors::LowPass vbat_;
  Indicator indicator_;
  BusScan scan_;
  Probe probe_;
  bool lost_[2] = {false, false};   // связь потеряна, ждём ответа
  bool rearm_[2] = {false, false};  // связь вернулась, вход в режим
  bool started_ = false;
  // Перезапуск MCP2515 (10 мс) и запись в NVS останавливают цикл: такой
  // перерыв не авария.
  bool skip_gap_ = false;
  uint32_t handled_us_ = 0;  // сколько прошлый такт выполнял команды
  bool int_warned_ = false;
  uint32_t last_tick_us_ = 0;
  uint32_t tick_max_us_ = 0;
  uint32_t gap_max_ms_ = 0;
  safety::Cause last_warning_ = safety::Cause::kNone;
  uint8_t last_warning_motor_ = 0;
};

void control_start();
