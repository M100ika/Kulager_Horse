#pragma once

// Обмен с одним мотором AK80-64. Кадр уходит сразу, ответ ищется среди
// принятых кадров по ID мотора в data[0]. Сам модуль не ждёт: окном ожидания
// управляет цикл управления, который за такт опрашивает оба мотора.
//
// Порядок такта: send_*() → accept() для каждого принятого кадра → close().

#include <stdint.h>

#include "ak80_mit.h"
#include "can_bus.h"

namespace motorlink {

struct Stats {
  uint32_t sent = 0;
  uint32_t replies = 0;
  uint32_t send_failures = 0;  // кадр не поставлен в очередь MCP2515
  uint32_t late = 0;           // ответ пришёл после закрытия обмена
  uint64_t rtt_sum_us = 0;
  uint32_t rtt_max_us = 0;
  uint16_t miss_streak_max = 0;

  uint32_t rtt_mean_us() const {
    return replies ? static_cast<uint32_t>(rtt_sum_us / replies) : 0;
  }
  float loss_percent() const {
    return sent ? 100.0f * static_cast<float>(sent - replies) / sent : 0.0f;
  }
};

class MotorLink {
 public:
  MotorLink(can::Bus& bus, uint8_t motor_id);

  uint8_t id() const { return id_; }
  void set_id(uint8_t id) { id_ = id; }

  bool send_command(const ak80::Command& cmd, uint32_t now_us);
  bool send_enter(uint32_t now_us);
  bool send_exit(uint32_t now_us);
  bool send_zero(uint32_t now_us);

  // true, если кадр — ответ этого мотора (в том числе опоздавший).
  bool accept(const can::Frame& frame, uint32_t now_us);
  // Кадр ушёл, ответа ещё нет.
  bool waiting() const { return waiting_; }
  // Закрывает обмен: без ответа засчитывается пропуск. true — ответ был.
  bool close();

  bool fresh() const { return fresh_; }
  bool has_feedback() const { return has_feedback_; }
  const ak80::Feedback& feedback() const { return feedback_; }
  uint16_t miss_streak() const { return miss_streak_; }
  const Stats& stats() const { return stats_; }
  void reset_stats() { stats_ = Stats(); }

 private:
  bool send_raw(const uint8_t data[ak80::kFrameLen], uint32_t now_us);

  can::Bus& bus_;
  uint8_t id_;
  bool open_ = false;
  bool waiting_ = false;
  bool got_reply_ = false;
  bool fresh_ = false;
  uint32_t sent_at_us_ = 0;
  bool has_feedback_ = false;
  ak80::Feedback feedback_ = {};
  uint16_t miss_streak_ = 0;
  Stats stats_;
};

}  // namespace motorlink
