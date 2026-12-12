#pragma once

// Строка телеметрии CSV: одна на такт вывода для обоих моторов.
// Строки телеметрии начинаются с цифры, сообщения консоли — с буквы.
// Неизвестные значения выводятся пустыми полями.

#include <stddef.h>
#include <stdint.h>

namespace console {

extern const char kTelemetryHeader[];

struct MotorSample {
  char mode = 'O';  // O, L, H, M, V
  float ref_deg = 0.0f;
  float pos_deg = 0.0f;
  float vel_dps = 0.0f;
  float torque_nm = 0.0f;
  int16_t temp_c = 0;
  uint8_t err = 0;
  bool has_fb = false;
  float current_a = 0.0f;
  bool current_valid = false;
};

struct Sample {
  uint32_t t_ms = 0;
  char state = 'N';  // N норма, W предупреждение, F авария
  float vbat_v = 0.0f;
  bool vbat_valid = false;
  float board_c = 0.0f;
  bool board_valid = false;
  MotorSample m[2];
};

// Возвращает длину строки без завершающего нуля.
size_t format_telemetry(const Sample& s, char* buf, size_t n);

}  // namespace console
