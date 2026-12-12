#pragma once

// Периферия платы V1.0 на I2C и OneWire: мультиплексор TCA9548A, INA226,
// DS18B20. Работает только из задачи датчиков: Wire и OneWire не
// защищены от одновременного доступа.

#include <Arduino.h>
#include <Wire.h>

class OneWire;

namespace board {

bool i2c_present(TwoWire& wire, uint8_t addr);

class Tca9548a {
 public:
  Tca9548a(TwoWire& wire, uint8_t addr) : wire_(wire), addr_(addr) {}
  bool present() { return i2c_present(wire_, addr_); }
  bool select(uint8_t channel);
  bool deselect();

 private:
  TwoWire& wire_;
  uint8_t addr_;
};

// INA226 в непрерывном режиме: среднее из 4, 1,1 мс на шунт и на шину.
class Ina226 {
 public:
  Ina226(TwoWire& wire, uint8_t addr) : wire_(wire), addr_(addr) {}
  bool begin();  // проверяет ID производителя и задаёт режим
  bool read(int16_t& shunt_raw, uint16_t& bus_raw);

 private:
  bool write_reg(uint8_t reg, uint16_t value);
  bool read_reg(uint8_t reg, uint16_t& value);

  TwoWire& wire_;
  uint8_t addr_;
};

// Один DS18B20 на линии, без поиска адреса. Преобразование 12 бит идёт
// до 750 мс, поэтому запуск и чтение разделены.
class Ds18b20 {
 public:
  explicit Ds18b20(uint8_t pin);
  bool present();
  bool start_conversion();
  bool read(float& celsius);  // false: нет датчика или ошибка CRC

 private:
  OneWire* wire_;
};

}  // namespace board
