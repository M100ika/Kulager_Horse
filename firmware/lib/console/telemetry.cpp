#include "telemetry.h"

#include <stdarg.h>
#include <stdio.h>

namespace console {

const char kTelemetryHeader[] =
    "t_ms,state,vbat_v,board_c,"
    "m1_mode,m1_ref_deg,m1_pos_deg,m1_vel_dps,m1_torque_nm,m1_temp_c,m1_err,m1_i_a,"
    "m2_mode,m2_ref_deg,m2_pos_deg,m2_vel_dps,m2_torque_nm,m2_temp_c,m2_err,m2_i_a";

namespace {

class Writer {
 public:
  Writer(char* buf, size_t n) : buf_(buf), n_(n) {
    if (n_) buf_[0] = '\0';
  }
  void put(const char* fmt, ...) __attribute__((format(printf, 2, 3))) {
    if (len_ >= n_) return;
    va_list ap;
    va_start(ap, fmt);
    const int w = vsnprintf(buf_ + len_, n_ - len_, fmt, ap);
    va_end(ap);
    if (w > 0) len_ += static_cast<size_t>(w);
    if (len_ >= n_) len_ = n_ - 1;
  }
  size_t len() const { return len_; }

 private:
  char* buf_;
  size_t n_;
  size_t len_ = 0;
};

void put_motor(Writer& w, const MotorSample& m) {
  w.put(",%c,%.2f", m.mode, m.ref_deg);
  if (m.has_fb) {
    w.put(",%.2f,%.1f,%.2f,%d,%u", m.pos_deg, m.vel_dps, m.torque_nm, m.temp_c,
          m.err);
  } else {
    w.put(",,,,,");
  }
  if (m.current_valid) {
    w.put(",%.2f", m.current_a);
  } else {
    w.put(",");
  }
}

}  // namespace

size_t format_telemetry(const Sample& s, char* buf, size_t n) {
  Writer w(buf, n);
  w.put("%lu,%c,", static_cast<unsigned long>(s.t_ms), s.state);
  if (s.vbat_valid) w.put("%.2f", s.vbat_v);
  w.put(",");
  if (s.board_valid) w.put("%.1f", s.board_c);
  put_motor(w, s.m[0]);
  put_motor(w, s.m[1]);
  return w.len();
}

}  // namespace console
