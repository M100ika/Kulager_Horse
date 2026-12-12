#pragma once

// Все настройки прошивки в одном месте. Перед первым запуском сверьте
// со своим стендом. Пароли Wi-Fi — в wifi_secrets.h (не хранится в git).

#include <stdint.h>

namespace cfg {

constexpr const char* kFirmwareVersion = "0.1.0";

// ---- CAN, MCP2515 ----
// Кварц на модуле MCP2515 (надпись на корпусе кварца): 8 или 16 МГц.
// На стенде Mega модуль с 8 МГц работал на 1 Мбит/с без потерь.
constexpr uint8_t kMcpCrystalMhz = 8;
// SPI идёт через преобразователи уровней на BSS138 с подтяжками 10 кОм:
// фронт около 1 мкс, поэтому частота невысокая. Команда «spi <кГц>» меняет
// её без перепрошивки и сохраняет в плате; «can» проверяет SPI на разных
// частотах.
constexpr uint32_t kSpiHz = 500000;
// Принятый кадр определяется по линии INT. Если INT не работает (моторы
// не отвечают, а scan видит их), поставить false: тогда MCP2515 опрашивается
// по SPI.
constexpr bool kCanUseIntPin = true;

// ---- Моторы ----
// CAN ID по умолчанию. Команда «1 id <N>» меняет ID и сохраняет его в памяти
// платы, поэтому для смены ID перепрошивать не нужно.
constexpr uint8_t kDefaultMotorId[2] = {4, 5};
// Мотор 1 питается через CN1 и канал 0 TCA9548A (INA226 U4_INA1),
// мотор 2 — через CN2 и канал 1. Поменять, если моторы подключены иначе.
constexpr uint8_t kInaMuxChannel[2] = {0, 1};

// Начальные настройки движения, как на стенде Mega.
constexpr float kSpeedDps = 90.0f;     // °/с
constexpr float kAccelDps2 = 180.0f;   // °/с²
constexpr float kKp = 30.0f;           // Н·м/рад
constexpr float kKd = 1.0f;            // Н·м·с/рад
constexpr float kMaxTorqueNm = 15.0f;  // Н·м

// ---- Цикл управления ----
constexpr uint32_t kControlPeriodMs = 5;   // 200 Гц
// Ожидание ответов обоих моторов. Чтение кадра по SPI 500 кГц — около 0,5 мс.
constexpr uint32_t kReplyWindowUs = 3000;
constexpr uint32_t kBootProbeMs = 3000;    // ожидание моторов при запуске
constexpr uint32_t kHangRestartMs = 300;   // цикл не отметился — перезагрузка

// ---- Защиты ----
constexpr float kVbatFaultLowV = 33.0f;  // нижняя граница входа DC/DC моторов
constexpr float kVbatFaultHighV = 45.0f;
constexpr float kVbatWarnLowV = 34.0f;
constexpr float kVbatWarnClearV = 34.5f;
constexpr uint32_t kVbatHoldMs = 500;
constexpr int16_t kMotorWarnC = 60;
constexpr int16_t kMotorFaultC = 70;
constexpr float kBoardWarnC = 60.0f;
constexpr float kBoardFaultC = 75.0f;
constexpr uint32_t kLoopGapFaultMs = 20;
constexpr uint16_t kLinkLostMisses = 10;
constexpr uint32_t kSensorsStaleMs = 1000;

// ---- Датчики ----
constexpr uint32_t kI2cHz = 100000;  // на основной шине нет внешних подтяжек
constexpr uint8_t kMuxAddr = 0x70;
constexpr uint8_t kInaAddr = 0x40;
constexpr uint8_t kOledAddr = 0x3C;
constexpr uint8_t kOledMuxChannel = 2;
// Шунты INA226. Сейчас стоит R100 (0,1 Ом): ток до ~0,8 А, при работе моторов
// показания упрутся в предел. После замены на нихром вписать измеренное
// сопротивление и поставить kShuntCalibrated = true.
constexpr float kShuntOhm[2] = {0.1f, 0.1f};
constexpr bool kShuntCalibrated = false;
// Делитель VBAT и поправка по мультиметру: VBAT_мультиметр / VBAT_консоль.
constexpr float kVbatRTopOhm = 100000.0f;
constexpr float kVbatRBottomOhm = 7500.0f;
constexpr float kVbatCalibration = 1.0f;

// ---- Связь ----
constexpr uint32_t kUsbBaud = 921600;
constexpr uint16_t kTcpPort = 23;
constexpr uint16_t kHttpPort = 80;
constexpr const char* kHostname = "kulager";  // kulager.local
// Веб-страница отправила команду движения и перестала опрашивать плату
// дольше этого времени — оба вала освобождаются.
constexpr uint32_t kWebTimeoutMs = 1500;

// Отладочные команды стенда (debug hang). Выключить вне стенда.
constexpr bool kEnableDebugCommands = true;

}  // namespace cfg
