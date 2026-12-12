#include "sensor_math.h"

namespace sensors {

float ina_shunt_voltage(int16_t raw) { return raw * kInaShuntLsbV; }

float ina_current(int16_t raw, float shunt_ohm) {
  if (!(shunt_ohm > 0.0f)) return 0.0f;
  return ina_shunt_voltage(raw) / shunt_ohm;
}

float ina_bus_voltage(uint16_t raw) { return raw * kInaBusLsbV; }

float ina_max_current(float shunt_ohm) {
  return shunt_ohm > 0.0f ? kInaShuntFullScaleV / shunt_ohm : 0.0f;
}

bool ina_saturated(int16_t raw) { return raw >= 32760 || raw <= -32760; }

float vbat_from_adc_mv(uint32_t adc_mv, const Divider& d) {
  const float ratio = (d.r_top_ohm + d.r_bottom_ohm) / d.r_bottom_ohm;
  return adc_mv / 1000.0f * ratio * d.calibration;
}

float LowPass::update(float x) {
  if (!valid_) {
    y_ = x;
    valid_ = true;
  } else {
    y_ += alpha_ * (x - y_);
  }
  return y_;
}

float ds18b20_celsius(int16_t raw) { return raw / 16.0f; }

// 85 °C датчик выдаёт после включения, если преобразование не прошло.
bool ds18b20_plausible(float celsius) {
  return celsius > -55.5f && celsius < 125.5f && celsius != 85.0f;
}

uint8_t dallas_crc8(const uint8_t* data, size_t len) {
  uint8_t crc = 0;
  for (size_t i = 0; i < len; i++) {
    uint8_t byte = data[i];
    for (uint8_t b = 0; b < 8; b++) {
      const uint8_t mix = (crc ^ byte) & 0x01;
      crc >>= 1;
      if (mix) crc ^= 0x8C;
      byte >>= 1;
    }
  }
  return crc;
}

}  // namespace sensors
