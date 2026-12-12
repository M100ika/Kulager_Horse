#include "command_exec.h"

#include <string.h>

#include "config.h"
#include "net_task.h"
#include "output.h"
#include "telemetry.h"

namespace {

const char* const kHelp[] = {
    "Команды: <мотор> <команда> [аргументы], мотор 1, 2 или * (оба).",
    "Углы в градусах выходного вала, скорость в °/с, дробные через точку или запятую.",
    "  x                 освободить ОБА вала; 1 x или 2 x — один",
    "  <м> on / off      войти в режим управления / выйти из него",
    "  <м> m <угол>      ход в позицию, например 1 m 90 (move)",
    "  <м> r <угол>      поворот от текущей уставки (rel)",
    "  <м> v <°/с>       вращение; v 0 плавно останавливает (vel)",
    "  <м> c <угол> <N>  N раз туда и обратно, статистика ходов (cycle)",
    "  <м> hold          держать текущую позицию",
    "  <м> zero          текущая позиция становится нулём (вал свободен)",
    "  <м> speed <°/с>   наибольшая скорость ходов, 1–300",
    "  <м> accel <°/с²>  наибольшее ускорение, 10–1000",
    "  <м> kp / kd / maxt  жёсткость 1–200, демпфирование 0–5, предел момента 1–60 Н·м",
    "  1 id <N>          CAN ID мотора 1 (сохраняется в плате), 0 — не подключён",
    "  s                 состояние моторов и платы",
    "  stats / stats reset  статистика связи и ходов",
    "  stream <Гц>       телеметрия CSV до 100 Гц, stream 0 выключает",
    "  scan              поиск CAN ID, моторы выключены",
    "  reset             сброс аварии, если причина ушла",
    "  wifi              адреса и состояние Wi-Fi",
    "  i2c               адреса устройств I2C на шине и каналах мультиплексора",
    "  can               проверка SPI до MCP2515 на частотах 1000–50 кГц",
    "  spi <кГц>         частота SPI MCP2515 (сохраняется в плате), 50–10000",
    "Команды движения сами включают мотор. Остановить: x и Enter.",
};

}  // namespace

void print_help() {
  for (const char* line : kHelp) out::line(line);
  if (cfg::kEnableDebugCommands) {
    out::line("  debug hang        зависание цикла управления: проверка watchdog");
  }
}

console::Result execute_line(const char* line, Source source) {
  const console::Result r = console::parse(line);
  if (r.error == console::Error::kEmpty) return r;

  if (source != Source::kUsb) out::linef("> %s  [%s]", line, source_name(source));

  if (r.error != console::Error::kNone) {
    char msg[128];
    console::describe_error(r, msg, sizeof(msg));
    out::line(msg);
    return r;
  }

  switch (r.cmd.verb) {
    case console::Verb::kHelp:
      print_help();
      return r;
    case console::Verb::kStream:
      shared::set_stream_hz(r.cmd.a);
      if (r.cmd.a > 0.0f) {
        out::line(console::kTelemetryHeader);
      } else {
        out::line("Телеметрия выключена");
      }
      return r;
    case console::Verb::kWifi:
      net::print_status();
      return r;
    case console::Verb::kI2cScan:
      shared::request_i2c_scan();
      out::line("I2C: прохожу основную шину и каналы 0–7 TCA9548A…");
      return r;
    case console::Verb::kDebugHang:
      if (!cfg::kEnableDebugCommands) {
        out::line("Отладочные команды выключены в config.h");
        return r;
      }
      break;
    default:
      break;
  }

  ControlRequest req;
  req.cmd = r.cmd;
  req.source = source;
  if (!shared::post(req)) out::line("Очередь команд заполнена, повторите");
  return r;
}
