// Blinds — ESP32 firmware
//
// Drives a stepper motor (via a step/dir driver, e.g. TB6600/DM542) to open
// and close a set of blinds. The ESP32 runs a small HTTP server with a single
// endpoint:
//
//   POST /blinds   body: "OPEN"   -> rotates the motor forward to open
//   POST /blinds   body: "CLOSED" -> rotates the motor in reverse to close
//
// e.g. curl -X POST -d "OPEN" http://<esp32-ip>/blinds
//
// Wiring (defaults below, change the #defines to match your driver):
//   PUL/STEP -> pulsePin, DIR -> dirPin, GND -> GND, driver powered separately.
//
// Before building: copy config.example.h to config.h and fill in your WiFi
// credentials.

#include <WiFi.h>
#include <WebServer.h>
#include "config.h"

// ---- Pin configuration -----------------------------------------------
const int pulsePin = 14;
const int dirPin = 27;

// Microsteps per revolution (configured on your driver DIP switches)
const int stepsPerRev = 1600;
const int targetTurns = 50;

// Calculate total steps for 50 full turns (80,000 steps)
const long totalSteps = (long)stepsPerRev * targetTurns;

// 5x faster than 2000µs = 400µs high / 400µs low (46.875 RPM)
const int stepDelayMicros = 400;

// Tracks whether the blinds are currently open, so repeated commands
// (e.g. two "OPEN" in a row) are no-ops instead of re-rotating the motor.
enum BlindsState { STATE_UNKNOWN, STATE_OPEN, STATE_CLOSED };
BlindsState blindsState = STATE_UNKNOWN;

WebServer server(80);

void rotate(bool isClockwise, long steps) {
  // Set direction (LOW for initial reverse, HIGH for forward)
  digitalWrite(dirPin, isClockwise ? HIGH : LOW);
  delayMicroseconds(100); // Short pause for driver direction setup time

  for (long i = 0; i < steps; i++) {
    digitalWrite(pulsePin, HIGH);
    delayMicroseconds(stepDelayMicros);
    digitalWrite(pulsePin, LOW);
    delayMicroseconds(stepDelayMicros);
  }
}

void openBlinds() {
  if (blindsState == STATE_OPEN) {
    Serial.println("Blinds already open, ignoring OPEN command");
    return;
  }
  Serial.println("Opening blinds...");
  rotate(true, totalSteps);
  blindsState = STATE_OPEN;
  Serial.println("Blinds open");
}

void closeBlinds() {
  if (blindsState == STATE_CLOSED) {
    Serial.println("Blinds already closed, ignoring CLOSED command");
    return;
  }
  Serial.println("Closing blinds...");
  rotate(false, totalSteps);
  blindsState = STATE_CLOSED;
  Serial.println("Blinds closed");
}

// ---- HTTP handlers -----------------------------------------------
void handleBlinds() {
  String body = server.arg("plain");
  body.trim();
  body.toUpperCase();

  if (body == "OPEN") {
    openBlinds();
    server.send(200, "text/plain", "OPEN");
  } else if (body == "CLOSED") {
    closeBlinds();
    server.send(200, "text/plain", "CLOSED");
  } else {
    server.send(400, "text/plain", "Expected body \"OPEN\" or \"CLOSED\"");
  }
}

void handleNotFound() {
  server.send(404, "text/plain", "Not found");
}

// ---- WiFi -----------------------------------------------
void connectWiFi() {
  WiFi.mode(WIFI_STA);
  WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
  Serial.print("Connecting to WiFi");
  while (WiFi.status() != WL_CONNECTED) {
    delay(300);
    Serial.print(".");
  }
  Serial.println();
  Serial.print("Connected, IP: ");
  Serial.println(WiFi.localIP());
}

// ---- Arduino lifecycle -----------------------------------------------
void setup() {
  Serial.begin(115200);
  pinMode(pulsePin, OUTPUT);
  pinMode(dirPin, OUTPUT);

  connectWiFi();

  server.on("/blinds", HTTP_POST, handleBlinds);
  server.onNotFound(handleNotFound);
  server.begin();

  Serial.println("Blinds server ready. POST \"OPEN\" or \"CLOSED\" to /blinds");
}

void loop() {
  server.handleClient();
}
