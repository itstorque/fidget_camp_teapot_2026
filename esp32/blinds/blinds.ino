// Blinds — ESP32 firmware
//
// Drives a stepper motor (via a step/dir driver, e.g. TB6600/DM542) to open
// and close a set of blinds. Rather than hosting its own server, this sketch
// polls the dare-server's /api/blinds endpoint (the same server that runs
// server/src/index.js) and rotates the motor whenever the desired state
// changes:
//
//   POST /api/blinds   body: { "state": "OPEN" }   -> ESP32 opens the blinds
//   POST /api/blinds   body: { "state": "CLOSED" } -> ESP32 closes the blinds
//
// e.g. curl -X POST -H "Content-Type: application/json" \
//        -d '{"state":"OPEN"}' http://<server-host>/api/blinds
//
// Wiring (defaults below, change the #defines to match your driver):
//   PUL/STEP -> pulsePin, DIR -> dirPin, GND -> GND, driver powered separately.
//
// Before building: copy config.example.h to config.h and fill in your WiFi
// credentials + the dare-server's base URL.

#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <HTTPClient.h>
#include <ArduinoJson.h>

#define WIFI_SSID       "<your-wifi-ssid>"
#define WIFI_PASSWORD   "<your-wifi-password>"

// Base URL of the dare-server (same server that runs server/src/index.js),
// e.g. "http://192.168.1.50:3000"
#define SERVER_BASE_URL "<url>"


// How often to poll the server for the latest desired state.
const unsigned long pollIntervalMillis = 2000;
unsigned long lastPollMillis = 0;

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

// Tracks the last state we acted on, so repeated identical states from the
// server (e.g. two "OPEN" polls in a row) are no-ops instead of
// re-rotating the motor.
enum BlindsState { STATE_UNKNOWN, STATE_OPEN, STATE_CLOSED };
BlindsState blindsState = STATE_UNKNOWN;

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

// ---- Server polling -----------------------------------------------
// Fetches the desired state from GET /api/blinds and rotates the motor if
// it differs from what we last acted on.
void pollServerState() {
  String url = String(SERVER_BASE_URL) + "/api/blinds";
  HTTPClient http;
  WiFiClientSecure client; // must outlive http.begin()/GET(), keep it in this scope
  bool began;

  if (url.startsWith("https://")) {
    // Render (and most hosted servers) only serve HTTPS. We skip certificate
    // validation here for simplicity; use a root CA cert if you need to
    // verify the server's identity.
    client.setInsecure();
    began = http.begin(client, url);
  } else {
    began = http.begin(url);
  }

  if (!began) {
    Serial.println("Failed to begin HTTP request");
    return;
  }

  int status = http.GET();
  if (status != 200) {
    Serial.printf("Failed to poll /api/blinds (HTTP %d)\n", status);
    http.end();
    return;
  }

  String body = http.getString();
  http.end();

  StaticJsonDocument<256> doc;
  DeserializationError err = deserializeJson(doc, body);
  if (err) {
    Serial.println("Failed to parse /api/blinds response");
    return;
  }

  const char *desired = doc["state"];
  if (!desired) return; // state is still null/unset on the server

  String desiredState = String(desired);
  desiredState.toUpperCase();

  if (desiredState == "OPEN") {
    openBlinds();
  } else if (desiredState == "CLOSED") {
    closeBlinds();
  }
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

  Serial.println("Blinds ready. Polling " + String(SERVER_BASE_URL) + "/api/blinds");
}

void loop() {
  if (millis() - lastPollMillis >= pollIntervalMillis) {
    lastPollMillis = millis();
    pollServerState();
  }
}
