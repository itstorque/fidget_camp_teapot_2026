// config.example.h
// Copy this file to config.h and fill in your own values.
// config.h is gitignored so your WiFi password / server URL stay private.

#pragma once

#define WIFI_SSID       "your-wifi-ssid"
#define WIFI_PASSWORD   "your-wifi-password"

// Base URL of the dare-server, e.g. "http://192.168.1.50:3000"
#define SERVER_BASE_URL "http://192.168.1.50:3000"

// Any string that identifies this particular ESP32 (shown on the website).
#define DEVICE_ID       "esp32-01"
