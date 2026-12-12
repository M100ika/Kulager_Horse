#pragma once

// Пересчёт показаний датчиков платы без обращения к железу:
// INA226 (ток по напряжению шунта), делитель VBAT, фильтр, DS18B20.

#include <stddef.h>
#include <stdint.h>

namespace sensors {

// ---- INA226 ----
// Ток считается по регистру напряжения шунта (LSB 2,5 мкВ) и сопротивлению
// шунта из настроек, поэтому замена шунта меняет одно число в config.h.
constexpr float kInaShuntLsbV = 2.5e-6f;
constexpr float kInaBusLsbV = 1.25e-3f;
constexpr float kInaShuntFullScaleV = 0.08192f;

float ina_shunt_voltage(int16_t raw);
float ina_current(int16_t raw, float shunt_ohm);  // 0 при неверном шунте
float ina_bus_voltage(uint16_t raw);
float ina_max_current(float shunt_ohm);
bool ina_saturated(int16_t raw);  // напряжение шунта упёрлось в предел

// ---- VBAT ----
struct Divider {
  float r_top_ohm;
  float r_bottom_ohm;
  float calibration;  // поправка по мультиметру
};
float vbat_from_adc_mv(uint32_t adc_mv, const Divider& d);

// Фильтр первого порядка: y += alpha * (x - y). Первое значение берётся как есть.
class LowPass {
 public:
  explicit LowPass(float alpha) : alpha_(alpha) {}
  float update(float x);
  float value() const { return y_; }
  bool valid() const { return valid_; }
  void reset() { valid_ = false; }

 private:
  float alpha_;
  float y_ = 0.0f;
  bool valid_ = false;
};

// ---- DS18B20 ----
float ds18b20_celsius(int16_t raw);  // 12 бит, LSB 1/16 °C
bool ds18b20_plausible(float celsius);
uint8_t dallas_crc8(const uint8_t* data, size_t len);

}  // namespace sensors
