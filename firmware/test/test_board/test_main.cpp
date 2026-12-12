// Проверка периферии платы V1.0 без движения моторов:
//   pio test -e esp32 -v
// После теста в плате остаётся тестовая прошивка: прошить рабочую заново
// (pio run -e esp32 -t upload).

#include <Arduino.h>
#include <SPI.h>
#include <Wire.h>
#include <unity.h>

#include "board_io.h"
#include "board_pins.h"
#include "config.h"
#include "mcp2515_bus.h"
#include "sensor_math.h"

static Mcp2515Bus bus(pins::kCanCs, pins::kCanInt, cfg::kCanUseIntPin);

void setUp() {}
void tearDown() {}

static void test_mcp2515_answers_over_spi() {
  SPI.begin(pins::kCanSck, pins::kCanMiso, pins::kCanMosi, pins::kCanCs);
  TEST_ASSERT_TRUE_MESSAGE(bus.begin(SPI, cfg::kSpiHz, cfg::kMcpCrystalMhz),
                           "MCP2515 не отвечает: 5 В модуля, U7, CS GPIO5");
  const Mcp2515Bus::Errors e = bus.errors();
  char msg[64];
  snprintf(msg, sizeof(msg), "TEC=%u REC=%u EFLG=0x%02X", e.tec, e.rec, e.eflg);
  TEST_MESSAGE(msg);
}

static void test_i2c_mux_present() {
  board::Tca9548a mux(Wire, cfg::kMuxAddr);
  TEST_ASSERT_TRUE_MESSAGE(mux.present(), "TCA9548A 0x70 не отвечает: подтяжки SDA/SCL");
}

static void check_ina(uint8_t i) {
  board::Tca9548a mux(Wire, cfg::kMuxAddr);
  board::Ina226 ina(Wire, cfg::kInaAddr);
  TEST_ASSERT_TRUE(mux.select(cfg::kInaMuxChannel[i]));
  TEST_ASSERT_TRUE_MESSAGE(ina.begin(), "INA226 не отвечает на своём канале");
  delay(20);
  int16_t shunt = 0;
  uint16_t busv = 0;
  TEST_ASSERT_TRUE(ina.read(shunt, busv));
  char msg[96];
  snprintf(msg, sizeof(msg), "шунт %d (%.3f А при %.3f Ом), шина %.2f В", shunt,
           sensors::ina_current(shunt, cfg::kShuntOhm[i]), cfg::kShuntOhm[i],
           sensors::ina_bus_voltage(busv));
  TEST_MESSAGE(msg);
}

static void test_ina226_motor1() { check_ina(0); }
static void test_ina226_motor2() { check_ina(1); }

static void test_oled_present() {
  board::Tca9548a mux(Wire, cfg::kMuxAddr);
  TEST_ASSERT_TRUE(mux.select(cfg::kOledMuxChannel));
  TEST_ASSERT_TRUE_MESSAGE(board::i2c_present(Wire, cfg::kOledAddr),
                           "OLED 0x3C не отвечает на канале 2");
}

static void test_ds18b20_reads_temperature() {
  board::Ds18b20 ds(pins::kOneWire);
  TEST_ASSERT_TRUE_MESSAGE(ds.start_conversion(), "DS18B20 не отвечает на GPIO13");
  delay(800);
  float c = 0.0f;
  TEST_ASSERT_TRUE_MESSAGE(ds.read(c), "DS18B20: ошибка CRC или неправдоподобное значение");
  char msg[48];
  snprintf(msg, sizeof(msg), "плата %.2f °C", c);
  TEST_MESSAGE(msg);
}

static void test_vbat_in_range() {
  analogSetPinAttenuation(pins::kVbatAdc, ADC_11db);
  const sensors::Divider d = {cfg::kVbatRTopOhm, cfg::kVbatRBottomOhm,
                              cfg::kVbatCalibration};
  uint32_t sum = 0;
  for (int i = 0; i < 16; i++) sum += analogReadMilliVolts(pins::kVbatAdc);
  const float v = sensors::vbat_from_adc_mv(sum / 16, d);
  char msg[96];
  snprintf(msg, sizeof(msg), "VBAT %.2f В (только USB — около 0)", v);
  TEST_MESSAGE(msg);
  TEST_ASSERT_TRUE(v >= 0.0f && v < 50.0f);
}

static void test_leds_and_buzzer() {
  for (uint8_t pin : {pins::kLedWifi, pins::kLedEspNow, pins::kLedError, pins::kBuzzer}) {
    pinMode(pin, OUTPUT);
    digitalWrite(pin, HIGH);
    delay(pin == pins::kBuzzer ? 100 : 300);
    digitalWrite(pin, LOW);
  }
  TEST_MESSAGE("Светодиоды WIFI, ESPNOW, ERROR загорались по очереди, затем сигнал");
}

void setup() {
  delay(2000);
  Wire.begin(pins::kI2cSda, pins::kI2cScl, cfg::kI2cHz);
  UNITY_BEGIN();
  RUN_TEST(test_mcp2515_answers_over_spi);
  RUN_TEST(test_i2c_mux_present);
  RUN_TEST(test_ina226_motor1);
  RUN_TEST(test_ina226_motor2);
  RUN_TEST(test_oled_present);
  RUN_TEST(test_ds18b20_reads_temperature);
  RUN_TEST(test_vbat_in_range);
  RUN_TEST(test_leds_and_buzzer);
  UNITY_END();
}

void loop() {}
