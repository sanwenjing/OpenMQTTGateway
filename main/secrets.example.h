// Template for local credentials.
//
// Copy this file to main/secrets.h and fill in your own values.
// main/secrets.h is listed in .gitignore and must never be committed.
// Anything defined here wins over the defaults in User_config.h and over
// build_flags in environments.ini.
#pragma once

// ---- MQTT broker ----
#define MQTT_SERVER "your_broker_host"
#define MQTT_PORT "1883"
#define MQTT_USER "your_username"
#define MQTT_PASS "your_password"

// ---- WiFi (optional, normally provisioned at runtime) ----
// #define wifi_ssid "your_ssid"
// #define wifi_password "your_wifi_password"
