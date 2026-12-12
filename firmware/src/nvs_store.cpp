#include "nvs_store.h"

#include <Preferences.h>

#include "config.h"

namespace nvs_store {

namespace {
constexpr const char* kNamespace = "kulager";
const char* const kIdKeys[2] = {"id1", "id2"};
}  // namespace

void load_motor_ids(uint8_t ids[2]) {
  Preferences prefs;
  const bool opened = prefs.begin(kNamespace, true);
  for (uint8_t i = 0; i < 2; i++) {
    uint8_t id = opened ? prefs.getUChar(kIdKeys[i], cfg::kDefaultMotorId[i])
                        : cfg::kDefaultMotorId[i];
    if (id > 127) id = cfg::kDefaultMotorId[i];  // 0 — мотор не подключён
    ids[i] = id;
  }
  if (opened) prefs.end();
}

uint32_t load_spi_hz() {
  Preferences prefs;
  uint32_t hz = cfg::kSpiHz;
  if (prefs.begin(kNamespace, true)) {
    hz = prefs.getULong("spi_hz", cfg::kSpiHz);
    prefs.end();
  }
  return hz >= 50000 && hz <= 10000000 ? hz : cfg::kSpiHz;
}

bool save_spi_hz(uint32_t hz) {
  Preferences prefs;
  if (!prefs.begin(kNamespace, false)) return false;
  const bool ok = prefs.putULong("spi_hz", hz) > 0;
  prefs.end();
  return ok;
}

bool save_motor_id(uint8_t index, uint8_t id) {
  if (index > 1) return false;
  Preferences prefs;
  if (!prefs.begin(kNamespace, false)) return false;
  const bool ok = prefs.putUChar(kIdKeys[index], id) == 1;
  prefs.end();
  return ok;
}

}  // namespace nvs_store
