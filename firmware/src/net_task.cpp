#include "net_task.h"

#include <Arduino.h>
#include <ESPmDNS.h>
#include <WiFi.h>
#include <lwip/sockets.h>
#include <stdio.h>
#include <string.h>

#include "board_pins.h"
#include "command_exec.h"
#include "config.h"
#include "output.h"
#include "shared.h"
#include "web_server.h"

#if __has_include("wifi_secrets.h")
#include "wifi_secrets.h"
#define KULAGER_HAVE_SECRETS 1
#else
#define KULAGER_HAVE_SECRETS 0
#endif

namespace net {

namespace {

constexpr uint32_t kStaGiveUpMs = 20000;
constexpr uint8_t kMaxPasswordTries = 3;
constexpr uint32_t kLoginTimeoutMs = 30000;
constexpr uint32_t kStalledClientMs = 1000;

struct Status {
  bool enabled = false;
  bool sta_connected = false;
  bool sta_gave_up = false;
  bool tcp_client = false;
  char sta_ip[16] = "";
  char ap_ip[16] = "";
  char ap_ssid[24] = "";
};

portMUX_TYPE g_mux = portMUX_INITIALIZER_UNLOCKED;
Status g_status;

Status status_copy() {
  portENTER_CRITICAL(&g_mux);
  const Status s = g_status;
  portEXIT_CRITICAL(&g_mux);
  return s;
}

void status_update(const Status& s) {
  portENTER_CRITICAL(&g_mux);
  g_status = s;
  portEXIT_CRITICAL(&g_mux);
}

#if KULAGER_HAVE_SECRETS

// Запись в сокет без ожидания: если буфер TCP полон, остаток строки
// пропускается. WiFiClient::write ждал бы до 10 с.
class NonBlockingPrint : public Print {
 public:
  explicit NonBlockingPrint(int fd) : fd_(fd) {}
  using Print::write;
  size_t write(uint8_t c) override { return write(&c, 1); }
  size_t write(const uint8_t* buf, size_t n) override {
    if (fd_ < 0 || blocked_) {
      blocked_ = true;
      return 0;
    }
    const int sent = send(fd_, buf, n, MSG_DONTWAIT);
    if (sent < static_cast<int>(n)) blocked_ = true;
    return sent > 0 ? static_cast<size_t>(sent) : 0;
  }
  bool blocked() const { return blocked_; }

 private:
  int fd_;
  bool blocked_ = false;
};

// ---- TCP-консоль ----

class TcpConsole {
 public:
  void begin() {
    server_.begin();
    server_.setNoDelay(true);
  }

  bool connected() const { return active_; }

  void poll(uint32_t now_ms) {
    // operator bool у WiFiClient — это connected(), поэтому живой клиент
    // отмечается своим флагом: иначе обрыв не был бы замечен.
    if (active_ && !client_.connected()) drop();
    accept_new(now_ms);
    if (!active_) return;
    if (!authed_ && now_ms - login_started_ms_ > kLoginTimeoutMs) {
      client_.println("Время на ввод пароля вышло");
      drop();
      return;
    }
    read_input();
    if (active_ && authed_) write_output(now_ms);
  }

 private:
  void accept_new(uint32_t now_ms) {
    if (!server_.hasClient()) return;
    WiFiClient incoming = server_.available();
    if (active_) {
      incoming.println("Занято: подключён другой клиент");
      incoming.stop();
      return;
    }
    client_ = incoming;
    active_ = true;
    authed_ = false;
    tries_ = 0;
    len_ = 0;
    iac_skip_ = 0;
    stalled_ = false;
    login_started_ms_ = now_ms;
    enable_keepalive();
    client_.print("Kulager ESP32. Пароль: ");
  }

  // Обрыв Wi-Fi без закрытия соединения обнаруживается за ~5 с.
  void enable_keepalive() {
    const int fd = client_.fd();
    if (fd < 0) return;
    int on = 1, idle = 2, interval = 1, count = 3;
    setsockopt(fd, SOL_SOCKET, SO_KEEPALIVE, &on, sizeof(on));
    setsockopt(fd, IPPROTO_TCP, TCP_KEEPIDLE, &idle, sizeof(idle));
    setsockopt(fd, IPPROTO_TCP, TCP_KEEPINTVL, &interval, sizeof(interval));
    setsockopt(fd, IPPROTO_TCP, TCP_KEEPCNT, &count, sizeof(count));
  }

  void drop() {
    if (authed_) {
      out::set_enabled(out::Sink::kTcp, false);
      shared::signal_release(Note::kTcpClosed);
    }
    authed_ = false;
    active_ = false;
    client_.stop();
  }

  void write_output(uint32_t now_ms) {
    NonBlockingPrint print(client_.fd());
    out::drain(out::Sink::kTcp, print);
    if (!print.blocked()) {
      stalled_ = false;
      return;
    }
    if (!stalled_) {
      stalled_ = true;
      stalled_since_ms_ = now_ms;
    } else if (now_ms - stalled_since_ms_ > kStalledClientMs) {
      out::line("TCP-клиент не принимает данные дольше 1 с, отключаю");
      drop();
    }
  }

  void read_input() {
    while (active_ && client_.available()) {
      const int c = client_.read();
      if (c < 0) break;
      if (iac_skip_ > 0) {  // согласование telnet: IAC и два байта
        iac_skip_--;
        continue;
      }
      if (c == 0xFF) {
        iac_skip_ = 2;
        continue;
      }
      if (c == '\r' || c == '\n') {
        line_[len_] = '\0';
        if (len_ > 0) on_line();
        len_ = 0;
      } else if (c == '\t') {
        if (len_ < sizeof(line_) - 1) line_[len_++] = ' ';
      } else if (c >= 0x20 && c != 0x7F && len_ < sizeof(line_) - 1) {
        line_[len_++] = static_cast<char>(c);  // управляющие байты и NUL — мимо
      }
    }
  }

  void on_line() {
    if (authed_) {
      execute_line(line_, Source::kTcp);
      return;
    }
    if (strcmp(line_, secrets::kConsolePassword) == 0) {
      authed_ = true;
      out::set_enabled(out::Sink::kTcp, true);
      client_.println("Пароль принят. Список команд: help. Отключение освобождает оба вала.");
      out::linef("TCP-консоль: вошёл клиент %s", client_.remoteIP().toString().c_str());
      return;
    }
    if (++tries_ >= kMaxPasswordTries) {
      client_.println("Неверный пароль");
      drop();
      return;
    }
    client_.print("Неверный пароль. Пароль: ");
  }

  WiFiServer server_{cfg::kTcpPort};
  WiFiClient client_;
  bool active_ = false;
  bool authed_ = false;
  uint8_t tries_ = 0;
  uint32_t login_started_ms_ = 0;
  bool stalled_ = false;
  uint32_t stalled_since_ms_ = 0;
  char line_[console::kMaxLine];
  size_t len_ = 0;
  uint8_t iac_skip_ = 0;
};

// ---- Wi-Fi ----

void start_wifi(Status& st) {
  WiFi.persistent(false);
  WiFi.mode(WIFI_AP_STA);
  WiFi.setHostname(cfg::kHostname);
  uint8_t mac[6];
  WiFi.softAPmacAddress(mac);
  snprintf(st.ap_ssid, sizeof(st.ap_ssid), "Kulager-%02X%02X", mac[4], mac[5]);
  WiFi.softAP(st.ap_ssid, secrets::kApPassword);
  snprintf(st.ap_ip, sizeof(st.ap_ip), "%s", WiFi.softAPIP().toString().c_str());
  WiFi.setAutoReconnect(true);
  WiFi.begin(secrets::kStaSsid, secrets::kStaPassword);
  MDNS.begin(cfg::kHostname);
  MDNS.addService("http", "tcp", cfg::kHttpPort);
  MDNS.addService("telnet", "tcp", cfg::kTcpPort);
  st.enabled = true;
  out::linef("Wi-Fi: своя сеть %s, адрес %s; подключаюсь к %s", st.ap_ssid, st.ap_ip,
             secrets::kStaSsid);
}

void update_station(Status& st, uint32_t now_ms, uint32_t started_ms) {
  const bool connected = WiFi.status() == WL_CONNECTED;
  if (connected && !st.sta_connected) {
    snprintf(st.sta_ip, sizeof(st.sta_ip), "%s", WiFi.localIP().toString().c_str());
    out::linef("Wi-Fi: подключено к %s, адрес %s (%s.local)", secrets::kStaSsid,
               st.sta_ip, cfg::kHostname);
  } else if (!connected && st.sta_connected) {
    st.sta_ip[0] = '\0';
    out::linef("Wi-Fi: связь с %s потеряна, переподключаюсь", secrets::kStaSsid);
  }
  st.sta_connected = connected;

  // Попытки подключения мешают своей сети платы: если гостевая сеть не
  // пустила за 20 с, работает только своя сеть.
  if (!connected && !st.sta_gave_up && st.sta_ip[0] == '\0' &&
      now_ms - started_ms > kStaGiveUpMs) {
    st.sta_gave_up = true;
    WiFi.setAutoReconnect(false);
    WiFi.disconnect(false, false);
    out::linef("Wi-Fi: %s не подключилась за %lu с, работает только своя сеть %s "
               "(%s)", secrets::kStaSsid,
               static_cast<unsigned long>(kStaGiveUpMs / 1000), st.ap_ssid, st.ap_ip);
  }
}

void update_led(const Status& st, uint32_t now_ms) {
  // Горит — в гостевой сети, мигает — только своя сеть.
  const bool on = st.sta_connected || (now_ms / 500) % 2 == 0;
  digitalWrite(pins::kLedWifi, on ? HIGH : LOW);
}

void net_task(void*) {
  Status st;
  start_wifi(st);
  static TcpConsole tcp;
  tcp.begin();
  web::begin();
  status_update(st);
  const uint32_t started = millis();

  for (;;) {
    const uint32_t now = millis();
    update_station(st, now, started);
    tcp.poll(now);
    web::poll();
    st.tcp_client = tcp.connected();
    status_update(st);
    update_led(st, now);
    vTaskDelay(pdMS_TO_TICKS(2));
  }
}

#endif  // KULAGER_HAVE_SECRETS

}  // namespace

void start() {
#if KULAGER_HAVE_SECRETS
  xTaskCreatePinnedToCore(net_task, "net", 10240, nullptr, 3, nullptr, 0);
#else
  out::line("Wi-Fi выключен: нет include/wifi_secrets.h (образец wifi_secrets.example.h)");
#endif
}

void print_status() {
  const Status s = status_copy();
  if (!s.enabled) {
    out::line("Wi-Fi выключен: нет include/wifi_secrets.h");
    return;
  }
#if KULAGER_HAVE_SECRETS
  if (s.sta_connected) {
    out::linef("Wi-Fi: %s, адрес %s (%s.local)", secrets::kStaSsid, s.sta_ip,
               cfg::kHostname);
  } else {
    out::linef("Wi-Fi: %s %s", secrets::kStaSsid,
               s.sta_gave_up ? "не подключилась, попытки остановлены" : "подключаюсь");
  }
#endif
  out::linef("Своя сеть: %s, адрес %s. Веб-страница: http://<адрес>/, "
             "TCP-консоль: nc <адрес> %u. TCP-клиент %s",
             s.ap_ssid, s.ap_ip, cfg::kTcpPort, s.tcp_client ? "подключён" : "нет");
}

void oled_line(char* buf, size_t n) {
  const Status s = status_copy();
  if (!s.enabled) {
    snprintf(buf, n, "Wi-Fi выкл");
  } else if (s.sta_connected) {
    snprintf(buf, n, "IP %s", s.sta_ip);
  } else {
    snprintf(buf, n, "AP %s", s.ap_ip);
  }
}

}  // namespace net
