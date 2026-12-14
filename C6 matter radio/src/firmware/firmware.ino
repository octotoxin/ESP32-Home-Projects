// Copyright 2025 Espressif Systems (Shanghai) PTE LTD
//
// Licensed under the Apache License, Version 2.0 (the "License");
// you may not use this file except in compliance with the License.
// You may obtain a copy of the License at
//
//     http://www.apache.org/licenses/LICENSE-2.0
//
// Unless required by applicable law or agreed to in writing, software
// distributed under the License is distributed on an "AS IS" BASIS,
// WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
// See the License for the specific language governing permissions and
// limitations under the License.

#include <Arduino.h>
#include <Matter.h>
#include <Preferences.h>
#include <SPI.h>
#include <ELECHOUSE_CC1101_SRC_DRV.h>
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>

#define WIFI_SSID     "your-ssid"
#define WIFI_PASSWORD "your-password"

constexpr int PIN_CC1101_GDO0 = 2;
constexpr int PIN_SPI_SCK = 18;
constexpr int PIN_SPI_MISO = 19;
constexpr int PIN_SPI_MOSI = 23;
constexpr int PIN_SPI_CSN = 20;

constexpr float CARRIER_FREQ_MHZ = 433.92;
constexpr unsigned int SHORT_US = 400;
constexpr unsigned int LONG_US = 800;
constexpr unsigned int FRAME_GAP_US = 10000;
constexpr size_t PACKET_BIT_COUNT = 65;
constexpr size_t TRANSMISSION_COUNT = 10;
constexpr uint32_t RMT_TICK_FREQUENCY_HZ = 1000000;
constexpr size_t SYMBOLS_PER_FRAME = PACKET_BIT_COUNT + 1;
constexpr size_t WAVEFORM_SYMBOL_COUNT = TRANSMISSION_COUNT * SYMBOLS_PER_FRAME;
constexpr UBaseType_t RADIO_QUEUE_LENGTH = 10;

struct Fan {
  const char *name;
  const char *stateKey;
  uint32_t fieldA;
  uint32_t fieldB;
  bool trailingBit;
};

const Fan FANS[] = {
  {"Guest Fan",  "guestLight",  0xCA1C8992UL, 0xB418067FUL, 1},
  {"Kids Fan",   "kidsLight",   0xB76E9B07UL, 0xFE98067FUL, 1},
  {"Master Fan", "masterLight", 0x9683865CUL, 0xF398067FUL, 1},
  {"Spare Fan",  "spareLight",  0xD7883803UL, 0x1498067FUL, 1}
};

constexpr size_t FAN_COUNT = sizeof(FANS) / sizeof(FANS[0]);

MatterOnOffLight fanLights[FAN_COUNT];
Preferences matterPref;
bool lightStates[FAN_COUNT];
bool packetBits[PACKET_BIT_COUNT];
rmt_data_t waveform[WAVEFORM_SYMBOL_COUNT];
QueueHandle_t radioQueue;
bool radioTransmissionActive = false;
uint8_t activeFanIndex = 0;

void appendField(uint32_t value, size_t &position) {
  for (int bit = 31; bit >= 0; bit--) {
    packetBits[position++] = (value & (1UL << bit)) != 0;
  }
}

bool buildPacket(const Fan &fan) {
  size_t position = 0;
  appendField(fan.fieldA, position);
  appendField(fan.fieldB, position);
  packetBits[position] = fan.trailingBit;
  return position + 1 == PACKET_BIT_COUNT;
}

void configureRadioForReceive() {
  pinMode(PIN_CC1101_GDO0, INPUT);
  ELECHOUSE_cc1101.setModulation(2);
  ELECHOUSE_cc1101.setRxBW(200.0);
  ELECHOUSE_cc1101.SetRx();
  ELECHOUSE_cc1101.SpiWriteReg(CC1101_IOCFG0, 0x0D);
  ELECHOUSE_cc1101.SpiWriteReg(CC1101_PKTCTRL0, 0x32);
}

void configureRadioForTransmit() {
  ELECHOUSE_cc1101.SetTx();
  ELECHOUSE_cc1101.SpiWriteReg(CC1101_IOCFG0, 0x2D);
  ELECHOUSE_cc1101.SpiWriteReg(CC1101_PKTCTRL0, 0x32);
  ELECHOUSE_cc1101.setPA(12);
  pinMode(PIN_CC1101_GDO0, OUTPUT);
  digitalWrite(PIN_CC1101_GDO0, LOW);
  delay(15);
}

bool buildWaveform() {
  size_t symbolPosition = 0;
  for (size_t repeat = 0; repeat < TRANSMISSION_COUNT; repeat++) {
    for (size_t bitIndex = 0; bitIndex < PACKET_BIT_COUNT; bitIndex++) {
      bool bit = packetBits[bitIndex];
      rmt_data_t &symbol = waveform[symbolPosition++];
      symbol.level0 = 1;
      symbol.duration0 = bit ? LONG_US : SHORT_US;
      symbol.level1 = 0;
      symbol.duration1 = bit ? SHORT_US : LONG_US;
    }

    rmt_data_t &frameEnd = waveform[symbolPosition++];
    frameEnd.level0 = 1;
    frameEnd.duration0 = SHORT_US;
    frameEnd.level1 = 0;
    frameEnd.duration1 = FRAME_GAP_US;
  }

  return symbolPosition == WAVEFORM_SYMBOL_COUNT;
}

bool startRadioTransmission(uint8_t fanIndex) {
  const Fan &fan = FANS[fanIndex];
  if (!buildPacket(fan)) {
    Serial.println(F("Packet construction failed; nothing transmitted."));
    return false;
  }

  if (!buildWaveform()) {
    Serial.println(F("RMT waveform construction failed; nothing transmitted."));
    return false;
  }

  configureRadioForTransmit();

  if (!rmtInit(PIN_CC1101_GDO0, RMT_TX_MODE, RMT_MEM_NUM_BLOCKS_1, RMT_TICK_FREQUENCY_HZ)) {
    Serial.println(F("RMT initialization failed; nothing transmitted."));
    configureRadioForReceive();
    return false;
  }

  if (!rmtSetEOT(PIN_CC1101_GDO0, LOW)) {
    Serial.println(F("Failed to set RMT end-of-transmission level."));
    rmtDeinit(PIN_CC1101_GDO0);
    configureRadioForReceive();
    return false;
  }

  if (!rmtWriteAsync(PIN_CC1101_GDO0, waveform, RMT_SYMBOLS_OF(waveform))) {
    Serial.println(F("RMT transmission failed."));
    rmtDeinit(PIN_CC1101_GDO0);
    configureRadioForReceive();
    return false;
  }

  activeFanIndex = fanIndex;
  radioTransmissionActive = true;
  Serial.printf("%s light RMT transmission started.\r\n", fan.name);
  return true;
}

void serviceRadioTransmitter() {
  if (radioTransmissionActive && rmtTransmitCompleted(PIN_CC1101_GDO0)) {
    if (!rmtDeinit(PIN_CC1101_GDO0)) {
      Serial.println(F("Failed to release the completed RMT channel."));
    }
    configureRadioForReceive();
    Serial.printf("%s light RMT transmission complete.\r\n", FANS[activeFanIndex].name);
    radioTransmissionActive = false;
  }

  if (!radioTransmissionActive) {
    uint8_t nextFanIndex;
    if (xQueueReceive(radioQueue, &nextFanIndex, 0) == pdPASS) {
      startRadioTransmission(nextFanIndex);
    }
  }
}

bool setFanLight(size_t fanIndex, bool newState) {
  const Fan &fan = FANS[fanIndex];
  Serial.printf("%s light requested %s\r\n", fan.name, newState ? "ON" : "OFF");

  // The fan only accepts a toggle, so transmit only when the requested state
  // differs from the last state commanded through Matter.
  if (lightStates[fanIndex] == newState) {
    return true;
  }

  uint8_t queuedFanIndex = fanIndex;
  if (xQueueSend(radioQueue, &queuedFanIndex, 0) != pdPASS) {
    Serial.printf("Radio command queue full; %s light request was not queued.\r\n", fan.name);
    return false;
  }

  lightStates[fanIndex] = newState;
  if (matterPref.putBool(fan.stateKey, newState) == 0) {
    Serial.printf("Failed to persist the %s light state.\r\n", fan.name);
  }

  Serial.printf("%s light toggle queued for RMT; state is now %s\r\n", fan.name, newState ? "ON" : "OFF");
  return true;
}

void setup() {
  Serial.begin(115200);

#if !CONFIG_ENABLE_CHIPOBLE
  matterConnectWiFi(WIFI_SSID, WIFI_PASSWORD);
#endif

  ELECHOUSE_cc1101.setSpiPin(PIN_SPI_SCK, PIN_SPI_MISO, PIN_SPI_MOSI, PIN_SPI_CSN);
  ELECHOUSE_cc1101.Init();
  if (!ELECHOUSE_cc1101.getCC1101()) {
    Serial.println(F("[ERROR] CC1101 hardware not detected! Check SPI wiring."));
    while (true) delay(1000);
  }

  ELECHOUSE_cc1101.setMHZ(CARRIER_FREQ_MHZ);
  configureRadioForReceive();

  if (!matterPref.begin("MatterPrefs", false)) {
    Serial.println(F("[ERROR] Failed to open Matter preferences."));
    while (true) delay(1000);
  }

  radioQueue = xQueueCreate(RADIO_QUEUE_LENGTH, sizeof(uint8_t));
  if (radioQueue == nullptr) {
    Serial.println(F("[ERROR] Failed to create the radio command queue."));
    while (true) delay(1000);
  }

  for (size_t i = 0; i < FAN_COUNT; i++) {
    lightStates[i] = matterPref.getBool(FANS[i].stateKey, false);
    if (!fanLights[i].begin(lightStates[i])) {
      Serial.printf("[ERROR] Failed to create Matter endpoint for %s.\r\n", FANS[i].name);
      while (true) delay(1000);
    }
    fanLights[i].onChange([i](bool state) {
      return setFanLight(i, state);
    });
    Serial.printf("%s Matter light endpoint created (endpoint %u), initial state: %s\r\n",
                  FANS[i].name, fanLights[i].getEndPointId(), lightStates[i] ? "ON" : "OFF");
  }

  if (!Matter.setDeviceName("Fan Lights")) {
    Serial.println(F("[ERROR] Failed to set Matter node name."));
  }
  Matter.begin();
  matterWaitUntilReady();
}

void loop() {
  serviceRadioTransmitter();
  matterRestartIfNoFabric();
}
