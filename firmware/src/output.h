#pragma once

// Вывод консоли. Строки кладутся в очереди получателей без ожидания:
// задача управления никогда не ждёт USB или сеть. Если очередь заполнена,
// строка пропускается и учитывается в счётчике.
//
// Сообщения идут в USB, в TCP (если клиент вошёл) и в журнал веб-страницы.
// Телеметрия — только в USB и TCP.

#include <Arduino.h>

namespace out {

enum class Kind : uint8_t { kMessage, kTelemetry };
enum class Sink : uint8_t { kUsb, kTcp };

void init();

void line(const char* text, Kind kind = Kind::kMessage);
void linef(const char* fmt, ...) __attribute__((format(printf, 1, 2)));

void set_enabled(Sink sink, bool on);
// Пишет накопленные строки в поток. Возвращает число строк.
size_t drain(Sink sink, Print& to);
uint32_t dropped(Sink sink);

// Журнал сообщений для веб-страницы: номер последней строки и JSON-массив
// строк с номерами больше after.
uint32_t log_seq();
size_t log_json(uint32_t after, char* buf, size_t n);

// Строка JSON: кавычки, обратная косая черта и управляющие символы
// экранируются. Возвращает длину записанного.
size_t json_escape(const char* in, char* buf, size_t n);

}  // namespace out
