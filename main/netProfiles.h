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
#pragma once

#include <Arduino.h>

#ifndef NET_PROFILES_MAX
#  define NET_PROFILES_MAX 3 // number of remembered networks (the oldest one is evicted first)
#endif

#define NET_PROFILE_SSID_LEN 33 // 32 chars + NUL
#define NET_PROFILE_PASS_LEN 65 // 64 chars + NUL

struct NetProfile {
  char ssid[NET_PROFILE_SSID_LEN];
  char pass[NET_PROFILE_PASS_LEN];
  uint32_t lastOk; // millis() based sequence number, used to evict the least recently used entry
  uint8_t valid;
};

// Load the profiles from non volatile storage. Must be called once during setup, before any other call.
void netProfilesBegin();

// Number of valid entries (0 .. NET_PROFILES_MAX)
int netProfilesCount();

// Copy the entry at index into the given buffers. Returns false when the index is empty.
bool netProfilesGet(int index, char* ssid, size_t ssidLen, char* pass, size_t passLen);

// Remember (or refresh) a network. Persisted immediately when the set of networks changes,
// timestamp refreshes are throttled to avoid wearing the flash out.
bool netProfilesRemember(const char* ssid, const char* pass);

// Forget every remembered network (used by the "network reset" button).
void netProfilesClear();

// Drop one network (used when the credentials are known to be wrong).
void netProfilesForget(const char* ssid);

// Force a write if something is pending.
void netProfilesFlush();
