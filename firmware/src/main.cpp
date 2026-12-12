// Прошивка платы управления Kulager V1.0: два AK80-64 по CAN (MCP2515),
// датчики платы, консоль по USB и Wi-Fi, веб-страница.
//
// Задачи:
//   control  ядро 1, высший приоритет, 5 мс — моторы и защиты (controller.cpp)
//   loop()   ядро 1, низкий приоритет — консоль USB и телеметрия
//   sensors  ядро 0 — INA226, DS18B20, OLED (sensor_task.cpp)
//   net      ядро 0 — Wi-Fi, TCP-консоль, веб-страница (net_task.cpp)
//   hangwatch ядро 0 — перезагрузка, если цикл управления завис
//
// Настройки: include/config.h, пароли Wi-Fi: include/wifi_secrets.h.

#include <Arduino.h>
#include <esp_system.h>
#include <rom/ets_sys.h>

#include "command_exec.h"
#include "config.h"
#include "controller.h"
#include "motor_channel.h"
#include "net_task.h"
#include "output.h"
#include "sensor_task.h"
#include "shared.h"
#include "telemetry.h"

namespace {

char g_line[console::kMaxLine];
size_t g_len = 0;
uint32_t g_last_stream_ms = 0;

const char* reset_reason(esp_reset_reason_t r) {
  switch (r) {
    case ESP_RST_POWERON: return "включение питания";
    case ESP_RST_EXT: return "внешний сброс";
    case ESP_RST_SW: return "программная перезагрузка (в том числе после зависания цикла)";
    case ESP_RST_PANIC: return "ошибка программы (panic)";
    case ESP_RST_INT_WDT: return "watchdog прерываний";
    case ESP_RST_TASK_WDT: return "watchdog задач";
    case ESP_RST_WDT: return "watchdog";
    case ESP_RST_DEEPSLEEP: return "выход из сна";
    case ESP_RST_BROWNOUT: return "просадка питания ESP32 (brownout)";
    case ESP_RST_SDIO: return "SDIO";
    default: return "неизвестна";
  }
}

// Цикл управления отмечается каждые 5 мс. Если отметки нет дольше
// kHangRestartMs, ESP32 перезагружается, а при запуске моторы выводятся
// из режима управления.
void hang_watch(void*) {
  for (;;) {
    vTaskDelay(pdMS_TO_TICKS(20));
    const uint32_t hb = shared::last_heartbeat_ms();
    if (hb != 0 && millis() - hb > cfg::kHangRestartMs) {
      ets_printf("\r\nЦикл управления не отвечает, перезагрузка\r\n");
      esp_restart();
    }
  }
}

void read_usb() {
  while (Serial.available()) {
    const char c = static_cast<char>(Serial.read());
    if (c == '\n' || c == '\r') {
      g_line[g_len] = '\0';
      if (g_len > 0) execute_line(g_line, Source::kUsb);
      g_len = 0;
    } else if (g_len < sizeof(g_line) - 1) {
      g_line[g_len++] = c;
    }
  }
}

char level_code(safety::Level l) {
  switch (l) {
    case safety::Level::kNormal: return 'N';
    case safety::Level::kWarning: return 'W';
    case safety::Level::kFault: return 'F';
  }
  return 'N';
}

void stream_tick() {
  const uint32_t period = shared::stream_period_ms();
  if (period == 0) return;
  const uint32_t now = millis();
  if (now - g_last_stream_ms < period) return;
  g_last_stream_ms = now;

  const ControlSnapshot c = shared::control();
  const SensorSnapshot s = shared::sensors();
  const bool sensors_fresh =
      s.valid && static_cast<int32_t>(now - s.t_ms) < static_cast<int32_t>(cfg::kSensorsStaleMs);
  console::Sample smp;
  smp.t_ms = now;
  smp.state = level_code(c.level);
  smp.vbat_valid = c.vbat_valid;
  smp.vbat_v = c.vbat_v;
  smp.board_valid = sensors_fresh && s.temp_ok;
  smp.board_c = s.board_c;
  for (uint8_t i = 0; i < 2; i++) {
    const MotorView& m = c.m[i];
    console::MotorSample& o = smp.m[i];
    o.mode = m.mode;
    o.ref_deg = m.p_ref / mc::kDeg;
    o.has_fb = m.has_fb;
    o.pos_deg = m.pos / mc::kDeg;
    o.vel_dps = m.vel / mc::kDeg;
    o.torque_nm = m.torque;
    o.temp_c = m.temp_c;
    o.err = m.err;
    o.current_valid = sensors_fresh && s.ina_ok[i];
    o.current_a = s.current_a[i];
  }
  char buf[256];
  console::format_telemetry(smp, buf, sizeof(buf));
  out::line(buf, out::Kind::kTelemetry);
}

}  // namespace

void setup() {
  Serial.setTxBufferSize(4096);
  Serial.begin(cfg::kUsbBaud);
  out::init();
  shared::init();
  out::linef("Kulager ESP32, плата V1.0, прошивка %s", cfg::kFirmwareVersion);
  out::linef("Причина запуска: %s", reset_reason(esp_reset_reason()));

  control_start();
  sensor_start();
  net::start();
  xTaskCreatePinnedToCore(hang_watch, "hangwatch", 2048, nullptr, 10, nullptr, 0);
}

void loop() {
  read_usb();
  stream_tick();
  out::drain(out::Sink::kUsb, Serial);
  vTaskDelay(1);
}
