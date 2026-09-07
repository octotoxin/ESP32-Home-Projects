/**
 * ============================================================================
 * ESP32-C6 CC1101 433.92 MHz Dual RF Sniffer (RC-Switch + Raw Pulse Engine)
 * ============================================================================
 * 
 * Target Hardware: ESP32-C6
 * Transceiver: CC1101 (SPI connection)
 * 
 * Hardware Wiring Table:
 * ----------------------------------------------------------------------------
 * CC1101 Pin   | ESP32-C6 Pin
 * ----------------------------------------------------------------------------
 * VCC          | 3.3V
 * GND          | GND
 * SCK          | GPIO 18 (PIN_SPI_SCK)
 * MISO         | GPIO 19 (PIN_SPI_MISO)
 * MOSI         | GPIO 23 (PIN_SPI_MOSI)
 * CSN / SS     | GPIO 20 (PIN_SPI_CSN)
 * GDO0         | GPIO 2  (PIN_CC1101_GDO0 - Interrupt Pin)
 * ----------------------------------------------------------------------------
 */

#include <Arduino.h>
#include <SPI.h>
#include <ELECHOUSE_CC1101_SRC_DRV.h>
#include <RCSwitch.h>

// ============================================================================
// UPDATED PIN DEFINITIONS FOR ESP32-C6
// ============================================================================

constexpr int PIN_CC1101_GDO0 = 2;   // GDO0 Interrupt Pin
constexpr int PIN_SPI_SCK     = 18;  // SPI Clock Line
constexpr int PIN_SPI_MISO    = 19;  // Master In Slave Out
constexpr int PIN_SPI_MOSI    = 23;  // Master Out Slave In
constexpr int PIN_SPI_CSN     = 20;  // Chip Select (SS)

// Radio Configuration Constants
constexpr float CARRIER_FREQ_MHZ = 433.92; // Carrier frequency in MHz
constexpr float RX_BANDWIDTH_KHZ = 200.0;  // Wide RX bandwidth for drift
constexpr int MODULATION_FORMAT  = 2;      // 2 = ASK/OOK

// Raw Pulse Capture Buffer Constants
constexpr size_t MAX_PULSES          = 128;
constexpr unsigned long MIN_PULSE_US = 100;    // Filter out short noise spikes
constexpr unsigned long SYNC_GAP_US  = 3000;   // >3ms space signals end/start of frame

RCSwitch mySwitch = RCSwitch();

// Volatile buffer used by hardware interrupt routine
volatile unsigned long pulseDurations[MAX_PULSES];
volatile size_t pulseIndex = 0;
volatile unsigned long lastEdgeTime = 0;
volatile bool frameReady = false;

void IRAM_ATTR handleGDO0Interrupt() {
  unsigned long now = micros();
  unsigned long duration = now - lastEdgeTime;
  lastEdgeTime = now;

  // Filter short noise spikes
  if (duration < MIN_PULSE_US) return;

  // A long gap marks the end of a transmission frame
  if (duration > SYNC_GAP_US) {
    if (pulseIndex >= 12 && !frameReady) {
      frameReady = true;
    } else if (!frameReady) {
      pulseIndex = 0; // Reset buffer for fresh frame
    }
    return;
  }

  // Record pulse duration into ring buffer
  if (!frameReady && pulseIndex < MAX_PULSES) {
    pulseDurations[pulseIndex++] = duration;
  }
}

String formatBinary(unsigned long value, unsigned int length) {
  String binStr = "";
  for (int i = (int)length - 1; i >= 0; i--) {
    binStr += ((value >> i) & 1) ? '1' : '0';
  }
  return binStr;
}

// Fallback processor when RC-Switch does not recognize the custom fan protocol
void processRawPulses() {
  // Snapshot volatile count to a local non-volatile variable
  size_t count = pulseIndex;

  if (count < 12) {
    pulseIndex = 0;
    frameReady = false;
    return;
  }

  // Calculate average duration to threshold short vs long pulses
  unsigned long total = 0;
  for (size_t i = 0; i < count; i++) {
    total += pulseDurations[i];
  }
  unsigned long avgDuration = total / count;

  String binStr = "";
  unsigned long hexValue = 0;

  // Convert timing durations into binary bits based on short/long ratios
  for (size_t i = 0; i < count; i += 2) {
    bool isLong = (pulseDurations[i] > avgDuration);
    binStr += isLong ? '1' : '0';
    hexValue = (hexValue << 1) | (isLong ? 1 : 0);
  }

  Serial.println(F("----------------------------------------------"));
  Serial.println(F(" [RAW RF CAPTURED] Non-Standard Signal Found "));
  Serial.println(F("----------------------------------------------"));
  Serial.print(F(" Decoded Hex    : 0x"));
  Serial.println(hexValue, HEX);
  Serial.print(F(" Binary Stream  : "));
  Serial.println(binStr);
  Serial.print(F(" Captured Pulses: "));
  Serial.println(count);
  Serial.print(F(" Avg Pulse Width: "));
  Serial.print(avgDuration);
  Serial.println(F(" µs"));
  
  // Use explicit limit logic to avoid volatile template type deduction errors in std::min
  size_t printLimit = (count < 16) ? count : 16;
  Serial.print(F(" Pulse Timings  : ["));
  for (size_t i = 0; i < printLimit; i++) {
    Serial.print(pulseDurations[i]);
    if (i < printLimit - 1) Serial.print(F(", "));
  }
  if (count > 16) Serial.print(F("..."));
  Serial.println(F("]"));
  Serial.println(F("----------------------------------------------\n"));

  pulseIndex = 0;
  frameReady = false;
}

void setup() {
  Serial.begin(115200);
  while (!Serial && millis() < 3000) {
    // Wait for native USB serial connection
  }

  Serial.println(F("\n=============================================="));
  Serial.println(F(" ESP32-C6 CC1101 Dual RF Sniffer Started     "));
  Serial.println(F("=============================================="));

  // Set explicit hardware SPI pins for ESP32-C6
  Serial.print(F("[SPI] Setting Pins (SCK:18, MISO:19, MOSI:23, CSN:20)... "));
  ELECHOUSE_cc1101.setSpiPin(PIN_SPI_SCK, PIN_SPI_MISO, PIN_SPI_MOSI, PIN_SPI_CSN);
  Serial.println(F("OK"));

  // Initialize CC1101 transceiver chip
  Serial.print(F("[CC1101] Initializing Transceiver... "));
  ELECHOUSE_cc1101.Init();

  if (ELECHOUSE_cc1101.getCC1101()) {
    Serial.println(F("CC1101 detected successfully!"));
  } else {
    Serial.println(F("FAILED! Check SPI pin connections. Halting."));
    while (true) {
      delay(1000);
    }
  }

  // Configure radio frequency, modulation, and bandwidth
  ELECHOUSE_cc1101.setMHZ(CARRIER_FREQ_MHZ);
  ELECHOUSE_cc1101.setModulation(MODULATION_FORMAT);
  ELECHOUSE_cc1101.setRxBW(RX_BANDWIDTH_KHZ);
  ELECHOUSE_cc1101.SetRx();

  pinMode(PIN_CC1101_GDO0, INPUT);

  // Attach RCSwitch decoder to GPIO 2
  mySwitch.enableReceive(PIN_CC1101_GDO0);

  // Attach Raw Pulse edge interrupt to GPIO 2
  attachInterrupt(digitalPinToInterrupt(PIN_CC1101_GDO0), handleGDO0Interrupt, CHANGE);

  Serial.println(F("[STATUS] Listening on 433.92 MHz with RCSwitch & Raw decoders...\n"));
}

void loop() {
  // 1. Check RCSwitch standard protocol decoder
  if (mySwitch.available()) {
    unsigned long value      = mySwitch.getReceivedValue();
    unsigned int bitLength   = mySwitch.getReceivedBitlength();
    unsigned int protocol    = mySwitch.getReceivedProtocol();
    unsigned int pulseDelay  = mySwitch.getReceivedDelay();

    if (value != 0) {
      Serial.println(F("----------------------------------------------"));
      Serial.print(F(" [RCSWITCH CAPTURED] Standard Signal Received "));
      Serial.println(F("----------------------------------------------"));
      Serial.print(F(" Decimal Code : "));
      Serial.println(value);
      Serial.print(F(" Hex Code     : 0x"));
      Serial.println(String(value, HEX));
      Serial.print(F(" Binary Code  : "));
      Serial.println(formatBinary(value, bitLength));
      Serial.print(F(" Bit Length   : "));
      Serial.print(bitLength);
      Serial.println(F(" bits"));
      Serial.print(F(" Protocol     : Protocol #"));
      Serial.println(protocol);
      Serial.print(F(" Pulse Length : "));
      Serial.print(pulseDelay);
      Serial.println(F(" µs"));
      Serial.println(F("----------------------------------------------\n"));
    }
    mySwitch.resetAvailable();
  }

  // 2. Fallback to Raw Pulse engine if RCSwitch didn't match the protocol
  if (frameReady) {
    processRawPulses();
  }
}