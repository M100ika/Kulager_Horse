#pragma once

// Шина CAN на MCP2515 (библиотека autowp-mcp2515), 1 Мбит/с.
// Принятый кадр определяется по линии INT без обращения по SPI: SPI идёт
// через медленные преобразователи уровней, лишний опрос стоит времени.

#include <Arduino.h>
#include <SPI.h>

#include "can_bus.h"

class MCP2515;

class Mcp2515Bus : public can::Bus {
 public:
  struct Errors {
    uint8_t tec = 0;
    uint8_t rec = 0;
    uint8_t eflg = 0;
  };

  Mcp2515Bus(uint8_t cs_pin, uint8_t int_pin, bool use_int);

  // Сброс MCP2515, 1 Мбит/с, нормальный режим. SPI уже должен быть запущен.
  bool begin(SPIClass& spi, uint32_t spi_hz, uint8_t crystal_mhz);
  // Повторная настройка: заодно очищает зависшие в передаче кадры.
  bool restart();
  bool ok() const { return ok_; }
  // Новая частота SPI и повторная настройка.
  bool set_spi_hz(uint32_t hz);
  uint32_t spi_hz() const { return spi_hz_; }

  // Прямая проверка SPI без библиотеки: сброс, чтение CANSTAT и CANCTRL
  // (после сброса 0x80 и 0x87), запись CNF1 и чтение обратно.
  struct Probe {
    uint8_t canstat = 0;
    uint8_t canctrl = 0;
    uint8_t echo_55 = 0;  // записали 0x55 в CNF1, прочитали
    uint8_t echo_aa = 0;  // записали 0xAA
    // Чтение CANSTAT с пустым байтом 0xA5 вместо 0x00: если вернулось 0xA5,
    // MISO повторяет MOSI (замыкание SI–SO).
    uint8_t mirror = 0;
    bool ok() const {
      return (canstat & 0xE0) == 0x80 && canctrl == 0x87 && echo_55 == 0x55 &&
             echo_aa == 0xAA;
    }
  };
  Probe probe(uint32_t hz);
  // Кадр был в MCP2515, а линия INT осталась высокой: опрос перешёл на SPI.
  bool int_broken() const { return int_broken_; }

  bool send(const can::Frame& frame) override;
  bool receive(can::Frame& frame) override;
  Errors errors();

 private:
  uint8_t cs_pin_;
  uint8_t int_pin_;
  bool use_int_;
  uint8_t crystal_mhz_ = 8;
  SPIClass* spi_ = nullptr;
  uint32_t spi_hz_ = 0;
  MCP2515* mcp_ = nullptr;
  bool ok_ = false;
  bool int_broken_ = false;
  uint32_t last_spi_check_us_ = 0;
};
