#pragma once

// GPIO платы управления Kulager V1.0
// (electrical/drawings/2026-11-29_SCH.pdf). Здесь номера GPIO, а не номера
// контактов колодки DevKit.

#include <stdint.h>

namespace pins {

// MCP2515 (модуль 5 В) через преобразователи уровней: U7 — SPI, U6 — INT.
constexpr uint8_t kCanSck = 18;
constexpr uint8_t kCanMiso = 19;
constexpr uint8_t kCanMosi = 23;
constexpr uint8_t kCanCs = 5;
constexpr uint8_t kCanInt = 4;  // низкий уровень: в MCP2515 есть принятый кадр

// I2C → TCA9548A → INA226 ×2, OLED, резервные разъёмы.
constexpr uint8_t kI2cSda = 21;
constexpr uint8_t kI2cScl = 22;

constexpr uint8_t kOneWire = 13;  // DS18B20, подтяжка 4,7 кОм к 3,3 В
constexpr uint8_t kVbatAdc = 32;  // делитель 100 кОм / 7,5 кОм, ADC1

// Высокий уровень включает.
constexpr uint8_t kLedWifi = 25;
constexpr uint8_t kLedEspNow = 26;
constexpr uint8_t kLedError = 33;
constexpr uint8_t kBuzzer = 27;  // активный зуммер 5 В через 2N2222

}  // namespace pins
