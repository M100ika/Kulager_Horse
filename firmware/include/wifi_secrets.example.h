#pragma once

// Образец. Скопировать в wifi_secrets.h рядом и вписать свои значения:
//   cp include/wifi_secrets.example.h include/wifi_secrets.h
// wifi_secrets.h не хранится в git. Без него прошивка собирается,
// но Wi-Fi выключен.

namespace secrets {

// Сеть, к которой плата подключается сама.
constexpr const char* kStaSsid = "NU_Guest";
constexpr const char* kStaPassword = "";  // пусто для открытой сети

// Своя сеть платы Kulager-XXXX (XXXX — конец MAC-адреса), адрес 192.168.4.1.
// Пароль не короче 8 символов.
constexpr const char* kApPassword = "change-me-please";

// Вход в TCP-консоль (порт 23) и на веб-страницу (порт 80).
constexpr const char* kConsolePassword = "change-me";
constexpr const char* kWebUser = "kulager";
constexpr const char* kWebPassword = "change-me";

}  // namespace secrets
