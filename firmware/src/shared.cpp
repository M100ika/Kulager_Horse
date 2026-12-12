#include "shared.h"

#include <freertos/queue.h>

namespace {

portMUX_TYPE g_mux = portMUX_INITIALIZER_UNLOCKED;
ControlSnapshot g_control;
SensorSnapshot g_sensors;
QueueHandle_t g_queue = nullptr;
volatile uint32_t g_stream_period_ms = 0;
volatile uint32_t g_heartbeat_ms = 0;
volatile bool g_i2c_scan = false;
Note g_release = Note::kNone;
bool g_web_armed = false;
uint32_t g_web_poll_ms = 0;

}  // namespace

const char* source_name(Source s) {
  switch (s) {
    case Source::kUsb: return "USB";
    case Source::kTcp: return "TCP";
    case Source::kWeb: return "веб";
    case Source::kSystem: return "система";
  }
  return "?";
}

namespace shared {

void init() { g_queue = xQueueCreate(16, sizeof(ControlRequest)); }

void publish(const ControlSnapshot& s) {
  portENTER_CRITICAL(&g_mux);
  g_control = s;
  portEXIT_CRITICAL(&g_mux);
}

ControlSnapshot control() {
  portENTER_CRITICAL(&g_mux);
  const ControlSnapshot s = g_control;
  portEXIT_CRITICAL(&g_mux);
  return s;
}

void publish(const SensorSnapshot& s) {
  portENTER_CRITICAL(&g_mux);
  g_sensors = s;
  portEXIT_CRITICAL(&g_mux);
}

SensorSnapshot sensors() {
  portENTER_CRITICAL(&g_mux);
  const SensorSnapshot s = g_sensors;
  portEXIT_CRITICAL(&g_mux);
  return s;
}

bool post(const ControlRequest& r) {
  return g_queue != nullptr && xQueueSend(g_queue, &r, 0) == pdTRUE;
}

bool take(ControlRequest& r) {
  return g_queue != nullptr && xQueueReceive(g_queue, &r, 0) == pdTRUE;
}

void set_stream_hz(float hz) {
  g_stream_period_ms = hz > 0.0f ? static_cast<uint32_t>(1000.0f / hz) : 0;
}

uint32_t stream_period_ms() { return g_stream_period_ms; }

void heartbeat() { g_heartbeat_ms = millis(); }

uint32_t last_heartbeat_ms() { return g_heartbeat_ms; }

void signal_release(Note note) {
  portENTER_CRITICAL(&g_mux);
  g_release = note;
  portEXIT_CRITICAL(&g_mux);
}

Note take_release() {
  portENTER_CRITICAL(&g_mux);
  const Note n = g_release;
  g_release = Note::kNone;
  portEXIT_CRITICAL(&g_mux);
  return n;
}

void web_set_armed(bool armed) {
  portENTER_CRITICAL(&g_mux);
  g_web_armed = armed;
  g_web_poll_ms = millis();
  portEXIT_CRITICAL(&g_mux);
}

void web_polled() {
  portENTER_CRITICAL(&g_mux);
  g_web_poll_ms = millis();
  portEXIT_CRITICAL(&g_mux);
}

bool web_take_timeout(uint32_t now_ms, uint32_t timeout_ms) {
  bool expired = false;
  portENTER_CRITICAL(&g_mux);
  // Знаковая разность: опрос мог прийти позже начала такта управления.
  if (g_web_armed && static_cast<int32_t>(now_ms - g_web_poll_ms) >
                         static_cast<int32_t>(timeout_ms)) {
    g_web_armed = false;
    expired = true;
  }
  portEXIT_CRITICAL(&g_mux);
  return expired;
}

void request_i2c_scan() { g_i2c_scan = true; }

bool take_i2c_scan_request() {
  if (!g_i2c_scan) return false;
  g_i2c_scan = false;
  return true;
}

}  // namespace shared
