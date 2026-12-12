#include "motor_link.h"

#include <string.h>

namespace motorlink {

MotorLink::MotorLink(can::Bus& bus, uint8_t motor_id)
    : bus_(bus), id_(motor_id) {}

bool MotorLink::send_raw(const uint8_t data[ak80::kFrameLen],
                         uint32_t now_us) {
  if (open_) close();
  can::Frame frame;
  frame.id = id_;
  frame.len = ak80::kFrameLen;
  memcpy(frame.data, data, ak80::kFrameLen);

  open_ = true;
  got_reply_ = false;
  sent_at_us_ = now_us;
  stats_.sent++;
  waiting_ = bus_.send(frame);
  if (!waiting_) stats_.send_failures++;
  return waiting_;
}

bool MotorLink::send_command(const ak80::Command& cmd, uint32_t now_us) {
  uint8_t data[ak80::kFrameLen];
  ak80::pack_command(cmd, data);
  return send_raw(data, now_us);
}

bool MotorLink::send_enter(uint32_t now_us) {
  uint8_t data[ak80::kFrameLen];
  ak80::make_enter_motor_mode(data);
  return send_raw(data, now_us);
}

bool MotorLink::send_exit(uint32_t now_us) {
  uint8_t data[ak80::kFrameLen];
  ak80::make_exit_motor_mode(data);
  return send_raw(data, now_us);
}

bool MotorLink::send_zero(uint32_t now_us) {
  uint8_t data[ak80::kFrameLen];
  ak80::make_set_zero(data);
  return send_raw(data, now_us);
}

bool MotorLink::accept(const can::Frame& frame, uint32_t now_us) {
  if (frame.extended || frame.rtr) return false;
  ak80::Feedback reply;
  if (!ak80::unpack_reply(frame.data, frame.len, reply)) return false;
  if (reply.motor_id != id_) return false;

  if (!waiting_) {
    stats_.late++;
    return true;
  }
  const uint32_t rtt = now_us - sent_at_us_;
  waiting_ = false;
  got_reply_ = true;
  stats_.replies++;
  stats_.rtt_sum_us += rtt;
  if (rtt > stats_.rtt_max_us) stats_.rtt_max_us = rtt;
  feedback_ = reply;
  has_feedback_ = true;
  return true;
}

bool MotorLink::close() {
  if (!open_) return got_reply_;
  open_ = false;
  waiting_ = false;
  fresh_ = got_reply_;
  if (got_reply_) {
    miss_streak_ = 0;
  } else {
    miss_streak_++;
    if (miss_streak_ > stats_.miss_streak_max) {
      stats_.miss_streak_max = miss_streak_;
    }
  }
  return got_reply_;
}

}  // namespace motorlink
