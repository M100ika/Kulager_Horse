#pragma once

// Выполнение строки консоли из любого источника: USB, TCP, веб-страница.
// help, stream и wifi выполняются сразу, остальное уходит в очередь задачи
// управления. Ответы приходят в общий вывод.

#include "parser.h"
#include "shared.h"

console::Result execute_line(const char* line, Source source);

// Справка: строки по одной в вывод.
void print_help();
