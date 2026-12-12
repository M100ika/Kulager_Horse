#include "output.h"

#include <freertos/ringbuf.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

namespace out {

namespace {

constexpr size_t kRingBytes = 16 * 1024;
constexpr size_t kLineMax = 400;  // кириллица в UTF-8 — 2 байта на букву
constexpr size_t kLogCap = 48;
constexpr size_t kLogLine = 320;

// Длина не больше max, без разрыва многобайтного символа UTF-8.
size_t utf8_cut(const char* s, size_t len, size_t max) {
  if (len <= max) return len;
  size_t n = max;
  while (n > 0 && (static_cast<unsigned char>(s[n]) & 0xC0) == 0x80) n--;
  return n;
}

struct SinkState {
  RingbufHandle_t ring = nullptr;
  volatile bool enabled = false;
  volatile uint32_t dropped = 0;
};

SinkState g_sinks[2];

struct LogEntry {
  uint32_t seq;
  char text[kLogLine];
};

portMUX_TYPE g_log_mux = portMUX_INITIALIZER_UNLOCKED;
LogEntry g_log[kLogCap];
uint32_t g_log_seq = 0;

SinkState& sink(Sink s) { return g_sinks[static_cast<uint8_t>(s)]; }

void push(SinkState& s, const char* text, size_t len) {
  if (s.ring == nullptr || !s.enabled) return;
  if (xRingbufferSend(s.ring, text, len, 0) != pdTRUE) s.dropped++;
}

void log_add(const char* text, size_t len) {
  len = utf8_cut(text, len, kLogLine - 1);
  portENTER_CRITICAL(&g_log_mux);
  g_log_seq++;
  LogEntry& e = g_log[g_log_seq % kLogCap];
  e.seq = g_log_seq;
  memcpy(e.text, text, len);
  e.text[len] = '\0';
  portEXIT_CRITICAL(&g_log_mux);
}

}  // namespace

void init() {
  for (SinkState& s : g_sinks) {
    s.ring = xRingbufferCreate(kRingBytes, RINGBUF_TYPE_NOSPLIT);
  }
  sink(Sink::kUsb).enabled = true;
}

void line(const char* text, Kind kind) {
  size_t len = strlen(text);
  if (len == 0) return;
  len = utf8_cut(text, len, kLineMax);
  push(sink(Sink::kUsb), text, len);
  push(sink(Sink::kTcp), text, len);
  if (kind == Kind::kMessage) log_add(text, len);
}

void linef(const char* fmt, ...) {
  char buf[kLineMax + 1];
  va_list ap;
  va_start(ap, fmt);
  const int w = vsnprintf(buf, sizeof(buf), fmt, ap);
  va_end(ap);
  if (w >= static_cast<int>(sizeof(buf))) {  // обрезано: не оставить полсимвола
    buf[utf8_cut(buf, sizeof(buf), sizeof(buf) - 2)] = '\0';
  }
  line(buf, Kind::kMessage);
}

void set_enabled(Sink s, bool on) {
  SinkState& st = sink(s);
  st.enabled = on;
  if (!on && st.ring != nullptr) {  // старые строки новому клиенту не нужны
    size_t size;
    void* item;
    while ((item = xRingbufferReceive(st.ring, &size, 0)) != nullptr) {
      vRingbufferReturnItem(st.ring, item);
    }
  }
}

size_t drain(Sink s, Print& to) {
  SinkState& st = sink(s);
  if (st.ring == nullptr) return 0;
  size_t lines = 0;
  size_t size;
  void* item;
  while (lines < 64 && (item = xRingbufferReceive(st.ring, &size, 0)) != nullptr) {
    to.write(static_cast<const uint8_t*>(item), size);
    to.write(reinterpret_cast<const uint8_t*>("\r\n"), 2);
    vRingbufferReturnItem(st.ring, item);
    lines++;
  }
  return lines;
}

uint32_t dropped(Sink s) { return sink(s).dropped; }

uint32_t log_seq() {
  portENTER_CRITICAL(&g_log_mux);
  const uint32_t seq = g_log_seq;
  portEXIT_CRITICAL(&g_log_mux);
  return seq;
}

size_t json_escape(const char* in, char* buf, size_t n) {
  size_t len = 0;
  for (const char* c = in; *c && len + 7 < n; c++) {
    const unsigned char ch = static_cast<unsigned char>(*c);
    if (ch == '"' || ch == '\\') {
      buf[len++] = '\\';
      buf[len++] = static_cast<char>(ch);
    } else if (ch < 0x20) {
      len += snprintf(buf + len, n - len, "\\u%04x", ch);
    } else {
      buf[len++] = static_cast<char>(ch);
    }
  }
  if (n) buf[len < n ? len : n - 1] = '\0';
  return len;
}

size_t log_json(uint32_t after, char* buf, size_t n) {
  size_t len = snprintf(buf, n, "[");
  const uint32_t last = log_seq();
  uint32_t first = last >= kLogCap ? last - kLogCap + 1 : 1;
  if (after + 1 > first) first = after + 1;
  bool comma = false;
  for (uint32_t seq = first; seq <= last && len + 16 < n; seq++) {
    char text[kLogLine];
    portENTER_CRITICAL(&g_log_mux);
    const LogEntry& e = g_log[seq % kLogCap];
    const bool same = e.seq == seq;
    if (same) memcpy(text, e.text, kLogLine);
    portEXIT_CRITICAL(&g_log_mux);
    if (!same) continue;
    char esc[kLogLine * 2];
    json_escape(text, esc, sizeof(esc));
    const int w = snprintf(buf + len, n - len, "%s{\"n\":%lu,\"t\":\"%s\"}",
                           comma ? "," : "", static_cast<unsigned long>(seq), esc);
    if (w < 0 || len + w + 2 >= n) break;
    len += w;
    comma = true;
  }
  len += snprintf(buf + len, n - len, "]");
  return len;
}

}  // namespace out
