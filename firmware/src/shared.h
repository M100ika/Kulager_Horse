#pragma once

// Обмен между задачами. Моторами управляет только задача управления:
// остальные кладут команды в очередь и читают снимки состояния.
// Снимки копируются целиком под коротким замком, у каждого есть время.

#include <Arduino.h>

#include "parser.h"
#include "safety.h"

enum class Source : uint8_t { kUsb, kTcp, kWeb, kSystem };
const char* source_name(Source s);

// Почему пришла команда освобождения не от человека.
enum class Note : uint8_t { kNone, kTcpClosed, kWebTimeout };

struct ControlRequest {
  console::Command cmd;
  Source source = Source::kUsb;
  Note note = Note::kNone;
};

struct MotorView {
  uint8_t id = 0;
  char mode = 'O';
  bool polled = false;  // в режиме управления
  bool has_fb = false;
  float p_ref = 0.0f;   // рад
  float pos = 0.0f;     // рад
  float vel = 0.0f;     // рад/с
  float torque = 0.0f;  // Н·м
  int16_t temp_c = 0;
  uint8_t err = 0;
  uint16_t miss_streak = 0;
  float loss_percent = 0.0f;
};

struct ControlSnapshot {
  bool valid = false;
  uint32_t t_ms = 0;
  safety::Level level = safety::Level::kNormal;
  char issue_short[32] = "";
  char issue_text[160] = "";
  bool vbat_valid = false;
  float vbat_v = 0.0f;
  bool can_ok = false;
  bool scanning = false;
  MotorView m[2];
};

struct SensorSnapshot {
  bool valid = false;
  uint32_t t_ms = 0;
  bool mux_ok = false;
  bool ina_ok[2] = {false, false};
  float current_a[2] = {0.0f, 0.0f};
  bool current_saturated[2] = {false, false};
  float bus_v[2] = {0.0f, 0.0f};
  bool temp_ok = false;
  float board_c = 0.0f;
  bool oled_ok = false;
};

namespace shared {

void init();

void publish(const ControlSnapshot& s);
ControlSnapshot control();
void publish(const SensorSnapshot& s);
SensorSnapshot sensors();

bool post(const ControlRequest& r);  // false: очередь заполнена
bool take(ControlRequest& r);        // без ожидания

void set_stream_hz(float hz);
uint32_t stream_period_ms();  // 0 — телеметрия выключена

void heartbeat();  // отметка цикла управления
uint32_t last_heartbeat_ms();

// Просьба к задаче датчиков пройти I2C по всем каналам мультиплексора.
void request_i2c_scan();
bool take_i2c_scan_request();

// Освобождение валов по событию сети. Флаг, а не очередь: не теряется,
// даже если очередь команд заполнена. Проверяет задача управления.
void signal_release(Note note);
Note take_release();

// Веб-страница: после команды движения она должна опрашивать плату.
// Сетевая задача только отмечает события, таймаут проверяет задача
// управления — сетевая может надолго зависнуть на сокете.
void web_set_armed(bool armed);
void web_polled();
bool web_take_timeout(uint32_t now_ms, uint32_t timeout_ms);

}  // namespace shared
