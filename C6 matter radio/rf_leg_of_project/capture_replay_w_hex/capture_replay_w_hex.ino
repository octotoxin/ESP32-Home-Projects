/**
 * ============================================================================
 * ESP32-C6 CC1101 Raw RF Waveform Capture & Replay (Flipper-Zero Style)
 * ============================================================================
 * Target Hardware: ESP32-C6
 * Transceiver: CC1101 (SPI)
 * 
 * Instructions:
 * 1. Upload this sketch.
 * 2. Point your original ceiling fan remote at the CC1101 and press the light button.
 * 3. The Serial Monitor will record the exact microsecond duration array.
 * 4. Type 'replay' in the Serial Monitor to blast back the exact captured waveform.
 * 
 * Hardware Wiring Table:
 * ----------------------------------------------------------------------------
 * CC1101 Pin   | ESP32-C6 Pin
 * ----------------------------------------------------------------------------
 * VCC          | 3.3V
 * GND          | GND
 * SCK          | GPIO 18
 * MISO         | GPIO 19
 * MOSI         | GPIO 23
 * CSN / SS     | GPIO 20
 * GDO0         | GPIO 2  (TX/RX Async Data Input/Output)
 * ----------------------------------------------------------------------------
 */

#include <Arduino.h>
#include <SPI.h>
#include <ELECHOUSE_CC1101_SRC_DRV.h>

// Hardware Pins
constexpr int PIN_CC1101_GDO0 = 2;   // CC1101 GDO0 connected to GPIO 2
constexpr int PIN_SPI_SCK     = 18;  
constexpr int PIN_SPI_MISO    = 19;  
constexpr int PIN_SPI_MOSI    = 23;  
constexpr int PIN_SPI_CSN     = 20;  

// Radio Settings
constexpr float CARRIER_FREQ_MHZ = 433.92;
constexpr size_t MAX_RAW_PULSES  = 256;

// Pulse timing buffers
volatile unsigned long capturedDurations[MAX_RAW_PULSES];
volatile bool capturedStates[MAX_RAW_PULSES]; // HIGH or LOW state for each pulse
volatile size_t capturedCount = 0;
volatile unsigned long lastEdgeTimeUs = 0;
volatile bool burstCaptured = false;
bool hasPrintedCapture = false; // Prevents repeated printing in loop()

void IRAM_ATTR handleGDO0Interrupt() {
  unsigned long now = micros();
  unsigned long duration = now - lastEdgeTimeUs;
  bool currentState = digitalRead(PIN_CC1101_GDO0);

  // Filter tiny noise spikes (< 80 µs)
  if (duration < 80) return;

  lastEdgeTimeUs = now;

  // Auto-reset buffer for a new remote press after > 1.5 seconds of RF silence
  if (duration > 1500000) {
    capturedCount = 0;
    burstCaptured = false;
    hasPrintedCapture = false;
  }

  // Frame delimiter (> 3000 µs space marks end of a burst frame)
  if (duration > 3000) {
    // Require at least 30 pulses (1 full complete frame) before locking
    if (capturedCount >= 30 && !burstCaptured) {
      burstCaptured = true; // Lock buffer for processing & replay
    } else if (!burstCaptured) {
      capturedCount = 0; // Reset partial AGC ramp-up noise
    }
    return;
  }

  // Record pulse polarity and microsecond timing
  if (!burstCaptured && capturedCount < MAX_RAW_PULSES) {
    bool recordedState = !currentState; // State during previous pulse interval
    
    // Ensure initial burst starts on a HIGH pulse mark rather than leading AGC silence
    if (capturedCount == 0 && !recordedState) {
      return; 
    }

    capturedDurations[capturedCount] = duration;
    capturedStates[capturedCount]    = recordedState;
    capturedCount++;
  }
}

void setup() {
  Serial.begin(115200);
  while (!Serial && millis() < 3000) {}

  Serial.println(F("\n=============================================="));
  Serial.println(F(" ESP32-C6 CC1101 Raw RF Capture & Replay Tool "));
  Serial.println(F("=============================================="));

  ELECHOUSE_cc1101.setSpiPin(PIN_SPI_SCK, PIN_SPI_MISO, PIN_SPI_MOSI, PIN_SPI_CSN);
  ELECHOUSE_cc1101.Init();

  if (!ELECHOUSE_cc1101.getCC1101()) {
    Serial.println(F("[ERROR] CC1101 hardware not detected! Check SPI wiring."));
    while (true) { delay(1000); }
  }

  ELECHOUSE_cc1101.setMHZ(CARRIER_FREQ_MHZ);
  ELECHOUSE_cc1101.setModulation(2); // OOK
  ELECHOUSE_cc1101.setRxBW(200.0);
  ELECHOUSE_cc1101.setPA(12); // Max transmit power (+12dBm)

  // Set CC1101 to Async receive mode
  ELECHOUSE_cc1101.SpiWriteReg(CC1101_IOCFG0, 0x0D);  // GDO0 Serial Data Out
  ELECHOUSE_cc1101.SpiWriteReg(CC1101_PKTCTRL0, 0x32); // Async mode
  ELECHOUSE_cc1101.SetRx();

  pinMode(PIN_CC1101_GDO0, INPUT);
  attachInterrupt(digitalPinToInterrupt(PIN_CC1101_GDO0), handleGDO0Interrupt, CHANGE);

  Serial.println(F("[READY] Listening for remote signal... Press button on original remote."));
  Serial.println(F("COMMANDS: 'replay' (broadcast signal) | 'clear' (reset buffer)\n"));
}

/**
 * Analyzes recorded raw microsecond pulses and attempts to convert them
 * into a structured Binary Bitstream and 32-bit Hexadecimal Code.
 */
void decodeCapturedToHex() {
  if (capturedCount < 16) {
    Serial.println(F("[DECODER] Too few pulses to extract hex code."));
    return;
  }

  String binStr = "";
  uint32_t hexVal = 0;
  size_t bitCount = 0;

  // Find start of payload data (skip leading preamble / AGC noise)
  size_t startIdx = 0;
  for (size_t i = 0; i < capturedCount; i++) {
    if (capturedDurations[i] > 1600 && capturedStates[i] == true) {
      startIdx = i + 1; // Start decoding right after preamble sync pulse
      break;
    }
  }

  // Iterate over pulse pairs: HIGH mark followed by LOW space
  for (size_t i = startIdx; i + 1 < capturedCount; i += 2) {
    // Ensure we are comparing a HIGH mark with a LOW space
    if (capturedStates[i] == true && capturedStates[i + 1] == false) {
      unsigned long mark = capturedDurations[i];
      unsigned long space = capturedDurations[i + 1];

      // Mark > Space indicates Binary 1, Mark < Space indicates Binary 0
      bool isBitOne = (mark > space);
      binStr += isBitOne ? '1' : '0';
      hexVal = (hexVal << 1) | (isBitOne ? 1 : 0);
      bitCount++;
    }
  }

  if (bitCount > 0) {
    Serial.println(F("----------------------------------------------"));
    Serial.println(F(" [AUTOMATIC HEX CONVERSION]"));
    Serial.print(F(" Extracted Bits  : ")); Serial.print(bitCount); Serial.println(F(" bits"));
    Serial.print(F(" Binary Stream  : ")); Serial.println(binStr);
    Serial.print(F(" Converted Hex  : 0x")); Serial.println(hexVal, HEX);
    Serial.println(F("----------------------------------------------"));
  }
}

void replayRawWaveform() {
  if (capturedCount == 0) {
    Serial.println(F("[WARNING] No pulse sequence recorded yet! Press original remote first."));
    return;
  }

  // Detach RX interrupt during transmission
  detachInterrupt(digitalPinToInterrupt(PIN_CC1101_GDO0));

  Serial.println(F("=============================================="));
  Serial.print(F(" [REPLAYING RAW WAVEFORM] Pulse Count: "));
  Serial.println(capturedCount);
  Serial.println(F("=============================================="));

  // 1. Put CC1101 into Transmit state
  ELECHOUSE_cc1101.SetTx();

  // 2. CRITICAL OOK POWER FIX: Set PATABLE[0] = 0x00 (0mW OFF) and PATABLE[1] = 0xC6 (+12dBm ON)
  byte paTable[2] = {0x00, 0xC6};
  ELECHOUSE_cc1101.SpiWriteBurstReg(CC1101_PATABLE, paTable, 2);

  // 3. Set FREND0 = 0x11 (Enables index switching between PATABLE[0] and PATABLE[1] based on TX data)
  ELECHOUSE_cc1101.SpiWriteReg(CC1101_FREND0, 0x11);

  // 4. Set MDMCFG2 = 0x30 (Force OOK modulation format and disable Sync word filtering)
  ELECHOUSE_cc1101.SpiWriteReg(CC1101_MDMCFG2, 0x30);

  // 5. Force Async IO settings
  ELECHOUSE_cc1101.SpiWriteReg(CC1101_IOCFG0, 0x2D);   // GDO0 Async Data Input
  ELECHOUSE_cc1101.SpiWriteReg(CC1101_PKTCTRL0, 0x32);  // Async mode

  pinMode(PIN_CC1101_GDO0, OUTPUT);
  digitalWrite(PIN_CC1101_GDO0, LOW);
  delay(15); // Allow RF synthesizer to lock

  // Transmit the exact recorded waveform 10 times in a row for maximum reliability
  for (int repeat = 1; repeat <= 10; repeat++) {
    for (size_t i = 0; i < capturedCount; i++) {
      digitalWrite(PIN_CC1101_GDO0, capturedStates[i] ? HIGH : LOW);
      delayMicroseconds(capturedDurations[i]);
    }
    digitalWrite(PIN_CC1101_GDO0, LOW);
    delayMicroseconds(10000); // 10ms frame gap
  }

  // Re-enable RX mode and interrupt
  pinMode(PIN_CC1101_GDO0, INPUT);
  ELECHOUSE_cc1101.setModulation(2);                   // Re-apply OOK modulation parameters
  ELECHOUSE_cc1101.setRxBW(200.0);                      // Re-apply RX bandwidth
  ELECHOUSE_cc1101.SetRx();                            // Put transceiver back into RX mode
  ELECHOUSE_cc1101.SpiWriteReg(CC1101_IOCFG0, 0x0D);  // Route Serial Data Out to GDO0
  ELECHOUSE_cc1101.SpiWriteReg(CC1101_PKTCTRL0, 0x32); // Force Raw Async OOK mode

  // Unlock capture state so subsequent remote button presses are captured seamlessly
  burstCaptured = false;
  hasPrintedCapture = false;

  // Reset pulse state timing for RX so silence timeout re-arms seamlessly
  lastEdgeTimeUs = micros();
  attachInterrupt(digitalPinToInterrupt(PIN_CC1101_GDO0), handleGDO0Interrupt, CHANGE);

  Serial.println(F("[SUCCESS] Raw waveform transmitted 10x with full OOK modulation depth."));
  Serial.println(F(" -> Receiver re-armed! Press any remote button to capture new code, or type 'replay'.\n"));
}

void loop() {
  // If a clean remote signal was captured
  if (burstCaptured && !hasPrintedCapture) {
    hasPrintedCapture = true;
    size_t totalPulses = capturedCount;

    Serial.println(F("\n=============================================="));
    Serial.print(F(" [CAPTURED RAW SIGNAL] Total Pulses: "));
    Serial.println(totalPulses);
    Serial.println(F(" Sample Pulse Timings (µs):"));
    
    size_t printLimit = (totalPulses < 16) ? totalPulses : 16;
    for (size_t i = 0; i < printLimit; i++) {
      Serial.print(capturedStates[i] ? F(" HIGH: ") : F(" LOW:  "));
      Serial.print(capturedDurations[i]);
      Serial.print(F("µs |"));
      if ((i + 1) % 4 == 0) Serial.println();
    }
    Serial.println();

    // Automatically convert the recorded pulses into a Hex Code
    decodeCapturedToHex();

    Serial.println(F(" -> Waveform locked in memory! Type 'replay' to transmit or 'clear' to reset buffer."));
    Serial.println(F("==============================================\n"));
  }

  // Serial Monitor Command Listener
  if (Serial.available() > 0) {
    String input = Serial.readStringUntil('\n');
    input.trim();

    if (input.equalsIgnoreCase("replay")) {
      replayRawWaveform();
    } else if (input.equalsIgnoreCase("clear")) {
      detachInterrupt(digitalPinToInterrupt(PIN_CC1101_GDO0));
      lastEdgeTimeUs = micros();
      capturedCount = 0;
      burstCaptured = false;
      hasPrintedCapture = false;
      attachInterrupt(digitalPinToInterrupt(PIN_CC1101_GDO0), handleGDO0Interrupt, CHANGE);
      Serial.println(F("[READY] Buffer cleared. Listening for next remote signal..."));
    }
  }
}