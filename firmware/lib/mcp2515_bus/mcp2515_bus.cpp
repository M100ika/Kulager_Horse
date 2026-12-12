#include "mcp2515_bus.h"

#include <mcp2515.h>
#include <string.h>

#include <initializer_list>

Mcp2515Bus::Mcp2515Bus(uint8_t cs_pin, uint8_t int_pin, bool use_int)
    : cs_pin_(cs_pin), int_pin_(int_pin), use_int_(use_int) {}

bool Mcp2515Bus::begin(SPIClass& spi, uint32_t spi_hz, uint8_t crystal_mhz) {
  crystal_mhz_ = crystal_mhz;
  spi_ = &spi;
  pinMode(int_pin_, INPUT_PULLUP);
  return set_spi_hz(spi_hz);
}

bool Mcp2515Bus::set_spi_hz(uint32_t hz) {
  if (spi_ == nullptr) return false;
  // Частота SPI у библиотеки задаётся только в конструкторе.
  delete mcp_;
  mcp_ = new MCP2515(cs_pin_, hz, spi_);
  spi_hz_ = hz;
  return restart();
}

namespace {
constexpr uint8_t kInstrReset = 0xC0;
constexpr uint8_t kInstrRead = 0x03;
constexpr uint8_t kInstrWrite = 0x02;
constexpr uint8_t kRegCanstat = 0x0E;
constexpr uint8_t kRegCanctrl = 0x0F;
constexpr uint8_t kRegCnf1 = 0x2A;
}  // namespace

Mcp2515Bus::Probe Mcp2515Bus::probe(uint32_t hz) {
  Probe p;
  if (spi_ == nullptr) return p;
  const SPISettings settings(hz, MSBFIRST, SPI_MODE0);
  auto transfer = [&](std::initializer_list<uint8_t> bytes) {
    uint8_t last = 0;
    spi_->beginTransaction(settings);
    digitalWrite(cs_pin_, LOW);
    for (uint8_t b : bytes) last = spi_->transfer(b);
    digitalWrite(cs_pin_, HIGH);
    spi_->endTransaction();
    return last;
  };
  transfer({kInstrReset});
  delay(5);
  p.canstat = transfer({kInstrRead, kRegCanstat, 0x00});
  p.canctrl = transfer({kInstrRead, kRegCanctrl, 0x00});
  transfer({kInstrWrite, kRegCnf1, 0x55});
  p.echo_55 = transfer({kInstrRead, kRegCnf1, 0x00});
  transfer({kInstrWrite, kRegCnf1, 0xAA});
  p.echo_aa = transfer({kInstrRead, kRegCnf1, 0x00});
  p.mirror = transfer({kInstrRead, kRegCanstat, 0xA5});
  return p;
}

bool Mcp2515Bus::restart() {
  if (mcp_ == nullptr) return false;
  const CAN_CLOCK clock = crystal_mhz_ == 16 ? MCP_16MHZ : MCP_8MHZ;
  ok_ = mcp_->reset() == MCP2515::ERROR_OK &&
        mcp_->setBitrate(CAN_1000KBPS, clock) == MCP2515::ERROR_OK &&
        mcp_->setNormalMode() == MCP2515::ERROR_OK;
  return ok_;
}

bool Mcp2515Bus::send(const can::Frame& frame) {
  if (!ok_) return false;
  struct can_frame tx;
  tx.can_id = frame.extended ? (frame.id & CAN_EFF_MASK) | CAN_EFF_FLAG
                             : frame.id & CAN_SFF_MASK;
  if (frame.rtr) tx.can_id |= CAN_RTR_FLAG;
  tx.can_dlc = frame.len > 8 ? 8 : frame.len;
  memcpy(tx.data, frame.data, tx.can_dlc);
  return mcp_->sendMessage(&tx) == MCP2515::ERROR_OK;
}

bool Mcp2515Bus::receive(can::Frame& frame) {
  if (!ok_) return false;
  const bool by_int = use_int_ && !int_broken_;
  if (by_int && digitalRead(int_pin_) == HIGH) {
    // Раз в 500 мкс проверить по SPI: если кадр есть, а INT так и остался
    // высоким, линия INT не работает — дальше опрос только по SPI.
    const uint32_t now = micros();
    if (now - last_spi_check_us_ < 500) return false;
    last_spi_check_us_ = now;
    if (!mcp_->checkReceive()) return false;
    delayMicroseconds(20);
    if (digitalRead(int_pin_) == HIGH) int_broken_ = true;
  }

  struct can_frame rx;
  if (mcp_->readMessage(&rx) != MCP2515::ERROR_OK) {
    // INT держится не из-за кадра, а из-за флагов ошибок: снять их,
    // иначе линия останется низкой и каждый опрос будет идти по SPI.
    if (by_int) {
      const uint8_t eflg = mcp_->getErrorFlags();
      if (eflg & (MCP2515::EFLG_RX0OVR | MCP2515::EFLG_RX1OVR)) {
        mcp_->clearRXnOVRFlags();
      }
      mcp_->clearERRIF();
      mcp_->clearMERR();
    }
    return false;
  }
  frame.extended = (rx.can_id & CAN_EFF_FLAG) != 0;
  frame.rtr = (rx.can_id & CAN_RTR_FLAG) != 0;
  frame.id = rx.can_id & (frame.extended ? CAN_EFF_MASK : CAN_SFF_MASK);
  frame.len = rx.can_dlc > 8 ? 8 : rx.can_dlc;
  memcpy(frame.data, rx.data, frame.len);
  return true;
}

Mcp2515Bus::Errors Mcp2515Bus::errors() {
  Errors e;
  if (mcp_ == nullptr) return e;
  e.tec = mcp_->errorCountTX();
  e.rec = mcp_->errorCountRX();
  e.eflg = mcp_->getErrorFlags();
  return e;
}
