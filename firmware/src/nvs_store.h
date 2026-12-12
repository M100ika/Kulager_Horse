#pragma once

// Настройки, которые меняются с консоли и переживают перезагрузку:
// CAN ID моторов (0 — мотор не подключён). Хранятся в NVS платы.

#include <stdint.h>

namespace nvs_store {

void load_motor_ids(uint8_t ids[2]);  // по умолчанию из config.h
bool save_motor_id(uint8_t index, uint8_t id);

uint32_t load_spi_hz();  // по умолчанию cfg::kSpiHz
bool save_spi_hz(uint32_t hz);

}  // namespace nvs_store
