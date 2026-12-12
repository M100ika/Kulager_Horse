#include "board_io.h"

#include <OneWire.h>

#include "sensor_math.h"

namespace board {

bool i2c_present(TwoWire& wire, uint8_t addr) {
  wire.beginTransmission(addr);
  return wire.endTransmission() == 0;
}

bool Tca9548a::select(uint8_t channel) {
  if (channel > 7) return false;
  wire_.beginTransmission(addr_);
  wire_.write(static_cast<uint8_t>(1u << channel));
  return wire_.endTransmission() == 0;
}

bool Tca9548a::deselect() {
  wire_.beginTransmission(addr_);
  wire_.write(static_cast<uint8_t>(0));
  return wire_.endTransmission() == 0;
}

namespace {
constexpr uint8_t kRegConfig = 0x00;
constexpr uint8_t kRegShunt = 0x01;
constexpr uint8_t kRegBus = 0x02;
constexpr uint8_t kRegManufacturer = 0xFE;
constexpr uint16_t kTexasInstruments = 0x5449;
// Биты 14..12 = 100 (по умолчанию), AVG = 001 (4), VBUSCT = VSHCT = 100
// (1,1 мс), MODE = 111 (непрерывно шунт и шина).
constexpr uint16_t kConfig = 0x4000 | (1u << 9) | (4u << 6) | (4u << 3) | 7u;
}  // namespace

bool Ina226::write_reg(uint8_t reg, uint16_t value) {
  wire_.beginTransmission(addr_);
  wire_.write(reg);
  wire_.write(static_cast<uint8_t>(value >> 8));
  wire_.write(static_cast<uint8_t>(value & 0xFF));
  return wire_.endTransmission() == 0;
}

bool Ina226::read_reg(uint8_t reg, uint16_t& value) {
  wire_.beginTransmission(addr_);
  wire_.write(reg);
  if (wire_.endTransmission(false) != 0) return false;
  if (wire_.requestFrom(addr_, static_cast<uint8_t>(2)) != 2) return false;
  const uint8_t hi = wire_.read();
  const uint8_t lo = wire_.read();
  value = static_cast<uint16_t>((hi << 8) | lo);
  return true;
}

bool Ina226::begin() {
  uint16_t id = 0;
  if (!read_reg(kRegManufacturer, id) || id != kTexasInstruments) return false;
  return write_reg(kRegConfig, kConfig);
}

bool Ina226::read(int16_t& shunt_raw, uint16_t& bus_raw) {
  uint16_t shunt = 0;
  if (!read_reg(kRegShunt, shunt) || !read_reg(kRegBus, bus_raw)) return false;
  shunt_raw = static_cast<int16_t>(shunt);
  return true;
}

namespace {
constexpr uint8_t kSkipRom = 0xCC;
constexpr uint8_t kConvertT = 0x44;
constexpr uint8_t kReadScratchpad = 0xBE;
}  // namespace

Ds18b20::Ds18b20(uint8_t pin) : wire_(new OneWire(pin)) {}

bool Ds18b20::present() { return wire_->reset() == 1; }

bool Ds18b20::start_conversion() {
  if (wire_->reset() != 1) return false;
  wire_->write(kSkipRom);
  wire_->write(kConvertT);
  return true;
}

bool Ds18b20::read(float& celsius) {
  if (wire_->reset() != 1) return false;
  wire_->write(kSkipRom);
  wire_->write(kReadScratchpad);
  uint8_t data[9];
  uint8_t any = 0;
  for (uint8_t& b : data) {
    b = wire_->read();
    any |= b;
  }
  if (any == 0) return false;  // у нулей CRC тоже ноль
  if (sensors::dallas_crc8(data, 8) != data[8]) return false;
  const int16_t raw = static_cast<int16_t>((data[1] << 8) | data[0]);
  const float c = sensors::ds18b20_celsius(raw);
  if (!sensors::ds18b20_plausible(c)) return false;
  celsius = c;
  return true;
}

}  // namespace board
