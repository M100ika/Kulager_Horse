#include "web_server.h"

#include <Arduino.h>

#if __has_include("wifi_secrets.h")

#include <WebServer.h>
#include <stdio.h>

#include "command_exec.h"
#include "config.h"
#include "net_task.h"
#include "output.h"
#include "shared.h"
#include "web_page.h"
#include "wifi_secrets.h"

namespace web {

namespace {

WebServer* g_http = nullptr;
// Свой заголовок в POST: браузер не даст чужому сайту отправить его
// без разрешения CORS, даже если пароль страницы сохранён.
const char* const kGuardHeader = "X-Kulager";

bool authorized() {
  if (g_http->authenticate(secrets::kWebUser, secrets::kWebPassword)) return true;
  g_http->requestAuthentication(BASIC_AUTH, "Kulager");
  return false;
}

const char* json_bool(bool b) { return b ? "true" : "false"; }

char level_code(safety::Level l) {
  switch (l) {
    case safety::Level::kNormal: return 'N';
    case safety::Level::kWarning: return 'W';
    case safety::Level::kFault: return 'F';
  }
  return 'N';
}

size_t motor_json(const MotorView& m, const SensorSnapshot& s, uint8_t i, char* buf,
                  size_t n) {
  char current[16] = "null";
  if (s.valid && s.ina_ok[i]) snprintf(current, sizeof(current), "%.3f", s.current_a[i]);
  return snprintf(buf, n,
                  "{\"id\":%u,\"mode\":\"%c\",\"on\":%s,\"fb\":%s,\"ref\":%.2f,"
                  "\"pos\":%.2f,\"vel\":%.1f,\"torque\":%.2f,\"temp\":%d,\"err\":%u,"
                  "\"loss\":%.2f,\"i\":%s}",
                  m.id, m.mode, json_bool(m.polled), json_bool(m.has_fb),
                  m.p_ref * 57.29578f, m.pos * 57.29578f, m.vel * 57.29578f, m.torque,
                  m.temp_c, m.err, m.loss_percent, current);
}

void handle_state() {
  if (!authorized()) return;
  shared::web_polled();
  const ControlSnapshot c = shared::control();
  const SensorSnapshot s = shared::sensors();
  char issue[320];
  out::json_escape(c.issue_text, issue, sizeof(issue));
  char vbat[12] = "null";
  if (c.vbat_valid) snprintf(vbat, sizeof(vbat), "%.2f", c.vbat_v);
  char board[12] = "null";
  if (s.valid && s.temp_ok) snprintf(board, sizeof(board), "%.1f", s.board_c);
  char ip[24];
  net::oled_line(ip, sizeof(ip));

  char buf[1400];
  size_t len = snprintf(buf, sizeof(buf),
                        "{\"t\":%lu,\"level\":\"%c\",\"issue\":\"%s\",\"vbat\":%s,"
                        "\"board\":%s,\"can\":%s,\"scan\":%s,\"log\":%lu,"
                        "\"net\":\"%s\",\"cur_cal\":%s,\"m\":[",
                        static_cast<unsigned long>(c.t_ms), level_code(c.level), issue,
                        vbat, board, json_bool(c.can_ok), json_bool(c.scanning),
                        static_cast<unsigned long>(out::log_seq()), ip,
                        json_bool(cfg::kShuntCalibrated));
  for (uint8_t i = 0; i < 2 && len < sizeof(buf); i++) {
    if (i) buf[len++] = ',';
    len += motor_json(c.m[i], s, i, buf + len, sizeof(buf) - len);
  }
  if (len + 3 < sizeof(buf)) {
    buf[len++] = ']';
    buf[len++] = '}';
    buf[len] = '\0';
  }
  g_http->send(200, "application/json", buf);
}

void handle_log() {
  if (!authorized()) return;
  const uint32_t after = static_cast<uint32_t>(g_http->arg("after").toInt());
  static char buf[16 * 1024];
  out::log_json(after, buf, sizeof(buf));
  g_http->send(200, "application/json", buf);
}

void handle_cmd() {
  if (!authorized()) return;
  if (g_http->header(kGuardHeader) != "1") {
    g_http->send(403, "application/json", "{\"ok\":false,\"error\":\"нет заголовка X-Kulager\"}");
    return;
  }
  shared::web_polled();
  String line = g_http->arg("plain");
  line.trim();
  if (line.length() >= console::kMaxLine) {
    g_http->send(400, "application/json", "{\"ok\":false,\"error\":\"длинная строка\"}");
    return;
  }
  const console::Result r = execute_line(line.c_str(), Source::kWeb);
  if (r.error == console::Error::kNone) {
    if (console::is_motion(r.cmd.verb)) shared::web_set_armed(true);
    if (r.cmd.verb == console::Verb::kStop && r.cmd.target == console::Target::kBoth) {
      shared::web_set_armed(false);
    }
  }
  char msg[128] = "";
  console::describe_error(r, msg, sizeof(msg));
  char esc[256];
  out::json_escape(msg, esc, sizeof(esc));
  char buf[320];
  snprintf(buf, sizeof(buf), "{\"ok\":%s,\"error\":\"%s\"}",
           json_bool(r.error == console::Error::kNone), esc);
  g_http->send(200, "application/json", buf);
}

void handle_page() {
  if (!authorized()) return;
  g_http->send_P(200, "text/html; charset=utf-8", kWebPage);
}

}  // namespace

void begin() {
  g_http = new WebServer(cfg::kHttpPort);
  g_http->on("/", HTTP_GET, handle_page);
  g_http->on("/api/state", HTTP_GET, handle_state);
  g_http->on("/api/log", HTTP_GET, handle_log);
  g_http->on("/api/cmd", HTTP_POST, handle_cmd);
  g_http->onNotFound([] { g_http->send(404, "text/plain", "not found"); });
  const char* headers[] = {kGuardHeader};
  g_http->collectHeaders(headers, 1);
  g_http->begin();
}

void poll() {
  if (g_http) g_http->handleClient();
}

}  // namespace web

#else  // без wifi_secrets.h веб-страница не собирается

namespace web {
void begin() {}
void poll() {}
}  // namespace web

#endif
