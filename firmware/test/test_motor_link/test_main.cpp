// Обмен с одним мотором на поддельной шине: сопоставление ответа по ID,
// пропуски, задержка, опоздавшие ответы. Железо не нужно: pio test -e native.

#include <string.h>
#include <unity.h>

#include "ak80_mit.h"
#include "can_bus.h"
#include "motor_link.h"

namespace {

class FakeBus : public can::Bus {
 public:
  bool send(const can::Frame& f) override {
    if (fail_send) return false;
    if (sent_count < kMax) sent[sent_count++] = f;
    return true;
  }
  bool receive(can::Frame& f) override {
    if (rx_head == rx_count) return false;
    f = rx[rx_head++];
    return true;
  }
  void push(const can::Frame& f) { rx[rx_count++] = f; }

  static constexpr int kMax = 16;
  can::Frame sent[kMax];
  int sent_count = 0;
  can::Frame rx[kMax];
  int rx_count = 0;
  int rx_head = 0;
  bool fail_send = false;
};

// Ответ мотора: середина шкалы (позиция, скорость, момент около нуля), 25 °C.
can::Frame reply(uint8_t motor_id, uint8_t error = 0) {
  can::Frame f;
  f.id = 0;
  f.len = 8;
  const uint8_t data[8] = {motor_id, 0x80, 0x00, 0x80, 0x08, 0x00, 65, error};
  memcpy(f.data, data, 8);
  return f;
}

const ak80::Command kZero = {0.0f, 0.0f, 0.0f, 0.0f, 0.0f};

}  // namespace

void setUp() {}
void tearDown() {}

static void test_command_goes_to_motor_id() {
  FakeBus bus;
  motorlink::MotorLink link(bus, 4);
  TEST_ASSERT_TRUE(link.send_command(kZero, 1000));
  TEST_ASSERT_EQUAL(1, bus.sent_count);
  TEST_ASSERT_EQUAL_UINT32(4, bus.sent[0].id);
  TEST_ASSERT_FALSE(bus.sent[0].extended);
  TEST_ASSERT_EQUAL_UINT8(8, bus.sent[0].len);
  TEST_ASSERT_TRUE(link.waiting());
}

static void test_matching_reply_is_accepted() {
  FakeBus bus;
  motorlink::MotorLink link(bus, 4);
  link.send_command(kZero, 1000);
  TEST_ASSERT_TRUE(link.accept(reply(4), 1350));
  TEST_ASSERT_FALSE(link.waiting());
  TEST_ASSERT_TRUE(link.close());
  TEST_ASSERT_TRUE(link.fresh());
  TEST_ASSERT_TRUE(link.has_feedback());
  TEST_ASSERT_EQUAL_INT16(25, link.feedback().temperature_c);
  TEST_ASSERT_EQUAL_UINT16(0, link.miss_streak());
  TEST_ASSERT_EQUAL_UINT32(1, link.stats().sent);
  TEST_ASSERT_EQUAL_UINT32(1, link.stats().replies);
  TEST_ASSERT_EQUAL_UINT32(350, link.stats().rtt_max_us);
}

static void test_reply_from_other_motor_is_ignored() {
  FakeBus bus;
  motorlink::MotorLink link(bus, 4);
  link.send_command(kZero, 0);
  TEST_ASSERT_FALSE(link.accept(reply(5), 100));
  TEST_ASSERT_TRUE(link.waiting());
  TEST_ASSERT_FALSE(link.close());
  TEST_ASSERT_FALSE(link.fresh());
  TEST_ASSERT_EQUAL_UINT16(1, link.miss_streak());
}

static void test_extended_and_short_frames_are_ignored() {
  FakeBus bus;
  motorlink::MotorLink link(bus, 4);
  link.send_command(kZero, 0);
  can::Frame ext = reply(4);
  ext.extended = true;
  TEST_ASSERT_FALSE(link.accept(ext, 10));
  can::Frame rtr = reply(4);
  rtr.rtr = true;
  TEST_ASSERT_FALSE(link.accept(rtr, 10));
  can::Frame shortf = reply(4);
  shortf.len = 5;
  TEST_ASSERT_FALSE(link.accept(shortf, 10));
  TEST_ASSERT_TRUE(link.waiting());
}

static void test_miss_streak_counts_and_resets() {
  FakeBus bus;
  motorlink::MotorLink link(bus, 4);
  for (int i = 0; i < 3; i++) {
    link.send_command(kZero, 0);
    link.close();
  }
  TEST_ASSERT_EQUAL_UINT16(3, link.miss_streak());
  link.send_command(kZero, 0);
  link.accept(reply(4), 10);
  link.close();
  TEST_ASSERT_EQUAL_UINT16(0, link.miss_streak());
  TEST_ASSERT_EQUAL_UINT16(3, link.stats().miss_streak_max);
  TEST_ASSERT_EQUAL_UINT32(4, link.stats().sent);
  TEST_ASSERT_EQUAL_UINT32(1, link.stats().replies);
}

static void test_send_failure_counts_as_miss() {
  FakeBus bus;
  bus.fail_send = true;
  motorlink::MotorLink link(bus, 4);
  TEST_ASSERT_FALSE(link.send_command(kZero, 0));
  TEST_ASSERT_FALSE(link.waiting());
  TEST_ASSERT_FALSE(link.close());
  TEST_ASSERT_EQUAL_UINT16(1, link.miss_streak());
  TEST_ASSERT_EQUAL_UINT32(1, link.stats().send_failures);
}

static void test_late_reply_is_consumed_but_not_counted() {
  FakeBus bus;
  motorlink::MotorLink link(bus, 4);
  link.send_command(kZero, 0);
  link.close();
  TEST_ASSERT_TRUE(link.accept(reply(4), 5000));
  TEST_ASSERT_EQUAL_UINT32(0, link.stats().replies);
  TEST_ASSERT_EQUAL_UINT32(1, link.stats().late);
  TEST_ASSERT_FALSE(link.has_feedback());
}

static void test_close_without_exchange_keeps_state() {
  FakeBus bus;
  motorlink::MotorLink link(bus, 4);
  TEST_ASSERT_FALSE(link.close());
  TEST_ASSERT_EQUAL_UINT16(0, link.miss_streak());
}

static void test_special_frames_and_id_change() {
  FakeBus bus;
  motorlink::MotorLink link(bus, 1);
  link.set_id(7);
  TEST_ASSERT_EQUAL_UINT8(7, link.id());
  link.send_enter(0);
  link.close();
  link.send_exit(0);
  link.close();
  link.send_zero(0);
  TEST_ASSERT_EQUAL(3, bus.sent_count);
  TEST_ASSERT_EQUAL_UINT32(7, bus.sent[0].id);
  TEST_ASSERT_EQUAL_HEX8(0xFC, bus.sent[0].data[7]);
  TEST_ASSERT_EQUAL_HEX8(0xFD, bus.sent[1].data[7]);
  TEST_ASSERT_EQUAL_HEX8(0xFE, bus.sent[2].data[7]);
}

static void test_reset_stats() {
  FakeBus bus;
  motorlink::MotorLink link(bus, 4);
  link.send_command(kZero, 0);
  link.accept(reply(4), 200);
  link.close();
  link.reset_stats();
  TEST_ASSERT_EQUAL_UINT32(0, link.stats().sent);
  TEST_ASSERT_EQUAL_UINT32(0, link.stats().replies);
  TEST_ASSERT_TRUE(link.has_feedback());
}

static void test_mean_rtt() {
  FakeBus bus;
  motorlink::MotorLink link(bus, 4);
  link.send_command(kZero, 0);
  link.accept(reply(4), 200);
  link.close();
  link.send_command(kZero, 1000);
  link.accept(reply(4), 1400);
  link.close();
  TEST_ASSERT_EQUAL_UINT32(300, link.stats().rtt_mean_us());
  TEST_ASSERT_EQUAL_UINT32(400, link.stats().rtt_max_us);
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_command_goes_to_motor_id);
  RUN_TEST(test_matching_reply_is_accepted);
  RUN_TEST(test_reply_from_other_motor_is_ignored);
  RUN_TEST(test_extended_and_short_frames_are_ignored);
  RUN_TEST(test_miss_streak_counts_and_resets);
  RUN_TEST(test_send_failure_counts_as_miss);
  RUN_TEST(test_late_reply_is_consumed_but_not_counted);
  RUN_TEST(test_close_without_exchange_keeps_state);
  RUN_TEST(test_special_frames_and_id_change);
  RUN_TEST(test_reset_stats);
  RUN_TEST(test_mean_rtt);
  return UNITY_END();
}
