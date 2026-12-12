#pragma once

// Канал одного мотора: режимы, траектории, ограничение момента, статистика.
// Перенос логики консоли стенда Mega (tools/ak80-mega-test/src/main.cpp)
// без CAN и без вывода: канал считает команду по последнему ответу мотора,
// а о завершённых ходах и срабатываниях сообщает событиями.
//
// Защита внутри канала:
// - уставка не отходит от вала настолько, чтобы момент при заклинивании
//   превысил maxt (kp * отставание + kd * скорость уставки <= maxt);
// - если ограничение работает stall_cycles тактов подряд, вал освобождается
//   и выдаётся событие kStall;
// - позиция в пределах ±soft_limit, вращение тормозит перед пределом.

#include <stdint.h>

#include "ak80_mit.h"

namespace mc {

constexpr float kPi = 3.14159265358979f;
constexpr float kDeg = kPi / 180.0f;  // радиан в градусе

enum class Mode : uint8_t { kOff, kLimp, kHold, kMove, kVel };
char mode_code(Mode m);         // O, L, H, M, V для телеметрии
const char* mode_name(Mode m);  // для людей

struct Settings {
  float speed = 90.0f * kDeg;   // наибольшая скорость ходов, рад/с
  float accel = 180.0f * kDeg;  // наибольшее ускорение, рад/с²
  float kp = 30.0f;             // Н·м/рад
  float kd = 1.0f;              // Н·м·с/рад
  float max_torque = 15.0f;     // Н·м
};

struct Limits {
  float soft_limit = 12.0f;  // рад, диапазон MIT ±12,5 рад
  float overrun = 0.3f;      // вал дальше soft_limit + overrun — авария
  uint16_t stall_cycles = 100;
  float min_move_s = 0.2f;
  uint32_t settle_ms = 500;  // дотягивание к цели после хода
};

struct MoveStats {
  uint16_t n = 0;
  float err_mean = 0.0f;  // ошибка в конце хода со знаком, рад
  float err_m2 = 0.0f;    // сумма квадратов отклонений (метод Уэлфорда)
  float err_abs_max = 0.0f;
  float lag_max = 0.0f;
  float torque_peak = 0.0f;
  float err_sd() const;
};

struct MoveResult {
  uint16_t leg = 0;   // номер хода в цикле, с 1
  uint16_t legs = 0;  // 0 — одиночный ход
  float from = 0.0f, to = 0.0f;
  float duration_s = 0.0f;
  float err = 0.0f;  // позиция вала минус цель после дотягивания
  float lag_max = 0.0f;
  float torque_peak = 0.0f;
};

struct Stats {
  float torque_abs_max = 0.0f;
  float speed_abs_max = 0.0f;
  int16_t temp_max = INT16_MIN;
  uint32_t clamps = 0;  // тактов с ограничением момента
  MoveStats moves;
};

enum class EventType : uint8_t {
  kMoveDone,
  kCycleDone,
  kLimitBrake,
  kStall,          // вал не догоняет уставку
  kPositionLimit,  // вал вышел за предел позиции при управлении
};

struct Event {
  EventType type = EventType::kMoveDone;
  MoveResult move;
  MoveStats cycle;
};

// kShaftOutOfRange: вал за пределом позиции (повернули рукой), позиция
// в ответе может быть неверной — управление по ней не начинается.
enum class Status : uint8_t { kOk, kNotEnabled, kOutOfRange, kShaftOutOfRange };

class Channel {
 public:
  Channel() = default;
  explicit Channel(const Limits& limits) : limits_(limits) {}

  // Мотор вошёл в режим управления или вышел из него.
  void enable();
  void disable();
  bool enabled() const { return mode_ != Mode::kOff; }
  // Нулевой момент, вал свободен. Отменяет ход и цикл.
  void release();

  // Команды движения. Мотор должен быть в режиме управления.
  Status hold();
  Status move_to(float target, uint32_t now_ms);
  Status move_by(float delta, uint32_t now_ms);
  Status velocity(float v);
  Status cycle(float delta, uint16_t n, uint32_t now_ms);
  // Уставка на текущую позицию вала (после задания нуля).
  void sync_reference() { p_ref_ = fb_.position; }

  // Свежий ответ мотора.
  void on_feedback(const ak80::Feedback& fb);
  // Команда на такт. Для свободного вала и выключенного мотора — нулевой момент.
  ak80::Command tick(uint32_t now_ms, float dt);
  bool pop_event(Event& e);

  Mode mode() const { return mode_; }
  float p_ref() const { return p_ref_; }
  bool has_feedback() const { return has_fb_; }
  const ak80::Feedback& feedback() const { return fb_; }
  uint32_t move_duration_ms() const { return move_.duration_ms; }
  float move_target() const { return move_.to; }
  float soft_limit() const { return limits_.soft_limit; }
  Settings& settings() { return settings_; }
  const Settings& settings() const { return settings_; }
  const Stats& stats() const { return stats_; }
  void reset_stats() { stats_ = Stats(); }

 private:
  struct Move {
    float from = 0.0f, to = 0.0f;
    uint32_t start_ms = 0;
    uint32_t duration_ms = 0;
    bool settling = false;
    uint32_t settle_ms = 0;
    float lag_max = 0.0f;
    float torque_peak = 0.0f;
  };
  struct Cycle {
    uint16_t legs = 0;  // 0 — цикла нет
    uint16_t leg = 0;
    float a = 0.0f, b = 0.0f;  // нечётные ходы идут в b, чётные в a
  };

  Status begin_position_control();
  bool in_range(float target) const;
  void start_move(float to, uint32_t now_ms);
  void finish_move(uint32_t now_ms);
  void update_move(uint32_t now_ms, ak80::Command& cmd);
  void update_velocity(float dt, ak80::Command& cmd);
  void limit_torque(ak80::Command& cmd);
  void push_event(const Event& e);

  Limits limits_;
  Settings settings_;
  Mode mode_ = Mode::kOff;
  ak80::Feedback fb_ = {};
  bool has_fb_ = false;
  float p_ref_ = 0.0f;
  float v_ref_ = 0.0f;
  float v_target_ = 0.0f;
  Move move_;
  Cycle cycle_;
  MoveStats cycle_stats_;
  Stats stats_;
  uint16_t stall_count_ = 0;

  static constexpr uint8_t kEventCap = 8;
  Event events_[kEventCap];
  uint8_t ev_head_ = 0;
  uint8_t ev_count_ = 0;
};

}  // namespace mc
