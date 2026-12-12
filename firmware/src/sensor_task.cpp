#include "sensor_task.h"

#include <U8g2lib.h>
#include <Wire.h>
#include <stdio.h>

#include "board_io.h"
#include "board_pins.h"
#include "config.h"
#include "net_task.h"
#include "output.h"
#include "sensor_math.h"
#include "shared.h"

namespace {

constexpr uint32_t kPeriodMs = 20;
constexpr uint32_t kOledPeriodMs = 200;
constexpr uint32_t kDsConversionMs = 800;
constexpr uint32_t kRetryMs = 2000;

struct Devices {
  board::Tca9548a mux{Wire, cfg::kMuxAddr};
  board::Ina226 ina{Wire, cfg::kInaAddr};  // у обоих INA226 один адрес, разные каналы
  board::Ds18b20 ds{pins::kOneWire};
  U8G2_SSD1306_128X64_NONAME_F_HW_I2C oled{U8G2_R0, U8X8_PIN_NONE};
};

struct State {
  SensorSnapshot snap;
  bool ina_ready[2] = {false, false};
  bool oled_ready = false;
  bool ds_converting = false;
  uint32_t ds_started_ms = 0;
  uint32_t last_oled_ms = 0;
  uint32_t last_retry_ms = 0;
};

void init_ina(Devices& d, State& st, uint8_t i) {
  st.ina_ready[i] = st.snap.mux_ok && d.mux.select(cfg::kInaMuxChannel[i]) &&
                    board::i2c_present(Wire, cfg::kInaAddr) && d.ina.begin();
  st.snap.ina_ok[i] = st.ina_ready[i];
}

const char* channel_label(uint8_t ch) {
  if (ch == cfg::kInaMuxChannel[0]) return "INA226 M1";
  if (ch == cfg::kInaMuxChannel[1]) return "INA226 M2";
  if (ch == cfg::kOledMuxChannel) return "OLED";
  if (ch == 3) return "резерв 1";
  if (ch == 4) return "резерв 2";
  return "не разведён";
}

// Адреса 0x08–0x77, кроме самого мультиплексора, через пробел.
void list_addresses(char* buf, size_t n) {
  size_t len = 0;
  buf[0] = '\0';
  for (uint8_t addr = 0x08; addr <= 0x77; addr++) {
    if (addr == cfg::kMuxAddr || !board::i2c_present(Wire, addr)) continue;
    len += snprintf(buf + len, n - len, " 0x%02X", addr);
    if (len >= n) break;
  }
  if (buf[0] == '\0') snprintf(buf, n, " нет");
}

void i2c_scan(Devices& d) {
  char found[96];
  const bool mux = d.mux.present() && d.mux.deselect();
  list_addresses(found, sizeof(found));
  out::linef("I2C основная шина:%s; TCA9548A 0x%02X %s", found, cfg::kMuxAddr,
             mux ? "отвечает" : "НЕ ОТВЕЧАЕТ");
  if (!mux) return;
  for (uint8_t ch = 0; ch < 8; ch++) {
    if (!d.mux.select(ch)) continue;
    list_addresses(found, sizeof(found));
    out::linef("I2C канал %u (%s):%s", ch, channel_label(ch), found);
  }
  d.mux.deselect();
  out::linef("Ожидается: INA226 0x%02X на каналах %u и %u, OLED 0x%02X на канале %u. "
             "На каналах 0 и 1 платы V1.0 нет подтяжек SDA/SCL",
             cfg::kInaAddr, cfg::kInaMuxChannel[0], cfg::kInaMuxChannel[1],
             cfg::kOledAddr, cfg::kOledMuxChannel);
}

void init_oled(Devices& d, State& st) {
  const bool present = st.snap.mux_ok && d.mux.select(cfg::kOledMuxChannel) &&
                       board::i2c_present(Wire, cfg::kOledAddr);
  if (present && !st.oled_ready) {
    d.oled.setI2CAddress(cfg::kOledAddr * 2);
    d.oled.setBusClock(cfg::kI2cHz);
    d.oled.begin();
    d.oled.enableUTF8Print();
  }
  st.oled_ready = present;
  st.snap.oled_ok = present;
}

void init_devices(Devices& d, State& st) {
  st.snap.mux_ok = d.mux.present();
  for (uint8_t i = 0; i < 2; i++) {
    if (!st.ina_ready[i]) init_ina(d, st, i);
  }
  if (!st.oled_ready) init_oled(d, st);
}

void report(const State& st, const SensorSnapshot& before) {
  const SensorSnapshot& s = st.snap;
  if (s.mux_ok != before.mux_ok || s.ina_ok[0] != before.ina_ok[0] ||
      s.ina_ok[1] != before.ina_ok[1] || s.oled_ok != before.oled_ok ||
      s.temp_ok != before.temp_ok || !before.valid) {
    out::linef("Датчики: TCA9548A %s, INA226 M1 %s, M2 %s, OLED %s, DS18B20 %s",
               s.mux_ok ? "есть" : "НЕТ", s.ina_ok[0] ? "есть" : "НЕТ",
               s.ina_ok[1] ? "есть" : "НЕТ", s.oled_ok ? "есть" : "НЕТ",
               s.temp_ok ? "есть" : "нет данных");
  }
}

void read_currents(Devices& d, State& st) {
  for (uint8_t i = 0; i < 2; i++) {
    if (!st.ina_ready[i]) continue;
    int16_t shunt = 0;
    uint16_t bus = 0;
    if (d.mux.select(cfg::kInaMuxChannel[i]) && d.ina.read(shunt, bus)) {
      st.snap.current_a[i] = sensors::ina_current(shunt, cfg::kShuntOhm[i]);
      st.snap.current_saturated[i] = sensors::ina_saturated(shunt);
      st.snap.bus_v[i] = sensors::ina_bus_voltage(bus);
    } else {
      st.ina_ready[i] = false;
      st.snap.ina_ok[i] = false;
    }
  }
}

void step_temperature(Devices& d, State& st, uint32_t now_ms) {
  if (!st.ds_converting) {
    st.ds_converting = d.ds.start_conversion();
    st.ds_started_ms = now_ms;
    if (!st.ds_converting) st.snap.temp_ok = false;
    return;
  }
  if (now_ms - st.ds_started_ms < kDsConversionMs) return;
  float c = 0.0f;
  st.snap.temp_ok = d.ds.read(c);
  if (st.snap.temp_ok) st.snap.board_c = c;
  st.ds_converting = false;
}

void motor_line(const MotorView& m, uint8_t n, char* buf, size_t len) {
  if (!m.has_fb) {
    snprintf(buf, len, "M%u %c нет ответа", n, m.mode);
    return;
  }
  snprintf(buf, len, "M%u %c%+7.1f°%5.1f %2d°", n, m.mode, m.pos * 57.29578f, m.torque,
           m.temp_c);
}

void draw_oled(Devices& d, State& st) {
  if (!st.oled_ready) return;
  if (!d.mux.select(cfg::kOledMuxChannel) || !board::i2c_present(Wire, cfg::kOledAddr)) {
    st.oled_ready = false;
    st.snap.oled_ok = false;
    return;
  }
  const ControlSnapshot c = shared::control();
  char lines[5][48];
  switch (c.level) {
    case safety::Level::kNormal: snprintf(lines[0], sizeof(lines[0]), "НОРМА"); break;
    case safety::Level::kWarning:
      snprintf(lines[0], sizeof(lines[0]), "ПРЕД: %s", c.issue_short);
      break;
    case safety::Level::kFault:
      snprintf(lines[0], sizeof(lines[0]), "АВАРИЯ: %s", c.issue_short);
      break;
  }
  char vbat[16] = "VBAT --";
  if (c.vbat_valid) snprintf(vbat, sizeof(vbat), "VBAT %.1fВ", c.vbat_v);
  if (st.snap.temp_ok) {
    snprintf(lines[1], sizeof(lines[1]), "%s плата %.0f°", vbat, st.snap.board_c);
  } else {
    snprintf(lines[1], sizeof(lines[1]), "%s плата --", vbat);
  }
  motor_line(c.m[0], 1, lines[2], sizeof(lines[2]));
  motor_line(c.m[1], 2, lines[3], sizeof(lines[3]));
  net::oled_line(lines[4], sizeof(lines[4]));

  d.oled.clearBuffer();
  d.oled.setFont(u8g2_font_6x12_t_cyrillic);
  for (uint8_t i = 0; i < 5; i++) d.oled.drawUTF8(0, 11 + 13 * i, lines[i]);
  d.oled.sendBuffer();
}

void sensor_task(void*) {
  static Devices d;
  static State st;
  Wire.begin(pins::kI2cSda, pins::kI2cScl, cfg::kI2cHz);
  init_devices(d, st);
  step_temperature(d, st, millis());
  st.snap.temp_ok = st.ds_converting;  // датчик ответил на запуск преобразования
  SensorSnapshot before;
  report(st, before);
  before = st.snap;
  before.valid = true;

  TickType_t wake = xTaskGetTickCount();
  for (;;) {
    const uint32_t now = millis();
    if (shared::take_i2c_scan_request()) i2c_scan(d);
    read_currents(d, st);
    step_temperature(d, st, now);
    if (now - st.last_retry_ms >= kRetryMs) {
      st.last_retry_ms = now;
      init_devices(d, st);
      report(st, before);
      before = st.snap;
      before.valid = true;
    }
    if (now - st.last_oled_ms >= kOledPeriodMs) {
      st.last_oled_ms = now;
      draw_oled(d, st);
    }
    st.snap.valid = true;
    st.snap.t_ms = millis();
    shared::publish(st.snap);
    vTaskDelayUntil(&wake, pdMS_TO_TICKS(kPeriodMs));
  }
}

}  // namespace

void sensor_start() {
  xTaskCreatePinnedToCore(sensor_task, "sensors", 6144, nullptr, 2, nullptr, 0);
}
