// Пересчёт показаний датчиков платы: INA226, делитель VBAT, фильтр.
// pio test -e native.

#include <unity.h>

#include "sensor_math.h"

void setUp() {}
void tearDown() {}

static void test_ina_shunt_voltage_lsb() {
  TEST_ASSERT_FLOAT_WITHIN(1e-9f, 2.5e-6f, sensors::ina_shunt_voltage(1));
  TEST_ASSERT_FLOAT_WITHIN(1e-6f, 0.0819175f, sensors::ina_shunt_voltage(32767));
  TEST_ASSERT_FLOAT_WITHIN(1e-6f, -0.08192f, sensors::ina_shunt_voltage(-32768));
}

static void test_ina_current_from_shunt() {
  // 0,1 Ом, 4000 × 2,5 мкВ = 10 мВ → 0,1 А
  TEST_ASSERT_FLOAT_WITHIN(1e-5f, 0.1f, sensors::ina_current(4000, 0.1f));
  TEST_ASSERT_FLOAT_WITHIN(1e-4f, -2.0f, sensors::ina_current(-8000, 0.01f));
  TEST_ASSERT_EQUAL_FLOAT(0.0f, sensors::ina_current(4000, 0.0f));
}

static void test_ina_limits() {
  TEST_ASSERT_FLOAT_WITHIN(1e-3f, 0.8192f, sensors::ina_max_current(0.1f));
  TEST_ASSERT_FLOAT_WITHIN(1e-3f, 40.0f, sensors::ina_bus_voltage(32000));
  TEST_ASSERT_TRUE(sensors::ina_saturated(32767));
  TEST_ASSERT_TRUE(sensors::ina_saturated(-32768));
  TEST_ASSERT_FALSE(sensors::ina_saturated(1000));
}

static void test_vbat_divider() {
  const sensors::Divider d = {100000.0f, 7500.0f, 1.0f};
  // 36 В × 7,5 / 107,5 = 2,5116 В на ADC
  TEST_ASSERT_FLOAT_WITHIN(0.01f, 36.0f, sensors::vbat_from_adc_mv(2512, d));
  const sensors::Divider cal = {100000.0f, 7500.0f, 1.02f};
  TEST_ASSERT_FLOAT_WITHIN(0.02f, 36.72f, sensors::vbat_from_adc_mv(2512, cal));
}

static void test_low_pass() {
  sensors::LowPass f(0.5f);
  TEST_ASSERT_FALSE(f.valid());
  TEST_ASSERT_EQUAL_FLOAT(10.0f, f.update(10.0f));  // первое значение как есть
  TEST_ASSERT_TRUE(f.valid());
  TEST_ASSERT_EQUAL_FLOAT(15.0f, f.update(20.0f));
  f.reset();
  TEST_ASSERT_FALSE(f.valid());
}

static void test_ds18b20_raw() {
  TEST_ASSERT_EQUAL_FLOAT(25.0625f, sensors::ds18b20_celsius(0x0191));
  TEST_ASSERT_EQUAL_FLOAT(-10.125f, sensors::ds18b20_celsius(static_cast<int16_t>(0xFF5E)));
  TEST_ASSERT_TRUE(sensors::ds18b20_plausible(25.0f));
  TEST_ASSERT_FALSE(sensors::ds18b20_plausible(85.0f));  // значение после сброса
  TEST_ASSERT_FALSE(sensors::ds18b20_plausible(-127.0f));
}

static void test_dallas_crc() {
  // Пример из документации Maxim: ROM 0x02 1C B8 01 00 00 00, CRC 0xA2.
  const uint8_t rom[7] = {0x02, 0x1C, 0xB8, 0x01, 0x00, 0x00, 0x00};
  TEST_ASSERT_EQUAL_HEX8(0xA2, sensors::dallas_crc8(rom, 7));
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_ina_shunt_voltage_lsb);
  RUN_TEST(test_ina_current_from_shunt);
  RUN_TEST(test_ina_limits);
  RUN_TEST(test_vbat_divider);
  RUN_TEST(test_low_pass);
  RUN_TEST(test_ds18b20_raw);
  RUN_TEST(test_dallas_crc);
  return UNITY_END();
}
