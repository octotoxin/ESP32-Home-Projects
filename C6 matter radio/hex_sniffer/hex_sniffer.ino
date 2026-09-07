/**
 * ============================================================================
 * ESP32-C6 CC1101 Raw RF & RCSwitch Sniffer (Fixed Preamble & Packet #2 Filter)
 * ============================================================================
 * Target Hardware: ESP32-C6
 * Transceiver: CC1101 (SPI)
 * 
 * Pinout Table:
 * CC1101 Pin   | ESP32-C6 Pin
 * ----------------------------------------------------------------------------
 * VCC          | 3.3V
 * GND          | GND
 * SCK          | GPIO 18
 * MISO         | GPIO 19
 * MOSI         | GPIO 23
 * CSN / SS     | GPIO 20
 * GDO0         | GPIO 2  (Interrupt Data Output)
 * ----------------------------------------------------------------------------
 */

#include <Arduino.h>
#include <SPI.h>
#include <ELECHOUSE_CC1101_SRC_DRV.h>
#include <RCSwitch.h>

// ============================================================================
// PIN DEFINITIONS FOR ESP32-C6
// ============================================================================
constexpr int PIN_CC1101_GDO0 = 2;   // Data output line to ESP32 interrupt
constexpr int PIN_SPI_SCK     = 18;  // SPI Clock
constexpr int PIN_SPI_MISO    = 19;  // Master In Slave Out
constexpr int PIN_SPI_MOSI    = 23;  // Master Out Slave In
constexpr int PIN_SPI_CSN     = 20;  // Chip Select (SS)

// ============================================================================
// RADIO FREQUENCY CONFIGURATION
// ============================================================================
constexpr float CARRIER_FREQ_MHZ = 433.92; // Carrier frequency in MHz
constexpr float RX_BANDWIDTH_KHZ = 200.0;  // Wide RX bandwidth for drift

// Raw Pulse Capture Buffer Constants
constexpr size_t MAX_PULSES          = 128;
constexpr unsigned long MIN_PULSE_US = 80;     // Noise filter cutoff (ignore tiny spikes)
constexpr unsigned long PREAMBLE_CUTOFF_US = 1600; // Pulses longer than this are sync/preambles
constexpr unsigned long SYNC_GAP_US  = 2500;   // Gap denoting end of RF frame

// Burst Window Filtering (Isolates Packet #2, discards #1 AGC lock and #3 tail)
constexpr unsigned long BURST_TIMEOUT_MS = 600; // Reset burst window after 600ms of inactivity
unsigned long lastFrameTime = 0;
int burstFrameCount = 0;

RCSwitch mySwitch = RCSwitch();

volatile unsigned long pulseDurations[MAX_PULSES];
volatile size_t pulseIndex = 0;
volatile unsigned long lastEdgeTime = 0;
volatile bool frameReady = false;
volatile unsigned long totalInterruptsSeen = 0; // Diagnostic counter

void IRAM_ATTR handleGDO0Interrupt() {
  unsigned long now = micros();
  unsigned long duration = now - lastEdgeTime;
  lastEdgeTime = now;

  totalInterruptsSeen++; // Increment diagnostic pulse counter

  // Filter short noise spikes
  if (duration < MIN_PULSE_US) return;

  // Long space marks end of a transmission frame or sync gap
  if (duration > SYNC_GAP_US) {
    if (pulseIndex >= 8 && !frameReady) {
      frameReady = true;
    } else if (!frameReady) {
      pulseIndex = 0; // Reset buffer for fresh pulse capture
    }
    return;
  }

  // Save pulse timing into volatile buffer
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

// Maps captured hex values to user-defined ceiling fan commands
String getCommandName(unsigned long hexValue) {
  switch (hexValue) {
    case 0xEC98067F: return "Toggle Fan Light";
    case 0xEC811FEE: return "Turn On Fan";
    case 0xEC900EFF: return "Increase Fan Speed";
    case 0xEC9016FE: return "Decrease Fan Speed";
    default:         return "Unknown / Unmapped Fan Code";
  }
}

void processValidFrame(unsigned long hexValue, String binStr, size_t count, unsigned long thresholdUs, String source) {
  unsigned long now = millis();

  // If time since last frame exceeds timeout, reset burst count for a new button press
  if (now - lastFrameTime > BURST_TIMEOUT_MS) {
    burstFrameCount = 1; // Packet #1 (Discarded: AGC settling)
    lastFrameTime = now;
    return;
  }

  burstFrameCount++;
  lastFrameTime = now;

  // Process ONLY Packet #2 (the clean middle payload)
  if (burstFrameCount == 2) {
    String cmdName = getCommandName(hexValue);

    Serial.println(F("=============================================="));
    Serial.print(F(" [MATCHED COMMAND] ")); Serial.println(cmdName);
    Serial.println(F("=============================================="));
    Serial.print(F(" Action Name    : ")); Serial.println(cmdName);
    Serial.print(F(" Hex Code       : 0x")); Serial.println(hexValue, HEX);
    if (binStr.length() > 0) {
      Serial.print(F(" Binary Stream  : ")); Serial.println(binStr);
    }
    if (count > 0) {
      Serial.print(F(" Captured Edges : ")); Serial.println(count);
      Serial.print(F(" Bit Threshold  : ")); Serial.print(thresholdUs); Serial.println(F(" µs"));
    }
    Serial.print(F(" Decoder Engine : ")); Serial.println(source);
    Serial.println(F("==============================================\n"));
  }
  // Packets #3 and higher are silently ignored
}

void processRawPulses() {
  size_t count = pulseIndex;

  if (count < 8) {
    pulseIndex = 0;
    frameReady = false;
    return;
  }

  // 1. Locate the exact SYNC Pulse Anchor (> 1600 µs)
  size_t syncIndex = 0;
  bool syncFound = false;

  for (size_t i = 0; i < count; i++) {
    if (pulseDurations[i] >= PREAMBLE_CUTOFF_US) {
      syncIndex = i;
      syncFound = true;
      break;
    }
  }

  // If no clear sync pulse found, default to beginning of payload
  size_t startIndex = syncFound ? (syncIndex + 1) : 0;
  size_t validDataPulses = count - startIndex;

  if (validDataPulses < 16) { // Ensure enough pulses exist for a full 32-bit payload
    pulseIndex = 0;
    frameReady = false;
    return;
  }

  // 2. Decode Bits using PWM Pair Ratio (Mark vs Space)
  String binStr = "";
  unsigned long hexValue = 0;

  // Process pulses in (HIGH mark, LOW space) pairs
  for (size_t i = startIndex; i + 1 < count; i += 2) {
    unsigned long markDuration  = pulseDurations[i];
    unsigned long spaceDuration = pulseDurations[i + 1];

    // If Mark is longer than Space -> Bit 1, otherwise -> Bit 0
    bool isBitOne = (markDuration > spaceDuration);

    binStr += isBitOne ? '1' : '0';
    hexValue = (hexValue << 1) | (isBitOne ? 1 : 0);
  }

  // Filter out startup glitches
  if (hexValue != 0x800 && hexValue != 0x0) {
    processValidFrame(hexValue, binStr, validDataPulses, 0, "Anchored PWM Engine");
  }

  pulseIndex = 0;
  frameReady = false;
}

void setup() {
  Serial.begin(115200);
  while (!Serial && millis() < 3000) {}

  Serial.println(F("\n=============================================="));
  Serial.println(F(" ESP32-C6 CC1101 Asynchronous RF Sniffer Started "));
  Serial.println(F("=============================================="));

  // Initialize explicit hardware SPI pins for ESP32-C6
  ELECHOUSE_cc1101.setSpiPin(PIN_SPI_SCK, PIN_SPI_MISO, PIN_SPI_MOSI, PIN_SPI_CSN);

  // Initialize transceiver chip
  ELECHOUSE_cc1101.Init();

  if (!ELECHOUSE_cc1101.getCC1101()) {
    Serial.println(F("[ERROR] CC1101 not detected! Check SPI wiring. Halting."));
    while (true) { delay(1000); }
  }
  Serial.println(F("[CC1101] Hardware detected successfully."));

  // Set radio frequency, modulation, and bandwidth
  ELECHOUSE_cc1101.setMHZ(CARRIER_FREQ_MHZ);
  ELECHOUSE_cc1101.setModulation(2); // 2 = ASK/OOK
  ELECHOUSE_cc1101.setRxBW(RX_BANDWIDTH_KHZ);

  // CRITICAL CC1101 REGISTER OVERRIDES FOR ASYNC RAW DEMODULATION
  // IOCFG0 (0x02) = 0x0D -> Route Serial Data Output to GDO0
  // PKTCTRL0 (0x08) = 0x32 -> Asynchronous serial mode (no packet header processing)
  ELECHOUSE_cc1101.SpiWriteReg(CC1101_IOCFG0, 0x0D);
  ELECHOUSE_cc1101.SpiWriteReg(CC1101_PKTCTRL0, 0x32);

  // Enter continuous receive mode
  ELECHOUSE_cc1101.SetRx();

  pinMode(PIN_CC1101_GDO0, INPUT);

  // Attach RCSwitch decoder to GPIO 2
  mySwitch.enableReceive(PIN_CC1101_GDO0);

  // Attach raw pulse capture interrupt to GPIO 2
  attachInterrupt(digitalPinToInterrupt(PIN_CC1101_GDO0), handleGDO0Interrupt, CHANGE);

  Serial.print(F("[STATUS] Listening on "));
  Serial.print(CARRIER_FREQ_MHZ);
  Serial.println(F(" MHz in raw Async mode on Pin 2...\n"));
}

void loop() {
  static unsigned long lastDiagTime = 0;

  // Diagnostic log printed every 3 seconds to confirm GPIO 2 hardware interrupts
  if (millis() - lastDiagTime >= 3000) {
    lastDiagTime = millis();
    Serial.print(F("[DIAGNOSTIC] Total Pin 2 Interrupt Edges Seen: "));
    Serial.println(totalInterruptsSeen);
  }

  // 1. Check RCSwitch standard protocol decoder
  if (mySwitch.available()) {
    unsigned long value      = mySwitch.getReceivedValue();
    unsigned int bitLength   = mySwitch.getReceivedBitlength();

    if (value != 0 && value != 0x800) {
      String binStr = formatBinary(value, bitLength);
      processValidFrame(value, binStr, 0, 0, "RCSwitch Engine");
    }
    mySwitch.resetAvailable();
  }

  // 2. Fallback to Raw Pulse Engine (with Preamble Filtering)
  if (frameReady) {
    processRawPulses();
  }
}