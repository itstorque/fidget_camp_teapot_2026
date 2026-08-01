// Dare Box — ESP32 firmware
//
// Two buttons:
//   RECORD_BUTTON_PIN — hold to record from an I2S mic (INMP441), release to
//                        upload the clip to the dare-server as a WAV file.
//   PLAY_BUTTON_PIN    — tap to fetch the newest dare from the server and
//                        stream it out over an I2S amp (MAX98357A).
//
// Wiring (defaults below, change the pin #defines to match your board):
//   INMP441 mic:    WS -> I2S_MIC_WS_PIN, SCK -> I2S_MIC_SCK_PIN,
//                    SD -> I2S_MIC_SD_PIN, L/R -> GND, VDD -> 3V3, GND -> GND
//   MAX98357A amp:  LRC -> I2S_SPK_WS_PIN, BCLK -> I2S_SPK_SCK_PIN,
//                    DIN -> I2S_SPK_DOUT_PIN, GAIN -> floating, SD -> floating,
//                    VIN -> 5V, GND -> GND
//   Buttons:        one leg to the pin below, other leg to GND (uses
//                    INPUT_PULLUP, so a press reads LOW).
//
// Required libraries (install via Arduino Library Manager / arduino-cli):
//   - ArduinoJson (>= 6.x)
//   Uses the built-in "WiFi", "HTTPClient" and "driver/i2s" APIs that ship
//   with the ESP32 Arduino core.
//
// Before building: copy config.example.h to config.h and fill in your WiFi
// credentials + the dare-server's base URL.

#include <WiFi.h>
#include <HTTPClient.h>
#include <ArduinoJson.h>
#include "driver/i2s.h"
#include "config.h"

// ---- Pin configuration -----------------------------------------------
#define RECORD_BUTTON_PIN 0
#define PLAY_BUTTON_PIN   4

#define I2S_MIC_PORT    I2S_NUM_0
#define I2S_MIC_WS_PIN  25
#define I2S_MIC_SCK_PIN 26
#define I2S_MIC_SD_PIN  33

#define I2S_SPK_PORT     I2S_NUM_1
#define I2S_SPK_WS_PIN   22
#define I2S_SPK_SCK_PIN  21
#define I2S_SPK_DOUT_PIN 19

// ---- Audio configuration -----------------------------------------------
#define SAMPLE_RATE      16000
#define SAMPLE_BITS      16
#define MAX_RECORD_SECS  15
#define RECORD_BUF_BYTES (SAMPLE_RATE * (SAMPLE_BITS / 8) * MAX_RECORD_SECS)

static uint8_t *recordBuffer = nullptr;

// ---- WAV header helper -----------------------------------------------
struct WavHeader {
  char riff[4] = { 'R', 'I', 'F', 'F' };
  uint32_t chunkSize;
  char wave[4] = { 'W', 'A', 'V', 'E' };
  char fmt[4] = { 'f', 'm', 't', ' ' };
  uint32_t fmtSize = 16;
  uint16_t audioFormat = 1; // PCM
  uint16_t numChannels = 1;
  uint32_t sampleRate = SAMPLE_RATE;
  uint32_t byteRate = SAMPLE_RATE * (SAMPLE_BITS / 8);
  uint16_t blockAlign = SAMPLE_BITS / 8;
  uint16_t bitsPerSample = SAMPLE_BITS;
  char data[4] = { 'd', 'a', 't', 'a' };
  uint32_t dataSize;
};

WavHeader buildWavHeader(uint32_t dataBytes) {
  WavHeader h;
  h.dataSize = dataBytes;
  h.chunkSize = 36 + dataBytes;
  return h;
}

// ---- I2S setup -----------------------------------------------
void setupMicI2S() {
  i2s_config_t config = {
    .mode = (i2s_mode_t)(I2S_MODE_MASTER | I2S_MODE_RX),
    .sample_rate = SAMPLE_RATE,
    .bits_per_sample = I2S_BITS_PER_SAMPLE_16BIT,
    .channel_format = I2S_CHANNEL_FMT_ONLY_LEFT,
    .communication_format = I2S_COMM_FORMAT_STAND_I2S,
    .intr_alloc_flags = ESP_INTR_FLAG_LEVEL1,
    .dma_buf_count = 4,
    .dma_buf_len = 1024,
    .use_apll = false,
  };
  i2s_pin_config_t pins = {
    .bck_io_num = I2S_MIC_SCK_PIN,
    .ws_io_num = I2S_MIC_WS_PIN,
    .data_out_num = I2S_PIN_NO_CHANGE,
    .data_in_num = I2S_MIC_SD_PIN,
  };
  i2s_driver_install(I2S_MIC_PORT, &config, 0, NULL);
  i2s_set_pin(I2S_MIC_PORT, &pins);
}

void setupSpeakerI2S() {
  i2s_config_t config = {
    .mode = (i2s_mode_t)(I2S_MODE_MASTER | I2S_MODE_TX),
    .sample_rate = SAMPLE_RATE,
    .bits_per_sample = I2S_BITS_PER_SAMPLE_16BIT,
    .channel_format = I2S_CHANNEL_FMT_ONLY_LEFT,
    .communication_format = I2S_COMM_FORMAT_STAND_I2S,
    .intr_alloc_flags = ESP_INTR_FLAG_LEVEL1,
    .dma_buf_count = 4,
    .dma_buf_len = 1024,
    .use_apll = false,
  };
  i2s_pin_config_t pins = {
    .bck_io_num = I2S_SPK_SCK_PIN,
    .ws_io_num = I2S_SPK_WS_PIN,
    .data_out_num = I2S_SPK_DOUT_PIN,
    .data_in_num = I2S_PIN_NO_CHANGE,
  };
  i2s_driver_install(I2S_SPK_PORT, &config, 0, NULL);
  i2s_set_pin(I2S_SPK_PORT, &pins);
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

// ---- Recording + upload -----------------------------------------------
void recordAndUpload() {
  Serial.println("Recording... (release button to stop)");
  size_t bytesRecorded = 0;
  size_t bytesRead;

  while (digitalRead(RECORD_BUTTON_PIN) == LOW && bytesRecorded < RECORD_BUF_BYTES) {
    size_t chunk = min((size_t)4096, RECORD_BUF_BYTES - bytesRecorded);
    i2s_read(I2S_MIC_PORT, recordBuffer + bytesRecorded, chunk, &bytesRead, portMAX_DELAY);
    bytesRecorded += bytesRead;
  }

  Serial.printf("Recorded %u bytes, uploading...\n", (unsigned)bytesRecorded);
  if (bytesRecorded == 0) return;

  WavHeader header = buildWavHeader(bytesRecorded);

  HTTPClient http;
  http.begin(String(SERVER_BASE_URL) + "/api/dares");
  http.addHeader("Content-Type", "audio/wav");
  http.addHeader("X-Device-Id", DEVICE_ID);

  // Concatenate header + PCM data into one buffer for the POST body.
  size_t totalSize = sizeof(WavHeader) + bytesRecorded;
  uint8_t *payload = (uint8_t *)malloc(totalSize);
  if (!payload) {
    Serial.println("Not enough memory to build upload payload");
    http.end();
    return;
  }
  memcpy(payload, &header, sizeof(WavHeader));
  memcpy(payload + sizeof(WavHeader), recordBuffer, bytesRecorded);

  int status = http.POST(payload, totalSize);
  Serial.printf("Upload finished, HTTP status %d\n", status);

  free(payload);
  http.end();
}

// ---- Playback -----------------------------------------------
void playLatestDare() {
  HTTPClient listHttp;
  listHttp.begin(String(SERVER_BASE_URL) + "/api/dares");
  int listStatus = listHttp.GET();
  if (listStatus != 200) {
    Serial.printf("Failed to fetch dare list (HTTP %d)\n", listStatus);
    listHttp.end();
    return;
  }

  String body = listHttp.getString();
  listHttp.end();

  DynamicJsonDocument doc(8192);
  DeserializationError err = deserializeJson(doc, body);
  if (err || doc.size() == 0) {
    Serial.println("No dares available to play");
    return;
  }

  long dareId = doc[0]["id"].as<long>();
  Serial.printf("Playing dare #%ld\n", dareId);

  HTTPClient audioHttp;
  audioHttp.begin(String(SERVER_BASE_URL) + "/api/dares/" + String(dareId) + "/audio");
  int audioStatus = audioHttp.GET();
  if (audioStatus != 200) {
    Serial.printf("Failed to fetch audio (HTTP %d)\n", audioStatus);
    audioHttp.end();
    return;
  }

  WiFiClient *stream = audioHttp.getStreamPtr();
  int contentLength = audioHttp.getSize();

  // Skip the 44-byte WAV header; we already know the sample format.
  uint8_t header[44];
  stream->readBytes(header, sizeof(header));
  int remaining = contentLength - sizeof(header);

  uint8_t chunk[1024];
  size_t written;
  while (remaining > 0 && audioHttp.connected()) {
    int toRead = min((int)sizeof(chunk), remaining);
    int n = stream->readBytes(chunk, toRead);
    if (n <= 0) break;
    i2s_write(I2S_SPK_PORT, chunk, n, &written, portMAX_DELAY);
    remaining -= n;
  }

  audioHttp.end();
  Serial.println("Playback finished");
}

// ---- Arduino lifecycle -----------------------------------------------
void setup() {
  Serial.begin(115200);
  pinMode(RECORD_BUTTON_PIN, INPUT_PULLUP);
  pinMode(PLAY_BUTTON_PIN, INPUT_PULLUP);

  recordBuffer = (uint8_t *)malloc(RECORD_BUF_BYTES);
  if (!recordBuffer) {
    Serial.println("Failed to allocate record buffer");
  }

  connectWiFi();
  setupMicI2S();
  setupSpeakerI2S();

  Serial.println("Dare Box ready. Hold RECORD to record, tap PLAY to play the latest dare.");
}

void loop() {
  if (digitalRead(RECORD_BUTTON_PIN) == LOW) {
    recordAndUpload();
    delay(300); // simple debounce
  }

  if (digitalRead(PLAY_BUTTON_PIN) == LOW) {
    playLatestDare();
    delay(300); // simple debounce
  }
}
