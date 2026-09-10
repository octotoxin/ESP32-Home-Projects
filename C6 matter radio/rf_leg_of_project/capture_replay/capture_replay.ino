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
    capturedDurations[capturedCount] = duration;
    capturedStates[capturedCount]    = !currentState; // Edge triggered after transition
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

  // Configure CC1101 for Async TX
  ELECHOUSE_cc1101.SetTx();
  ELECHOUSE_cc1101.SpiWriteReg(CC1101_IOCFG0, 0x2D);  // GDO0 Async Data Input
  ELECHOUSE_cc1101.SpiWriteReg(CC1101_PKTCTRL0, 0x32); // Async mode
  ELECHOUSE_cc1101.setPA(12);

  pinMode(PIN_CC1101_GDO0, OUTPUT);
  digitalWrite(PIN_CC1101_GDO0, LOW);
  delay(15); // Allow RF synthesizer to lock

  // Transmit the exact recorded waveform 6 times in a row
  for (int repeat = 1; repeat <= 6; repeat++) {
    for (size_t i = 0; i < capturedCount; i++) {
      digitalWrite(PIN_CC1101_GDO0, capturedStates[i] ? HIGH : LOW);
      delayMicroseconds(capturedDurations[i]);
    }
    digitalWrite(PIN_CC1101_GDO0, LOW);
    delayMicroseconds(10000); // 10ms frame gap
  }

  // Re-enable RX mode and interrupt
  pinMode(PIN_CC1101_GDO0, INPUT);
  ELECHOUSE_cc1101.SpiWriteReg(CC1101_IOCFG0, 0x0D);
  ELECHOUSE_cc1101.SetRx();

  burstCaptured = false;
  hasPrintedCapture = false;
  capturedCount = 0;
  attachInterrupt(digitalPinToInterrupt(PIN_CC1101_GDO0), handleGDO0Interrupt, CHANGE);

  Serial.println(F("[SUCCESS] Raw waveform transmitted 6x. Transceiver returned to RX.\n"));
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
    Serial.println(F("\n -> Waveform locked in memory! Type 'replay' to transmit or 'clear' to reset buffer."));
    Serial.println(F("==============================================\n"));
  }

  // Serial Monitor Command Listener
  if (Serial.available() > 0) {
    String input = Serial.readStringUntil('\n');
    input.trim();

    if (input.equalsIgnoreCase("replay")) {
      replayRawWaveform();
    } else if (input.equalsIgnoreCase("clear")) {
      burstCaptured = false;
      hasPrintedCapture = false;
      capturedCount = 0;
      Serial.println(F("[READY] Buffer cleared. Listening for next remote signal..."));
    }
  }
}