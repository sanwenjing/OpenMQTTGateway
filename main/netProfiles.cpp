/*
  Theengs OpenMQTTGateway - We Unite Sensors in One Open-Source Interface

   Act as a gateway between your 433mhz, infrared IR, BLE, LoRa signal and one interface like an MQTT broker
   Send and receiving command by MQTT

  Remember the last N WiFi networks the gateway successfully connected to, so that it can
  rotate between them instead of hammering a single (possibly gone) access point.

    Copyright: (c)Florian ROBERT

    This file is part of OpenMQTTGateway.

    OpenMQTTGateway is free software: you can redistribute it and/or modify
    it under the terms of the GNU General Public License as published by
    the Free Software Foundation, either version 3 of the License, or
    (at your option) any later version.

    OpenMQTTGateway is distributed in the hope that it will be useful,
    but WITHOUT ANY WARRANTY; without even the implied warranty of
    MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
    GNU General Public License for more details.

    You should have received a copy of the GNU General Public License
    along with OpenMQTTGateway.  If not, see <http://www.gnu.org/licenses/>.
*/
#include "netProfiles.h"

#if !defined(ESP32) && !defined(ESP8266)
// No non volatile storage abstraction on plain Arduino boards: keep the feature a no-op.
void netProfilesBegin() {}
int netProfilesCount() {
  return 0;
}
bool netProfilesGet(int, char*, size_t, char*, size_t) {
  return false;
}
bool netProfilesRemember(const char*, const char*) {
  return false;
}
void netProfilesForget(const char*) {}
void netProfilesClear() {}
void netProfilesFlush() {}

#else

#  if defined(ESP32)
#    include <Preferences.h>
#  else
#    include <EEPROM.h>
#    define NET_PROFILES_EEPROM_SIZE 512
#    define NET_PROFILES_MAGIC      0x4F4D4731UL // "OMG1"
#  endif

// Refreshing an already known network only touches a timestamp: writing it on every reconnection
// would wear the flash out on a flapping access point. Keep it to one write per hour.
#ifndef NET_PROFILES_PERSIST_MS
#  define NET_PROFILES_PERSIST_MS (60UL * 60UL * 1000UL)
#endif

static NetProfile profiles[NET_PROFILES_MAX];
static uint32_t profileSeq = 0; // monotonic counter, biggest value = most recently used
static uint32_t lastPersistMs = 0;
static bool pendingTimestamp = false;

#if defined(ESP32)
static Preferences netPref;
#endif

static void netProfilesStore() {
#if defined(ESP32)
  netPref.begin("netprof", false);
  netPref.putBytes("list", profiles, sizeof(profiles));
  netPref.end();
#else
  EEPROM.begin(NET_PROFILES_EEPROM_SIZE);
  EEPROM.put(0, NET_PROFILES_MAGIC);
  EEPROM.put(sizeof(uint32_t), profiles);
  EEPROM.commit();
#endif
  lastPersistMs = millis();
  pendingTimestamp = false;
}

static void netProfilesSanitize() {
  for (int i = 0; i < NET_PROFILES_MAX; i++) {
    if (!profiles[i].valid) {
      memset(&profiles[i], 0, sizeof(NetProfile));
      continue;
    }
    profiles[i].ssid[NET_PROFILE_SSID_LEN - 1] = '\0';
    profiles[i].pass[NET_PROFILE_PASS_LEN - 1] = '\0';
    if (profiles[i].ssid[0] == '\0') {
      memset(&profiles[i], 0, sizeof(NetProfile));
      continue;
    }
    if (profiles[i].lastOk > profileSeq)
      profileSeq = profiles[i].lastOk;
  }
}

void netProfilesBegin() {
  memset(profiles, 0, sizeof(profiles));
  profileSeq = 0;
  pendingTimestamp = false;

#if defined(ESP32)
  netPref.begin("netprof", true);
  const size_t stored = netPref.getBytesLength("list");
  if (stored == sizeof(profiles)) {
    netPref.getBytes("list", profiles, sizeof(profiles));
  }
  netPref.end();
#else
  EEPROM.begin(NET_PROFILES_EEPROM_SIZE);
  uint32_t magic = 0;
  EEPROM.get(0, magic);
  if (magic == NET_PROFILES_MAGIC) {
    EEPROM.get(sizeof(uint32_t), profiles);
  }
#endif

  netProfilesSanitize();
}

int netProfilesCount() {
  int count = 0;
  for (int i = 0; i < NET_PROFILES_MAX; i++) {
    if (profiles[i].valid && profiles[i].ssid[0]) count++;
  }
  return count;
}

bool netProfilesGet(int index, char* ssid, size_t ssidLen, char* pass, size_t passLen) {
  if (index < 0 || index >= NET_PROFILES_MAX || !profiles[index].valid || !profiles[index].ssid[0])
    return false;
  if (ssid && ssidLen)
    strncpy(ssid, profiles[index].ssid, ssidLen - 1), ssid[ssidLen - 1] = '\0';
  if (pass && passLen)
    strncpy(pass, profiles[index].pass, passLen - 1), pass[passLen - 1] = '\0';
  return true;
}

bool netProfilesRemember(const char* ssid, const char* pass) {
  if (ssid == nullptr || ssid[0] == '\0')
    return false;
  if (strlen(ssid) >= NET_PROFILE_SSID_LEN)
    return false;
  const char* password = pass ? pass : "";

  int existing = -1;
  int freeSlot = -1;
  int oldest = 0;
  for (int i = 0; i < NET_PROFILES_MAX; i++) {
    if (profiles[i].valid && profiles[i].ssid[0]) {
      if (strcmp(profiles[i].ssid, ssid) == 0)
        existing = i;
      if (profiles[i].lastOk < profiles[oldest].lastOk)
        oldest = i;
    } else if (freeSlot < 0) {
      freeSlot = i;
    }
  }

  bool setChanged = false;

  if (existing >= 0) {
    if (strncmp(profiles[existing].pass, password, NET_PROFILE_PASS_LEN - 1) != 0) {
      strncpy(profiles[existing].pass, password, NET_PROFILE_PASS_LEN - 1);
      profiles[existing].pass[NET_PROFILE_PASS_LEN - 1] = '\0';
      setChanged = true;
    }
    profiles[existing].lastOk = ++profileSeq;
    pendingTimestamp = true;
  } else {
    const int slot = (freeSlot >= 0) ? freeSlot : oldest;
    memset(&profiles[slot], 0, sizeof(NetProfile));
    strncpy(profiles[slot].ssid, ssid, NET_PROFILE_SSID_LEN - 1);
    strncpy(profiles[slot].pass, password, NET_PROFILE_PASS_LEN - 1);
    profiles[slot].lastOk = ++profileSeq;
    profiles[slot].valid = 1;
    pendingTimestamp = true;
    setChanged = true;
  }

  // A new network (or a changed password) must survive a power cut: write it right away.
  if (setChanged) {
    netProfilesStore();
  } else if (pendingTimestamp && (lastPersistMs == 0 || (millis() - lastPersistMs) > NET_PROFILES_PERSIST_MS)) {
    netProfilesStore();
  }
  return true;
}

void netProfilesForget(const char* ssid) {
  if (ssid == nullptr)
    return;
  for (int i = 0; i < NET_PROFILES_MAX; i++) {
    if (profiles[i].valid && strcmp(profiles[i].ssid, ssid) == 0) {
      memset(&profiles[i], 0, sizeof(NetProfile));
      netProfilesStore();
      return;
    }
  }
}

void netProfilesClear() {
  memset(profiles, 0, sizeof(profiles));
  profileSeq = 0;
  netProfilesStore();
}

void netProfilesFlush() {
  if (pendingTimestamp)
    netProfilesStore();
}

#endif // ESP32 || ESP8266
