// Разбор команд консоли и формат телеметрии. pio test -e native.

#include <string.h>
#include <unity.h>

#include "parser.h"
#include "telemetry.h"

using console::Error;
using console::Target;
using console::Verb;

void setUp() {}
void tearDown() {}

static void test_motor_command_with_prefix() {
  const console::Result r = console::parse("1 m 90");
  TEST_ASSERT_EQUAL(Error::kNone, r.error);
  TEST_ASSERT_EQUAL(Target::kMotor1, r.cmd.target);
  TEST_ASSERT_EQUAL(Verb::kMove, r.cmd.verb);
  TEST_ASSERT_EQUAL_FLOAT(90.0f, r.cmd.a);
}

static void test_both_motors_and_long_names() {
  console::Result r = console::parse("* hold");
  TEST_ASSERT_EQUAL(Error::kNone, r.error);
  TEST_ASSERT_EQUAL(Target::kBoth, r.cmd.target);
  TEST_ASSERT_EQUAL(Verb::kHold, r.cmd.verb);
  r = console::parse("2 move -45");
  TEST_ASSERT_EQUAL(Target::kMotor2, r.cmd.target);
  TEST_ASSERT_EQUAL(Verb::kMove, r.cmd.verb);
  TEST_ASSERT_EQUAL_FLOAT(-45.0f, r.cmd.a);
}

static void test_bare_stop_releases_both() {
  console::Result r = console::parse("x");
  TEST_ASSERT_EQUAL(Error::kNone, r.error);
  TEST_ASSERT_EQUAL(Verb::kStop, r.cmd.verb);
  TEST_ASSERT_EQUAL(Target::kBoth, r.cmd.target);
  r = console::parse("2 stop");
  TEST_ASSERT_EQUAL(Target::kMotor2, r.cmd.target);
}

static void test_motion_without_motor_is_rejected() {
  TEST_ASSERT_EQUAL(Error::kNeedMotor, console::parse("m 90").error);
  TEST_ASSERT_EQUAL(Error::kNeedMotor, console::parse("hold").error);
  TEST_ASSERT_EQUAL(Error::kNeedMotor, console::parse("kp 40").error);
}

static void test_global_command_with_motor_is_rejected() {
  TEST_ASSERT_EQUAL(Error::kNoMotorAllowed, console::parse("1 s").error);
  TEST_ASSERT_EQUAL(Error::kNoMotorAllowed, console::parse("* scan").error);
}

static void test_comma_decimal_and_case() {
  const console::Result r = console::parse("1 M 90,5");
  TEST_ASSERT_EQUAL(Error::kNone, r.error);
  TEST_ASSERT_EQUAL_FLOAT(90.5f, r.cmd.a);
}

static void test_number_errors() {
  TEST_ASSERT_EQUAL(Error::kBadNumber, console::parse("1 m abc").error);
  TEST_ASSERT_EQUAL(Error::kBadNumber, console::parse("1 m nan").error);
  TEST_ASSERT_EQUAL(Error::kBadNumber, console::parse("1 m inf").error);
  TEST_ASSERT_EQUAL(Error::kMissingArg, console::parse("1 m").error);
  TEST_ASSERT_EQUAL(Error::kExtraArg, console::parse("1 m 90 5").error);
  const console::Result r = console::parse("1 m 1000");
  TEST_ASSERT_EQUAL(Error::kOutOfRange, r.error);
  TEST_ASSERT_FLOAT_WITHIN(0.1f, 687.5f, r.hi);
  TEST_ASSERT_FLOAT_WITHIN(0.1f, -687.5f, r.lo);
}

static void test_id_command() {
  console::Result r = console::parse("2 id 5");
  TEST_ASSERT_EQUAL(Error::kNone, r.error);
  TEST_ASSERT_EQUAL(Verb::kId, r.cmd.verb);
  TEST_ASSERT_EQUAL_FLOAT(5.0f, r.cmd.a);
  TEST_ASSERT_EQUAL(Error::kBothNotAllowed, console::parse("* id 5").error);
  TEST_ASSERT_EQUAL(Error::kNotInteger, console::parse("1 id 5.5").error);
  TEST_ASSERT_EQUAL(Error::kOutOfRange, console::parse("1 id 128").error);
  r = console::parse("2 id 0");  // 0 — мотор не подключён
  TEST_ASSERT_EQUAL(Error::kNone, r.error);
  TEST_ASSERT_EQUAL_FLOAT(0.0f, r.cmd.a);
}

static void test_cycle_two_args() {
  const console::Result r = console::parse("* c 45 3");
  TEST_ASSERT_EQUAL(Error::kNone, r.error);
  TEST_ASSERT_EQUAL(Verb::kCycle, r.cmd.verb);
  TEST_ASSERT_EQUAL_FLOAT(45.0f, r.cmd.a);
  TEST_ASSERT_EQUAL_FLOAT(3.0f, r.cmd.b);
  TEST_ASSERT_EQUAL(Error::kMissingArg, console::parse("1 c 45").error);
  TEST_ASSERT_EQUAL(Error::kNotInteger, console::parse("1 c 45 2.5").error);
}

static void test_subcommands() {
  TEST_ASSERT_EQUAL(Verb::kStats, console::parse("stats").cmd.verb);
  TEST_ASSERT_EQUAL(Verb::kStatsReset, console::parse("stats reset").cmd.verb);
  TEST_ASSERT_EQUAL(Error::kUnknown, console::parse("stats foo").error);
  TEST_ASSERT_EQUAL(Verb::kDebugHang, console::parse("debug hang").cmd.verb);
  TEST_ASSERT_EQUAL(Verb::kI2cScan, console::parse("i2c").cmd.verb);
  TEST_ASSERT_EQUAL(Verb::kCanDiag, console::parse("can").cmd.verb);
  const console::Result spi = console::parse("spi 250");
  TEST_ASSERT_EQUAL(Error::kNone, spi.error);
  TEST_ASSERT_EQUAL(Verb::kSpi, spi.cmd.verb);
  TEST_ASSERT_EQUAL_FLOAT(250.0f, spi.cmd.a);
  TEST_ASSERT_EQUAL(Error::kOutOfRange, console::parse("spi 20000").error);
  TEST_ASSERT_EQUAL(Error::kNoMotorAllowed, console::parse("1 i2c").error);
  TEST_ASSERT_EQUAL(Error::kUnknown, console::parse("debug").error);
}

static void test_empty_and_unknown() {
  TEST_ASSERT_EQUAL(Error::kEmpty, console::parse("").error);
  TEST_ASSERT_EQUAL(Error::kEmpty, console::parse("   \t ").error);
  TEST_ASSERT_EQUAL(Error::kUnknown, console::parse("foo").error);
  TEST_ASSERT_EQUAL(Error::kUnknown, console::parse("3 m 90").error);
  TEST_ASSERT_EQUAL(Error::kNeedMotor, console::parse("1").error);
}

static void test_stream_range() {
  console::Result r = console::parse("stream 50");
  TEST_ASSERT_EQUAL(Error::kNone, r.error);
  TEST_ASSERT_EQUAL(Verb::kStream, r.cmd.verb);
  TEST_ASSERT_EQUAL(Error::kOutOfRange, console::parse("stream 101").error);
}

static void test_motion_flags() {
  TEST_ASSERT_TRUE(console::is_motion(Verb::kMove));
  TEST_ASSERT_TRUE(console::is_motion(Verb::kVel));
  TEST_ASSERT_TRUE(console::is_motion(Verb::kOn));
  TEST_ASSERT_FALSE(console::is_motion(Verb::kStop));
  TEST_ASSERT_FALSE(console::is_motion(Verb::kStatus));
}

static void test_error_text() {
  char buf[128];
  console::describe_error(console::parse("1 m 1000"), buf, sizeof(buf));
  TEST_ASSERT_NOT_NULL(strstr(buf, "687"));
  console::describe_error(console::parse("m 90"), buf, sizeof(buf));
  TEST_ASSERT_NOT_NULL(strstr(buf, "1, 2 или *"));
}

static void test_telemetry_line() {
  console::Sample s;
  s.t_ms = 15070;
  s.state = 'N';
  s.vbat_valid = true;
  s.vbat_v = 35.82f;
  s.board_valid = true;
  s.board_c = 31.5f;
  s.m[0] = {'M', 12.41f, 5.89f, 38.6f, 3.2f, 24, 0, true, 0.41f, true};
  s.m[1] = {'H', 0.0f, 0.02f, 0.0f, 0.15f, 23, 0, true, 0.03f, true};
  char buf[256];
  console::format_telemetry(s, buf, sizeof(buf));
  TEST_ASSERT_EQUAL_STRING(
      "15070,N,35.82,31.5,M,12.41,5.89,38.6,3.20,24,0,0.41,"
      "H,0.00,0.02,0.0,0.15,23,0,0.03",
      buf);
}

static void test_telemetry_missing_values_are_empty() {
  console::Sample s;
  s.t_ms = 1;
  s.state = 'F';
  s.m[0].mode = 'O';
  s.m[1].mode = 'O';
  char buf[256];
  console::format_telemetry(s, buf, sizeof(buf));
  TEST_ASSERT_EQUAL_STRING("1,F,,,O,0.00,,,,,,,O,0.00,,,,,,", buf);
}

static void test_telemetry_header_matches_columns() {
  int commas = 0;
  for (const char* c = console::kTelemetryHeader; *c; c++) commas += *c == ',';
  TEST_ASSERT_EQUAL(19, commas);
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_motor_command_with_prefix);
  RUN_TEST(test_both_motors_and_long_names);
  RUN_TEST(test_bare_stop_releases_both);
  RUN_TEST(test_motion_without_motor_is_rejected);
  RUN_TEST(test_global_command_with_motor_is_rejected);
  RUN_TEST(test_comma_decimal_and_case);
  RUN_TEST(test_number_errors);
  RUN_TEST(test_id_command);
  RUN_TEST(test_cycle_two_args);
  RUN_TEST(test_subcommands);
  RUN_TEST(test_empty_and_unknown);
  RUN_TEST(test_stream_range);
  RUN_TEST(test_motion_flags);
  RUN_TEST(test_error_text);
  RUN_TEST(test_telemetry_line);
  RUN_TEST(test_telemetry_missing_values_are_empty);
  RUN_TEST(test_telemetry_header_matches_columns);
  return UNITY_END();
}
