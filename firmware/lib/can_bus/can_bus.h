#pragma once

// Шина CAN без привязки к контроллеру. Реализация для MCP2515 —
// lib/mcp2515_bus, в тестах на ПК — поддельная шина.

#include <stdint.h>

namespace can {

struct Frame {
  uint32_t id = 0;
  bool extended = false;
  bool rtr = false;
  uint8_t len = 0;
  uint8_t data[8] = {};
};

class Bus {
 public:
  virtual ~Bus() = default;
  // false: кадр не поставлен в очередь передачи.
  virtual bool send(const Frame& frame) = 0;
  // false: принятых кадров нет.
  virtual bool receive(Frame& frame) = 0;
};

}  // namespace can
