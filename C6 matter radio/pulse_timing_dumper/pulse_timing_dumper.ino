/**
 * ESP32-C6 + CC1101 Raw RF Sniffer for Universal Radio Hacker (URH)
 * 
 * Target Hardware: ESP32-C6-WROOM-1
 * Transceiver: CC1101 (SPI)
 * 
 * Pinout Configuration:
 * CC1101 VCC  -> 3.3V
 * CC1101 GND  -> GND
 * CC1101 SCK  -> GPIO 18
 * CC1101 MISO -> GPIO 19
 * CC1101 MOSI -> GPIO 23
 * CC1101 CSN  -> GPIO 20
 * CC1101 GDO0 -> GPIO 2  (Data Output Interrupt)
 */

#include <Arduino.h>
#include <SPI.h>
#include <ELECHOUSE_CC1101_SRC_DRV.h>

// Pin Definitions
constexpr int PIN_CC1101_GDO0 = 2;
constexpr int PIN_SPI_SCK     = 18;
constexpr int PIN_SPI_MISO    = 19;
constexpr int PIN_SPI_MOSI    = 23;
constexpr int PIN_SPI_CSN     = 20;

// Radio Frequency Parameters
constexpr float CARRIER_FREQ_MHZ = 433.92;
constexpr float RX_BANDWIDTH_KHZ = 200.0;

// Buffer & Timing Limits
constexpr size_t MAX_PULSES          = 256;
constexpr unsigned long MIN_PULSE_US = 80;   // Noise filter threshold
constexpr unsigned long SYNC_GAP_US  = 2500; // Gap indicating end of transmission frame

// Interrupt Capture Buffers
volatile bool currentState = false;
volatile unsigned long pulseDurations[MAX_PULSES];
volatile bool pulseStates[MAX_PULSES];
volatile size_t pulseIndex = 0;
volatile unsigned long lastEdgeTime = 0;
volatile bool frameReady = false;

void IRAM_ATTR handleGDO0Interrupt() {
  unsigned long now = micros();
  unsigned long duration = now - lastEdgeTime;
  bool pinLevel = digitalRead(PIN_CC1101_GDO0);

  lastEdgeTime = now;

  // Filter short noise spikes
  if (duration < MIN_PULSE_US) return;

  // Detect end of transmission frame via long gap
  if (duration > SYNC_GAP_US) {
    if (pulseIndex >= 8 && !frameReady) {
      frameReady = true;
    } else if (!frameReady) {
      pulseIndex = 0; // Reset buffer if frame is too short
    }
    return;
  }

  // Record pulse transition into volatile arrays
  if (!frameReady && pulseIndex < MAX_PULSES) {
    pulseDurations[pulseIndex] = duration;
    // Log previous state level before edge change
    pulseStates[pulseIndex] = !pinLevel; 
    pulseIndex++;
  }
}

void printURHFormattedData() {
  size_t count = pulseIndex;
  if (count == 0) return;

  Serial.println(F("\n=============================================="));
  Serial.println(F("--- COPY EVERYTHING BELOW FOR YOUR URH CSV ---"));
  Serial.println(F("=============================================="));

  unsigned long cumulativeUs = 0;

  // Print raw pulse log matching the 3-column format for URH IQ sample importer
  for (size_t i = 0; i < count; i++) {
    cumulativeUs += pulseDurations[i];
    
    // Column 1: State (I channel)
    Serial.print(pulseStates[i] ? 1 : 0);
    Serial.print(F(","));
    
    // Column 2: Dummy Q channel (Always 0 to pass URH IQ checks)
    Serial.print(0);
    Serial.print(F(","));
    
    // Column 3: Cumulative Timestamp (in microseconds)
    Serial.println(cumulativeUs);
  }

  Serial.println(F("=============================================="));
  Serial.println(F("--- END OF URH CAPTURE DATA ---\n"));

  // Reset flag and buffer for next transmission capture
  pulseIndex = 0;
  frameReady = false;
}

void setup() {
  Serial.begin(115200);
  while (!Serial && millis() < 3000) {}

  Serial.println(F("\n[INIT] Starting CC1101 URH Raw Signal Receiver..."));

  // Configure explicit SPI pins for ESP32-C6
  ELECHOUSE_cc1101.setSpiPin(PIN_SPI_SCK, PIN_SPI_MISO, PIN_SPI_MOSI, PIN_SPI_CSN);
  ELECHOUSE_cc1101.Init();

  if (!ELECHOUSE_cc1101.getCC1101()) {
    Serial.println(F("[ERROR] CC1101 hardware not found! Check SPI wiring."));
    while (true) { delay(1000); }
  }
  Serial.println(F("[CC1101] Hardware detected successfully."));

  // Set RF parameters
  ELECHOUSE_cc1101.setMHZ(CARRIER_FREQ_MHZ);
  ELECHOUSE_cc1101.setModulation(2); // ASK/OOK modulation
  ELECHOUSE_cc1101.setRxBW(RX_BANDWIDTH_KHZ);

  // Configure CC1101 registers for asynchronous raw serial output on GDO0
  ELECHOUSE_cc1101.SpiWriteReg(CC1101_IOCFG0, 0x0D);  // GDO0 = Serial Data Output
  ELECHOUSE_cc1101.SpiWriteReg(CC1101_PKTCTRL0, 0x32); // Asynchronous serial mode

  ELECHOUSE_cc1101.SetRx();

  pinMode(PIN_CC1101_GDO0, INPUT);
  attachInterrupt(digitalPinToInterrupt(PIN_CC1101_GDO0), handleGDO0Interrupt, CHANGE);

  Serial.println(F("[STATUS] Listening for RF signals on GPIO 2..."));
}

void loop() {
  // Check if a full transmission frame was captured
  if (frameReady) {
    printURHFormattedData();
  }
}