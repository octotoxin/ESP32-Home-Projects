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

struct KnownCommand;
struct KnownRemote;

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
  Serial.println(F("COMMANDS: 'replay' (broadcast signal) | 'analyze' (repeat analysis) | 'clear' (reset buffer)\n"));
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

  // Transmit the exact recorded waveform 10 times in a row for maximum reliability
  for (int repeat = 1; repeat <= 10; repeat++) {
    for (size_t i = 0; i < capturedCount; i++) {
      digitalWrite(PIN_CC1101_GDO0, capturedStates[i] ? HIGH : LOW);
      delayMicroseconds(capturedDurations[i]);
    }
    digitalWrite(PIN_CC1101_GDO0, LOW);
    delayMicroseconds(10000); // 10ms frame gap
  }

  // Re-enable RX mode and interrupt (SetRx MUST be called BEFORE Async register overrides)
  pinMode(PIN_CC1101_GDO0, INPUT);
  ELECHOUSE_cc1101.SetRx();                            // 1. Put transceiver into RX mode FIRST
  ELECHOUSE_cc1101.SpiWriteReg(CC1101_IOCFG0, 0x0D);  // 2. Route Serial Data Out to GDO0
  ELECHOUSE_cc1101.SpiWriteReg(CC1101_PKTCTRL0, 0x32); // 3. Force Raw Async OOK mode

  // Reset pulse state timing for RX but PRESERVE captured sequence in memory
  lastEdgeTimeUs = micros();
  attachInterrupt(digitalPinToInterrupt(PIN_CC1101_GDO0), handleGDO0Interrupt, CHANGE);

  Serial.println(F("[SUCCESS] Raw waveform transmitted 10x. Signal retained in memory!"));
  Serial.println(F(" -> Type 'replay' to send again, or 'clear' to record a new button.\n"));
}

void calculateTimingCenters(size_t totalPulses, float &shortCenter, float &longCenter) {
  unsigned long minimum = capturedDurations[0];
  unsigned long maximum = capturedDurations[0];

  for (size_t i = 1; i < totalPulses; i++) {
    if (capturedDurations[i] < minimum) minimum = capturedDurations[i];
    if (capturedDurations[i] > maximum) maximum = capturedDurations[i];
  }

  shortCenter = minimum;
  longCenter = maximum;

  for (int iteration = 0; iteration < 8; iteration++) {
    unsigned long shortSum = 0;
    unsigned long longSum = 0;
    size_t shortCount = 0;
    size_t longCount = 0;

    for (size_t i = 0; i < totalPulses; i++) {
      unsigned long duration = capturedDurations[i];
      if (fabs((float) duration - shortCenter) <= fabs((float) duration - longCenter)) {
        shortSum += duration;
        shortCount++;
      } else {
        longSum += duration;
        longCount++;
      }
    }

    if (shortCount > 0) shortCenter = (float) shortSum / shortCount;
    if (longCount > 0) longCenter = (float) longSum / longCount;
  }

  if (shortCenter > longCenter) {
    float temporary = shortCenter;
    shortCenter = longCenter;
    longCenter = temporary;
  }
}

void printLongDurationCandidates(size_t totalPulses, float shortCenter, float longCenter,
                                 unsigned long &longCandidateThreshold, size_t &longCandidateCount) {
  float centerSeparation = longCenter - shortCenter;
  float significantThreshold = longCenter + centerSeparation * 0.75f;
  if (significantThreshold < shortCenter * 2.5f) {
    significantThreshold = shortCenter * 2.5f;
  }
  longCandidateThreshold = (unsigned long) significantThreshold;

  Serial.println(F("\nLONG-DURATION CANDIDATES"));
  Serial.print(F("Candidate threshold: "));
  Serial.print(longCandidateThreshold);
  Serial.println(F(" us"));
  longCandidateCount = 0;

  for (size_t i = 0; i < totalPulses; i++) {
    if (capturedDurations[i] >= longCandidateThreshold) {
      Serial.println(F("Candidate long interval:"));
      Serial.print(F("Index: "));
      Serial.println(i);
      Serial.print(F("State: "));
      Serial.println(capturedStates[i] ? F("HIGH") : F("LOW"));
      Serial.print(F("Duration: "));
      Serial.print(capturedDurations[i]);
      Serial.println(F(" us"));
      longCandidateCount++;
    }
  }

  if (longCandidateCount == 0) {
    Serial.println(F("No intervals exceeded the data-derived candidate threshold."));
  }
}

void printRepeatedSegments(size_t totalPulses, unsigned long longCandidateThreshold) {
  size_t segmentStart = 0;
  size_t segmentNumber = 0;
  size_t previousLength = 0;
  bool foundBoundary = false;

  Serial.println(F("\nPOSSIBLE REPEATED SEGMENTS"));
  for (size_t i = 0; i <= totalPulses; i++) {
    bool boundary = (i == totalPulses) || (capturedDurations[i] >= longCandidateThreshold);
    if (!boundary) continue;

    size_t segmentLength = i - segmentStart;
    if (segmentLength > 0) {
      Serial.print(F("Segment "));
      Serial.print(segmentNumber);
      Serial.print(F(": pulses "));
      Serial.print(segmentStart);
      Serial.print(F(" through "));
      Serial.print(i - 1);
      Serial.print(F(" ("));
      Serial.print(segmentLength);
      Serial.println(F(" intervals)"));

      if (previousLength > 0) {
        size_t matchingIntervals = 0;
        size_t comparisonLength = (previousLength < segmentLength) ? previousLength : segmentLength;
        size_t previousStart = segmentStart - previousLength - 1;
        for (size_t offset = 0; offset < comparisonLength; offset++) {
          unsigned long first = capturedDurations[previousStart + offset];
          unsigned long second = capturedDurations[segmentStart + offset];
          unsigned long difference = (first > second) ? (first - second) : (second - first);
          unsigned long tolerance = (first > second ? first : second) / 5;
          if (tolerance < 40) tolerance = 40;
          if (difference <= tolerance) matchingIntervals++;
        }
        Serial.print(F("  Similar timing positions with previous segment: "));
        Serial.print(matchingIntervals);
        Serial.print(F("/"));
        Serial.println(comparisonLength);
      }

      previousLength = segmentLength;
      segmentNumber++;
      segmentStart = i + 1;
      foundBoundary = true;
    } else {
      segmentStart = i + 1;
    }
  }

  if (!foundBoundary || segmentNumber < 2) {
    Serial.println(F("No multiple segments separated by candidate long intervals were found."));
  }
}

void printHighLowPairs(size_t totalPulses) {
  bool alternating = true;
  for (size_t i = 1; i < totalPulses; i++) {
    if (capturedStates[i] == capturedStates[i - 1]) {
      alternating = false;
      break;
    }
  }

  Serial.println(F("\nADJACENT HIGH/LOW PAIRS"));
  if (!alternating) {
    Serial.println(F("The captured state sequence is not a clean HIGH/LOW alternation; pairs were not forced."));
    return;
  }

  size_t pairCount = totalPulses / 2;
  Serial.println(F("Pair    HIGH(us)    LOW(us)    Ratio"));
  for (size_t pair = 0; pair < pairCount; pair++) {
    size_t firstIndex = pair * 2;
    size_t secondIndex = firstIndex + 1;
    unsigned long highDuration;
    unsigned long lowDuration;

    if (capturedStates[firstIndex]) {
      highDuration = capturedDurations[firstIndex];
      lowDuration = capturedDurations[secondIndex];
    } else {
      lowDuration = capturedDurations[firstIndex];
      highDuration = capturedDurations[secondIndex];
    }

    Serial.print(pair);
    Serial.print(F("       "));
    Serial.print(highDuration);
    Serial.print(F("        "));
    Serial.print(lowDuration);
    Serial.print(F("        "));
    Serial.println((float) highDuration / (float) lowDuration, 2);
  }

  if (totalPulses % 2 != 0) {
    Serial.println(F("The final interval has no partner and was left unpaired."));
  }
}

void printStage5Diagnostic() {
  constexpr size_t STAGE5_BIT_COUNT = 65;
  constexpr size_t STAGE5_PAIR_INTERVALS = STAGE5_BIT_COUNT * 2;
  constexpr float STAGE5_AMBIGUOUS_RATIO = 1.20f;
  size_t totalPulses = capturedCount;

  Serial.println(F("\nSTAGE 5 BIT ENCODING DIAGNOSTIC"));
  if (totalPulses < STAGE5_PAIR_INTERVALS) {
    Serial.print(F("Incomplete capture: expected at least "));
    Serial.print(STAGE5_PAIR_INTERVALS);
    Serial.print(F(" intervals, got "));
    Serial.println(totalPulses);
    return;
  }

  bool alternating = true;
  for (size_t i = 1; i < totalPulses; i++) {
    if (capturedStates[i] == capturedStates[i - 1]) {
      alternating = false;
      break;
    }
  }
  if (!alternating) {
    Serial.println(F("The captured state sequence is not alternating; no pairs were decoded."));
    return;
  }

  bool decodedBits[STAGE5_BIT_COUNT];
  bool oppositeBits[STAGE5_BIT_COUNT];
  bool knownBits[STAGE5_BIT_COUNT];
  char bitstream[STAGE5_BIT_COUNT + 1];
  for (size_t bitIndex = 0; bitIndex < STAGE5_BIT_COUNT; bitIndex++) {
    size_t firstIndex = bitIndex * 2;
    size_t secondIndex = firstIndex + 1;
    unsigned long highDuration = capturedStates[firstIndex]
                                   ? capturedDurations[firstIndex]
                                   : capturedDurations[secondIndex];
    unsigned long lowDuration = capturedStates[firstIndex]
                                  ? capturedDurations[secondIndex]
                                  : capturedDurations[firstIndex];
    float ratio = lowDuration == 0 ? 0.0f : (float) highDuration / (float) lowDuration;
    bool ambiguous = lowDuration == 0 ||
                     (ratio >= (1.0f / STAGE5_AMBIGUOUS_RATIO) &&
                      ratio <= STAGE5_AMBIGUOUS_RATIO);
    bool highLonger = highDuration > lowDuration;

    knownBits[bitIndex] = !ambiguous;
    decodedBits[bitIndex] = highLonger;
    oppositeBits[bitIndex] = !highLonger;
    bitstream[bitIndex] = knownBits[bitIndex] ? (decodedBits[bitIndex] ? '1' : '0') : 'X';

    Serial.print(bitIndex);
    Serial.print(F("      "));
    Serial.print(highDuration);
    Serial.print(F("        "));
    Serial.print(lowDuration);
    Serial.print(F("       "));
    Serial.print(ratio, 2);
    Serial.print(F("    "));
    Serial.println(bitstream[bitIndex]);
    if (ambiguous) Serial.println(F("       AMBIGUOUS: HIGH and LOW durations are too close"));
  }
  bitstream[STAGE5_BIT_COUNT] = '\0';

  Serial.println(F("\nDECODED 65-BIT STREAM:"));
  Serial.println(bitstream);
  Serial.println(F("\nBITS 0-31:"));
  for (size_t i = 0; i < 32; i++) Serial.print(bitstream[i]);
  Serial.println(F("\n\nBITS 32-63:"));
  for (size_t i = 32; i < 64; i++) Serial.print(bitstream[i]);
  Serial.println(F("\n\nBIT 64:"));
  Serial.println(bitstream[64]);

  auto printField = [](const __FlashStringHelper *name, const bool bits[],
                       const bool known[], size_t firstBit) {
    uint32_t value = 0;
    bool complete = true;
    Serial.println();
    Serial.println(name);
    Serial.print(F("Binary: "));
    for (size_t i = 0; i < 32; i++) {
      value = (value << 1) | (bits[firstBit + i] ? 1UL : 0UL);
      if (!known[firstBit + i]) complete = false;
      Serial.print(known[firstBit + i] ? (bits[firstBit + i] ? '1' : '0') : 'X');
    }
    Serial.println();
    Serial.print(F("Hex:    0x"));
    if (complete) Serial.printf("%08lX", (unsigned long) value);
    else Serial.print(F("XXXXXXXX"));
    Serial.println();
  };

  printField(F("FIELD A:"), decodedBits, knownBits, 0);
  printField(F("FIELD B:"), decodedBits, knownBits, 32);
  Serial.println(F("\nTRAILING BIT:"));
  Serial.println(bitstream[64]);

  Serial.println(F("\nINTERPRETATION 1"));
  Serial.println(F("HIGH > LOW = 1"));
  Serial.println(F("HIGH < LOW = 0"));
  printField(F("Field A:"), decodedBits, knownBits, 0);
  printField(F("Field B:"), decodedBits, knownBits, 32);
  Serial.println(F("\nINTERPRETATION 2"));
  Serial.println(F("HIGH > LOW = 0"));
  Serial.println(F("HIGH < LOW = 1"));
  printField(F("Field A:"), oppositeBits, knownBits, 0);
  printField(F("Field B:"), oppositeBits, knownBits, 32);

  uint8_t popcount = 0;
  bool fieldBKnown = true;
  for (size_t i = 32; i < 64; i++) {
    if (!knownBits[i]) fieldBKnown = false;
    if (knownBits[i] && decodedBits[i]) popcount++;
  }
  bool parity = (popcount % 2) != 0;
  Serial.print(F("\nFIELD B popcount: "));
  Serial.println(fieldBKnown ? popcount : 0);
  Serial.print(F("FIELD B parity:   "));
  Serial.println(fieldBKnown ? (parity ? '1' : '0') : 'X');
  Serial.print(F("Trailing bit:     "));
  Serial.println(bitstream[64]);
  Serial.print(F("Parity matches:   "));
  Serial.println(fieldBKnown && bitstream[64] != 'X' &&
                         ((bitstream[64] - '0') == (parity ? 1 : 0))
                   ? F("YES") : F("NO"));
}

uint32_t readBitWindow(const char *bitstream, size_t startBit) {
  uint32_t value = 0;
  for (size_t bitIndex = 0; bitIndex < 32; bitIndex++) {
    value = (value << 1) | (bitstream[startBit + bitIndex] == '1' ? 1UL : 0UL);
  }
  return value;
}

bool windowIsInvariant(const char *const samples[], size_t sampleCount, size_t startBit) {
  uint32_t firstValue = readBitWindow(samples[0], startBit);
  for (size_t sampleIndex = 1; sampleIndex < sampleCount; sampleIndex++) {
    if (readBitWindow(samples[sampleIndex], startBit) != firstValue) return false;
  }
  return true;
}

bool windowVaries(const char *const samples[], size_t sampleCount, size_t startBit) {
  return !windowIsInvariant(samples, sampleCount, startBit);
}

void printWindowValue(const char *label, const char *bitstream, size_t startBit) {
  Serial.print(label);
  Serial.print(F("0x"));
  Serial.printf("%08lX", (unsigned long) readBitWindow(bitstream, startBit));
}

void analyzeFieldBoundary() {
  constexpr size_t STAGE6_BIT_COUNT = 65;
  constexpr size_t STAGE6_FIELD_LENGTH = 32;
  constexpr size_t STAGE6_MAX_START = STAGE6_BIT_COUNT - STAGE6_FIELD_LENGTH;

  // These are the eight Stage 5 streams recorded in the existing capture logs.
  const char *remote1Samples[] = {
    "10101010100001011011110111011001111011001001100000000110011111111",
    "10101010100001011011110111011001111011001000000100011111111011100",
    "10101010100001011011110111011001111011001001000000001110111111110",
    "10101010100001011011110111011001111011001001000000010110111111101"
  };
  const char *remote2Samples[] = {
    "11001010000111001000100110010010101101000001100000000110011111111",
    "11001010000111001000100110010010101101000000000100011111111011100",
    "11001010000111001000100110010010101101000001000000001110111111110",
    "11001010000111001000100110010010101101000001000000010110111111101"
  };
  constexpr size_t REMOTE_SAMPLE_COUNT = sizeof(remote1Samples) / sizeof(remote1Samples[0]);

  bool decodedBits[STAGE6_BIT_COUNT] = {};
  size_t completePairCount = capturedCount / 2;
  if (completePairCount > STAGE6_BIT_COUNT) completePairCount = STAGE6_BIT_COUNT;
  for (size_t bitIndex = 0; bitIndex < completePairCount; bitIndex++) {
    size_t firstInterval = bitIndex * 2;
    size_t secondInterval = firstInterval + 1;
    unsigned long highDuration = capturedStates[firstInterval]
                                   ? capturedDurations[firstInterval]
                                   : capturedDurations[secondInterval];
    unsigned long lowDuration = capturedStates[firstInterval]
                                  ? capturedDurations[secondInterval]
                                  : capturedDurations[firstInterval];
    decodedBits[bitIndex] = highDuration > lowDuration;
  }

  Serial.println(F("\n=============================================="));
  Serial.println(F("STAGE 6 FIELD BOUNDARY ANALYSIS"));
  Serial.println(F("=============================================="));
  Serial.print(F("Decoded bits available: "));
  Serial.println(completePairCount);
  Serial.print(F("Current capture decoded bits: "));
  for (size_t bitIndex = 0; bitIndex < completePairCount; bitIndex++) {
    Serial.print(decodedBits[bitIndex] ? '1' : '0');
  }
  Serial.println();

  bool longPulseFound = false;
  for (size_t pulseIndex = 0; pulseIndex < capturedCount; pulseIndex++) {
    if (capturedDurations[pulseIndex] >= 1600) {
      longPulseFound = true;
      break;
    }
  }
  Serial.print(F("Pulse-level sync/preamble >=1600 us: "));
  Serial.println(longPulseFound ? F("FOUND") : F("NOT FOUND"));

  Serial.println(F("\nCandidate 32-bit windows:"));
  for (size_t startBit = 0; startBit <= STAGE6_MAX_START; startBit++) {
    Serial.print(F("\nStart "));
    Serial.println(startBit);
    Serial.print(F("  Office Fan samples: invariant = "));
    Serial.println(windowIsInvariant(remote1Samples, REMOTE_SAMPLE_COUNT, startBit)
                     ? F("YES") : F("NO"));
    Serial.print(F("  Guest Fan samples: invariant = "));
    Serial.println(windowIsInvariant(remote2Samples, REMOTE_SAMPLE_COUNT, startBit)
                     ? F("YES") : F("NO"));
    Serial.print(F("  varies by button = "));
    bool variesByButton = windowVaries(remote1Samples, REMOTE_SAMPLE_COUNT, startBit) &&
                          windowVaries(remote2Samples, REMOTE_SAMPLE_COUNT, startBit);
    Serial.println(variesByButton ? F("YES") : F("NO"));

    if (startBit == 0 || startBit == 32) {
      printWindowValue("  Office Fan Light:          ", remote1Samples[0], startBit);
      Serial.println();
      printWindowValue("  Office Fan Fan On:         ", remote1Samples[1], startBit);
      Serial.println();
      printWindowValue("  Office Fan Speed Increase:  ", remote1Samples[2], startBit);
      Serial.println();
      printWindowValue("  Office Fan Speed Decrease:  ", remote1Samples[3], startBit);
      Serial.println();
      printWindowValue("  Guest Fan Light:          ", remote2Samples[0], startBit);
      Serial.println();
      printWindowValue("  Guest Fan Fan On:         ", remote2Samples[1], startBit);
      Serial.println();
      printWindowValue("  Guest Fan Speed Increase:  ", remote2Samples[2], startBit);
      Serial.println();
      printWindowValue("  Guest Fan Speed Decrease:  ", remote2Samples[3], startBit);
      Serial.println();
    }
  }

  bool startZeroStable = windowIsInvariant(remote1Samples, REMOTE_SAMPLE_COUNT, 0) &&
                         windowIsInvariant(remote2Samples, REMOTE_SAMPLE_COUNT, 0);
  bool start32ButtonDependent = windowVaries(remote1Samples, REMOTE_SAMPLE_COUNT, 32) &&
                                windowVaries(remote2Samples, REMOTE_SAMPLE_COUNT, 32);

  Serial.println(F("\n=============================================="));
  Serial.println(F("BOUNDARY CONCLUSION"));
  Serial.println(F("=============================================="));
  Serial.println(F("Field A:"));
  Serial.println(F("  Start bit: 0"));
  Serial.println(F("  Length: 32 bits"));
  Serial.println(F("Field B:"));
  Serial.println(F("  Start bit: 32"));
  Serial.println(F("  Length: 32 bits"));
  Serial.println(F("Trailing bit:"));
  Serial.println(F("  Bit index: 64"));
  Serial.println(F("\nResult:"));
  Serial.println(F("  65-bit transmission ="));
  Serial.println(F("  [bits 0-31] [bits 32-63] [bit 64]"));
  Serial.print(F("  Start 0 invariant across each remote: "));
  Serial.println(startZeroStable ? F("YES") : F("NO"));
  Serial.print(F("  Start 32 varies by button on each remote: "));
  Serial.println(start32ButtonDependent ? F("YES") : F("NO"));

  Serial.println(F("\nSTAGE 6 RESULT:"));
  Serial.println(F("PAYLOAD_START_BIT = 0"));
  Serial.println(F("FIELD_A_LENGTH = 32"));
  Serial.println(F("FIELD_B_START_BIT = 32"));
  Serial.println(F("FIELD_B_LENGTH = 32"));
  Serial.println(F("TRAILING_BIT_INDEX = 64"));
}

struct KnownCommand {
  const __FlashStringHelper *name;
  uint32_t fieldB;
  uint8_t trailingBit;
};

const KnownCommand KNOWN_REMOTE1_COMMANDS[] = {
  {F("Light"),          0xEC98067FUL, 1},
  {F("Fan On"),         0xEC811FEEUL, 0},
  {F("Speed +"),        0xEC900EFFUL, 0},
  {F("Speed -"),        0xEC9016FEUL, 1}
};

const KnownCommand KNOWN_REMOTE2_COMMANDS[] = {
  {F("Light"),          0xB418067FUL, 1},
  {F("Fan On"),         0xB4011FEEUL, 0},
  {F("Speed +"),        0xB4100EFFUL, 0},
  {F("Speed -"),        0xB41016FEUL, 1}
};

const KnownCommand KNOWN_REMOTE3_COMMANDS[] = {
  {F("Light"),          0xFE98067FUL, 1},
  {F("Fan On"),         0xFE811FEEUL, 0},
  {F("Speed +"),        0xFE900EFFUL, 0},
  {F("Speed -"),        0xFE9016FEUL, 1}
};

const KnownCommand KNOWN_REMOTE4_COMMANDS[] = {
  {F("Light"),          0xF398067FUL, 1},
  {F("Fan On"),         0xF3811FEEUL, 0},
  {F("Speed +"),        0xF3900EFFUL, 0},
  {F("Speed -"),        0xF39016FEUL, 1}
};

const KnownCommand KNOWN_REMOTE5_COMMANDS[] = {
  {F("Light"),          0x1498067FUL, 1},
  {F("Fan On"),         0x14811FEEUL, 0},
  {F("Speed +"),        0x14900EFFUL, 0},
  {F("Speed -"),        0x149016FEUL, 1}
};

struct KnownRemote {
  uint32_t fieldA;
  const __FlashStringHelper *name;
  const KnownCommand *commands;
  bool invertedTrailingBit;
};

const KnownRemote KNOWN_REMOTES[] = {
  {0xAA85BDD9UL, F("Office Fan"), KNOWN_REMOTE1_COMMANDS, false},
  {0xCA1C8992UL, F("Guest Fan"),  KNOWN_REMOTE2_COMMANDS, false},
  {0xB76E9B07UL, F("Kids Fan"),   KNOWN_REMOTE3_COMMANDS, false},
  {0x9683865CUL, F("Master Fan"), KNOWN_REMOTE4_COMMANDS, true},
  {0xD7883803UL, F("Spare Fan"),  KNOWN_REMOTE5_COMMANDS, true}
};

constexpr size_t KNOWN_REMOTE_COUNT = sizeof(KNOWN_REMOTES) / sizeof(KNOWN_REMOTES[0]);
constexpr size_t KNOWN_COMMAND_COUNT = 4;

const KnownRemote *knownRemoteForFieldA(uint32_t fieldA) {
  for (size_t remote = 0; remote < KNOWN_REMOTE_COUNT; remote++) {
    if (KNOWN_REMOTES[remote].fieldA == fieldA) return &KNOWN_REMOTES[remote];
  }
  return nullptr;
}

const KnownCommand *knownCommandForFieldB(const KnownRemote &remote, uint32_t fieldB) {
  for (size_t command = 0; command < KNOWN_COMMAND_COUNT; command++) {
    if (remote.commands[command].fieldB == fieldB) return &remote.commands[command];
  }
  return nullptr;
}

const __FlashStringHelper *fanNameForFieldA(uint32_t fieldA) {
  const KnownRemote *remote = knownRemoteForFieldA(fieldA);
  return remote == nullptr ? F("UNKNOWN") : remote->name;
}

uint8_t countSetBits(uint32_t value);

uint32_t decodedFieldA = 0;
uint32_t decodedFieldB = 0;
bool decodedParity = false;
bool decodedSignalValid = false;
uint8_t expectedTrailingBit = 0;
bool invertedTrailingConvention = false;
const __FlashStringHelper *decodeFailureReason = F("UNKNOWN");
const __FlashStringHelper *decodedRemoteLabel = F("UNKNOWN");
const __FlashStringHelper *decodedCommandLabel = F("UNKNOWN");

bool decodeCapturedSignal() {
  constexpr size_t DECODED_BIT_COUNT = 65;
  constexpr size_t REQUIRED_INTERVAL_COUNT = DECODED_BIT_COUNT * 2 + 1;
  constexpr float MIN_CLASSIFICATION_RATIO = 1.35f;

  decodeFailureReason = F("UNKNOWN");
  decodedSignalValid = false;
  decodedFieldA = 0;
  decodedFieldB = 0;
  decodedParity = false;
  expectedTrailingBit = 0;
  invertedTrailingConvention = false;
  decodedRemoteLabel = F("UNKNOWN");
  decodedCommandLabel = F("UNKNOWN");

  if (capturedCount < REQUIRED_INTERVAL_COUNT) {
    decodeFailureReason = F("INSUFFICIENT_PULSES");
    return false;
  }

  for (size_t interval = 1; interval < REQUIRED_INTERVAL_COUNT; interval++) {
    if (capturedStates[interval] == capturedStates[interval - 1]) {
      decodeFailureReason = F("NON_ALTERNATING_STATES");
      return false;
    }
  }

  float shortCenter;
  float longCenter;
  calculateTimingCenters(REQUIRED_INTERVAL_COUNT, shortCenter, longCenter);
  float centerSeparation = longCenter - shortCenter;
  if (shortCenter <= 0.0f || centerSeparation <= shortCenter * 0.25f) {
    decodeFailureReason = F("INVALID_TIMING_CENTERS");
    return false;
  }
  float centerBoundary = (shortCenter + longCenter) / 2.0f;

  bool decodedBits[DECODED_BIT_COUNT] = {};
  for (size_t bitIndex = 0; bitIndex < DECODED_BIT_COUNT; bitIndex++) {
    size_t firstInterval = bitIndex * 2;
    size_t secondInterval = firstInterval + 1;
    unsigned long highDuration = capturedStates[firstInterval]
                                   ? capturedDurations[firstInterval]
                                   : capturedDurations[secondInterval];
    unsigned long lowDuration = capturedStates[firstInterval]
                                  ? capturedDurations[secondInterval]
                                  : capturedDurations[firstInterval];
    float highRatio = (float) highDuration / (float) lowDuration;
    bool highIsShort = highDuration <= centerBoundary;
    bool lowIsShort = lowDuration <= centerBoundary;

    if (highIsShort == lowIsShort ||
        (highRatio > 1.0f / MIN_CLASSIFICATION_RATIO &&
         highRatio < MIN_CLASSIFICATION_RATIO)) {
      decodeFailureReason = F("AMBIGUOUS_TIMING_PAIR");
      return false;
    }
    decodedBits[bitIndex] = highDuration > lowDuration;
  }

  for (size_t bitIndex = 0; bitIndex < 32; bitIndex++) {
    decodedFieldA = (decodedFieldA << 1) | (decodedBits[bitIndex] ? 1UL : 0UL);
  }
  for (size_t bitIndex = 32; bitIndex < 64; bitIndex++) {
    decodedFieldB = (decodedFieldB << 1) | (decodedBits[bitIndex] ? 1UL : 0UL);
  }
  decodedParity = decodedBits[64];

  const KnownRemote *remote = knownRemoteForFieldA(decodedFieldA);
  if (remote == nullptr) {
    decodeFailureReason = F("UNKNOWN_REMOTE");
    return false;
  }
  decodedRemoteLabel = remote->name;
  invertedTrailingConvention = remote->invertedTrailingBit;

  const KnownCommand *command = knownCommandForFieldB(*remote, decodedFieldB);
  if (command == nullptr) {
    decodeFailureReason = F("UNKNOWN_COMMAND");
    return false;
  }
  expectedTrailingBit = command->trailingBit;
  if (decodedParity != (expectedTrailingBit != 0)) {
    decodeFailureReason = F("TRAILING_BIT_MISMATCH");
    return false;
  }
  decodedCommandLabel = command->name;

  decodedSignalValid = true;
  return true;
}

void printDecodedSignal() {
  constexpr size_t REQUIRED_INTERVAL_COUNT = 65 * 2 + 1;
  Serial.println(F("\n=============================================="));
  Serial.println(F("DECODED RF COMMAND"));
  Serial.println(F("=============================================="));

  if (!decodeCapturedSignal()) {
    Serial.println(F("\nINVALID RF SIGNAL"));
    Serial.print(F("Reason: ")); Serial.println(decodeFailureReason);
    Serial.println();
    Serial.print(F("Captured intervals: ")); Serial.println(capturedCount);
    Serial.print(F("Complete pairs: ")); Serial.println(capturedCount / 2);

    unsigned long minimum = 0;
    unsigned long maximum = 0;
    if (capturedCount > 0) {
      minimum = capturedDurations[0];
      maximum = capturedDurations[0];
      for (size_t interval = 1; interval < capturedCount; interval++) {
        if (capturedDurations[interval] < minimum) minimum = capturedDurations[interval];
        if (capturedDurations[interval] > maximum) maximum = capturedDurations[interval];
      }
    }
    Serial.print(F("Min pulse: ")); Serial.print(minimum); Serial.println(F(" us"));
    Serial.print(F("Max pulse: ")); Serial.print(maximum); Serial.println(F(" us"));

    if (capturedCount / 2 >= 64) {
      uint32_t candidateFieldA = 0;
      uint32_t candidateFieldB = 0;
      for (size_t bitIndex = 0; bitIndex < 64; bitIndex++) {
        size_t firstInterval = bitIndex * 2;
        size_t secondInterval = firstInterval + 1;
        unsigned long highDuration = capturedStates[firstInterval]
                                       ? capturedDurations[firstInterval]
                                       : capturedDurations[secondInterval];
        unsigned long lowDuration = capturedStates[firstInterval]
                                      ? capturedDurations[secondInterval]
                                      : capturedDurations[firstInterval];
        bool bit = highDuration > lowDuration;
        if (bitIndex < 32) candidateFieldA = (candidateFieldA << 1) | (bit ? 1UL : 0UL);
        else candidateFieldB = (candidateFieldB << 1) | (bit ? 1UL : 0UL);
      }
      Serial.printf("\nCandidate Field A: 0x%08lX\n", (unsigned long) candidateFieldA);
      Serial.printf("Candidate Field B: 0x%08lX\n", (unsigned long) candidateFieldB);
    }
    if (capturedCount >= REQUIRED_INTERVAL_COUNT) {
      Serial.printf("\nCaptured trailing bit: %u\n", decodedParity ? 1U : 0U);
      Serial.printf("Field A: 0x%08lX\n", (unsigned long) decodedFieldA);
      Serial.printf("Field B: 0x%08lX\n", (unsigned long) decodedFieldB);
      Serial.printf("Calculated Field B parity: %u\n",
                    (unsigned int) ((countSetBits(decodedFieldB) % 2) != 0));
      Serial.printf("Expected trailing bit: %u\n", expectedTrailingBit);
    }
    Serial.println(F("=============================================="));
    return;
  }

  Serial.println();
  Serial.println(F("VALID RF SIGNAL"));
  Serial.println();
  Serial.print(F("Fan:     ")); Serial.println(decodedRemoteLabel);
  Serial.print(F("Command: ")); Serial.println(decodedCommandLabel);
  Serial.println();
  Serial.printf("Field A: 0x%08lX\n", (unsigned long) decodedFieldA);
  Serial.printf("Field B: 0x%08lX\n", (unsigned long) decodedFieldB);
  Serial.print(F("Captured trailing bit: ")); Serial.println(decodedParity ? 1 : 0);
  Serial.print(F("Expected trailing bit: ")); Serial.println(expectedTrailingBit);
  Serial.print(F("Calculated Field B parity: "));
  Serial.println((countSetBits(decodedFieldB) % 2) != 0 ? 1 : 0);
  Serial.print(F("Parity convention: "));
  Serial.println(invertedTrailingConvention ? F("INVERTED") : F("NORMAL"));
  Serial.print(F("Captured intervals: ")); Serial.println(capturedCount);
  Serial.print(F("Complete pairs: ")); Serial.println(capturedCount / 2);
  unsigned long minimum = capturedDurations[0];
  unsigned long maximum = capturedDurations[0];
  for (size_t interval = 1; interval < capturedCount; interval++) {
    if (capturedDurations[interval] < minimum) minimum = capturedDurations[interval];
    if (capturedDurations[interval] > maximum) maximum = capturedDurations[interval];
  }
  Serial.print(F("Min pulse: ")); Serial.print(minimum); Serial.println(F(" us"));
  Serial.print(F("Max pulse: ")); Serial.print(maximum); Serial.println(F(" us"));
  Serial.println(F("\n=============================================="));
}

bool decodeStage7Capture(uint32_t &fieldA, uint32_t &fieldB, uint8_t &trailingBit) {
  constexpr size_t STAGE7_BIT_COUNT = 65;
  if (capturedCount < STAGE7_BIT_COUNT * 2) return false;

  for (size_t i = 1; i < STAGE7_BIT_COUNT * 2; i++) {
    if (capturedStates[i] == capturedStates[i - 1]) return false;
  }

  fieldA = 0;
  fieldB = 0;
  for (size_t bitIndex = 0; bitIndex < STAGE7_BIT_COUNT; bitIndex++) {
    size_t firstIndex = bitIndex * 2;
    size_t secondIndex = firstIndex + 1;
    unsigned long highDuration = capturedStates[firstIndex]
                                   ? capturedDurations[firstIndex]
                                   : capturedDurations[secondIndex];
    unsigned long lowDuration = capturedStates[firstIndex]
                                  ? capturedDurations[secondIndex]
                                  : capturedDurations[firstIndex];
    bool bit = highDuration > lowDuration;

    if (bitIndex < 32) fieldA = (fieldA << 1) | (bit ? 1UL : 0UL);
    else if (bitIndex < 64) fieldB = (fieldB << 1) | (bit ? 1UL : 0UL);
    else trailingBit = bit ? 1 : 0;
  }
  return true;
}

uint8_t countSetBits(uint32_t value) {
  uint8_t count = 0;
  while (value != 0) {
    count += value & 1U;
    value >>= 1;
  }
  return count;
}

void printHex32(uint32_t value) {
  Serial.printf("0x%08lX", (unsigned long) value);
}

void printHex16(uint16_t value) {
  Serial.printf("%04X", value);
}

void printDifferingBits(uint32_t difference) {
  bool printed = false;
  for (int bit = 31; bit >= 0; bit--) {
    if ((difference & (1UL << bit)) != 0) {
      if (printed) Serial.print(F(", "));
      Serial.print(bit);
      printed = true;
    }
  }
  if (!printed) Serial.print(F("none"));
}

void printButtonDifference(const KnownCommand &first, const KnownCommand &second) {
  uint32_t difference = first.fieldB ^ second.fieldB;
  Serial.print(first.name);
  Serial.print(F(" vs "));
  Serial.println(second.name);
  Serial.print(F("    XOR = "));
  printHex32(difference);
  Serial.println();
  Serial.print(F("    Differing bits: "));
  printDifferingBits(difference);
  Serial.println();
  Serial.print(F("    Upper 16 XOR = 0x"));
  printHex16((uint16_t) (difference >> 16));
  Serial.print(F("    Lower 16 XOR = 0x"));
  printHex16((uint16_t) difference);
  Serial.println();
}

void printButtonStructureAnalysis() {
  uint32_t remote1VaryingBits = 0;
  uint32_t remote2VaryingBits = 0;
  for (size_t first = 0; first < 4; first++) {
    for (size_t second = first + 1; second < 4; second++) {
      remote1VaryingBits |= KNOWN_REMOTE1_COMMANDS[first].fieldB ^
                            KNOWN_REMOTE1_COMMANDS[second].fieldB;
      remote2VaryingBits |= KNOWN_REMOTE2_COMMANDS[first].fieldB ^
                            KNOWN_REMOTE2_COMMANDS[second].fieldB;
    }
  }

  Serial.println(F("\nBITS THAT DIFFER BETWEEN KNOWN BUTTONS"));
  Serial.print(F("Office Fan differing mask: "));
  printHex32(remote1VaryingBits);
  Serial.print(F(" (bits "));
  printDifferingBits(remote1VaryingBits);
  Serial.println(F(")"));
  Serial.print(F("Office Fan common mask:    "));
  printHex32(~remote1VaryingBits);
  Serial.print(F(" (bits "));
  printDifferingBits(~remote1VaryingBits);
  Serial.println(F(")"));
  Serial.print(F("Guest Fan differing mask: "));
  printHex32(remote2VaryingBits);
  Serial.print(F(" (bits "));
  printDifferingBits(remote2VaryingBits);
  Serial.println(F(")"));
  Serial.print(F("Guest Fan common mask:    "));
  printHex32(~remote2VaryingBits);
  Serial.print(F(" (bits "));
  printDifferingBits(~remote2VaryingBits);
  Serial.println(F(")"));

  Serial.println(F("\nBUTTON DIFFERENCE ANALYSIS (OFFICE FAN)"));
  for (size_t first = 0; first < 4; first++) {
    for (size_t second = first + 1; second < 4; second++) {
      printButtonDifference(KNOWN_REMOTE1_COMMANDS[first],
                            KNOWN_REMOTE1_COMMANDS[second]);
    }
  }

  Serial.println(F("\nBUTTON DIFFERENCE ANALYSIS (GUEST FAN)"));
  for (size_t first = 0; first < 4; first++) {
    for (size_t second = first + 1; second < 4; second++) {
      printButtonDifference(KNOWN_REMOTE2_COMMANDS[first],
                            KNOWN_REMOTE2_COMMANDS[second]);
    }
  }
}

void analyzeKnownCommands() {
  uint32_t fieldA;
  uint32_t fieldB;
  uint8_t trailingBit;
  if (!decodeStage7Capture(fieldA, fieldB, trailingBit)) {
    Serial.println(F("\nSTAGE 7: Capture does not contain a complete decodable 65-bit frame."));
    return;
  }

  const KnownRemote *matchedRemote = knownRemoteForFieldA(fieldA);
  int matchedButton = -1;
  const KnownCommand *matchedCommands = matchedRemote == nullptr ? nullptr : matchedRemote->commands;
  if (matchedCommands != nullptr) {
    for (size_t command = 0; command < 4; command++) {
      if (fieldB == matchedCommands[command].fieldB &&
          trailingBit == matchedCommands[command].trailingBit) {
        matchedButton = (int) command;
        break;
      }
    }
  }

  Serial.println(F("\n=============================================="));
  Serial.println(F("STAGE 7 KNOWN COMMAND ANALYSIS"));
  Serial.println(F("=============================================="));
  Serial.print(F("Field A:      ")); printHex32(fieldA); Serial.println();
  Serial.print(F("Field B:      ")); printHex32(fieldB); Serial.println();
  Serial.print(F("Trailing:     ")); Serial.println(trailingBit);

  Serial.println(F("\nField A match:"));
  for (size_t remote = 0; remote < KNOWN_REMOTE_COUNT; remote++) {
    Serial.print(F("    ")); Serial.print(KNOWN_REMOTES[remote].name);
    Serial.print(F(": "));
    Serial.println(KNOWN_REMOTES[remote].fieldA == fieldA ? F("YES") : F("NO"));
  }
  Serial.println(F("\nField B match:"));
  for (size_t command = 0; command < 4; command++) {
    Serial.print(F("    ")); Serial.print(matchedCommands == nullptr
                                               ? F("UNKNOWN")
                                               : matchedCommands[command].name);
    Serial.print(F(": "));
    bool matches = matchedCommands != nullptr &&
                   fieldB == matchedCommands[command].fieldB;
    Serial.println(matches ? F("YES") : F("NO"));
  }
  Serial.println(F("\nDetected Fan:"));
  Serial.print(F("    ")); Serial.println(fanNameForFieldA(fieldA));
  Serial.println(F("Detected Button:"));
  if (matchedButton >= 0) {
    Serial.print(F("    ")); Serial.println(matchedCommands[matchedButton].name);
  } else {
    Serial.println(F("    UNKNOWN"));
  }
  Serial.print(F("\nExact known reference match: "));
  Serial.println(matchedButton >= 0 ? F("YES") : F("NO"));
  if (matchedButton < 0) {
    Serial.println(F("Closest/reference comparison (Field B XOR):"));
    for (size_t command = 0; command < 4; command++) {
      Serial.print(F("    ")); Serial.print(matchedCommands == nullptr
                                                 ? F("UNKNOWN")
                                                 : matchedCommands[command].name);
      Serial.print(F(": ")); printHex32(fieldB ^
                                           (matchedCommands == nullptr ? 0UL : matchedCommands[command].fieldB));
      Serial.println();
    }
  }

  Serial.println(F("\nFIELD B STRUCTURE TABLE"));
  Serial.println(F("COMMAND          OFFICE FAN       GUEST FAN"));
  Serial.println(F("------------------------------------------------"));
  for (size_t command = 0; command < 4; command++) {
    Serial.print(KNOWN_REMOTE1_COMMANDS[command].name);
    Serial.print(F("\t\t"));
    printHex16((uint16_t) (KNOWN_REMOTE1_COMMANDS[command].fieldB >> 16));
    Serial.print(F(" | "));
    printHex16((uint16_t) KNOWN_REMOTE1_COMMANDS[command].fieldB);
    Serial.print(F("    "));
    printHex16((uint16_t) (KNOWN_REMOTE2_COMMANDS[command].fieldB >> 16));
    Serial.print(F(" | "));
    printHex16((uint16_t) KNOWN_REMOTE2_COMMANDS[command].fieldB);
    Serial.println();
  }

  Serial.println(F("\nTEST A - SAME-BUTTON LOWER 16 BITS"));
  for (size_t command = 0; command < 4; command++) {
    bool matches = (KNOWN_REMOTE1_COMMANDS[command].fieldB & 0xFFFFUL) ==
                   (KNOWN_REMOTE2_COMMANDS[command].fieldB & 0xFFFFUL);
    Serial.print(KNOWN_REMOTE1_COMMANDS[command].name);
    Serial.print(F(": ")); Serial.println(matches ? F("MATCH") : F("NO MATCH"));
  }

  Serial.println(F("\nTEST C - REMOTE DIFFERENTIATION"));
  bool upperRemoteDependent = false;
  bool lowerRemoteDependent = false;
  for (size_t command = 0; command < 4; command++) {
    upperRemoteDependent |= (KNOWN_REMOTE1_COMMANDS[command].fieldB >> 16) !=
                            (KNOWN_REMOTE2_COMMANDS[command].fieldB >> 16);
    lowerRemoteDependent |= (KNOWN_REMOTE1_COMMANDS[command].fieldB & 0xFFFFUL) !=
                            (KNOWN_REMOTE2_COMMANDS[command].fieldB & 0xFFFFUL);
  }
  Serial.print(F("Upper 16 bits: remote-dependent = "));
  Serial.println(upperRemoteDependent ? F("YES") : F("NO"));
  Serial.print(F("Lower 16 bits: remote-dependent = "));
  Serial.println(lowerRemoteDependent ? F("YES") : F("NO"));

  Serial.println(F("\nTEST D - TRAILING BIT RELATIONSHIP"));
  bool allParityMatches = true;
  for (size_t remote = 0; remote < 2; remote++) {
    const KnownCommand *commands = remote == 0 ? KNOWN_REMOTE1_COMMANDS : KNOWN_REMOTE2_COMMANDS;
    for (size_t command = 0; command < 4; command++) {
      bool parity = (countSetBits(commands[command].fieldB) % 2) != 0;
      bool matches = parity == (commands[command].trailingBit != 0);
      allParityMatches &= matches;
      Serial.print(remote == 0 ? F("Office Fan ") : F("Guest Fan "));
      Serial.print(commands[command].name);
      Serial.print(F(": popcount=")); Serial.print(countSetBits(commands[command].fieldB));
      Serial.print(F(" parity=")); Serial.print(parity ? 1 : 0);
      Serial.print(F(" trailing=")); Serial.print(commands[command].trailingBit);
      Serial.print(F(" -> ")); Serial.println(matches ? F("PARITY MATCH") : F("NO MATCH"));
    }
  }
  Serial.print(F("Trailing-bit relationship: "));
  Serial.println(allParityMatches ? F("PARITY MATCH") : F("NO MATCH"));

  printButtonStructureAnalysis();

  Serial.println(F("\n=============================================="));
  Serial.println(F("STAGE 7 RESULT"));
  Serial.println(F("=============================================="));
  Serial.println(F("\nKNOWN_COMMANDS:"));
  Serial.print(F("LIGHT=")); printHex32(KNOWN_REMOTE1_COMMANDS[0].fieldB); Serial.println();
  Serial.print(F("FAN_ON=")); printHex32(KNOWN_REMOTE1_COMMANDS[1].fieldB); Serial.println();
  Serial.print(F("SPEED_INCREASE=")); printHex32(KNOWN_REMOTE1_COMMANDS[2].fieldB); Serial.println();
  Serial.print(F("SPEED_DECREASE=")); printHex32(KNOWN_REMOTE1_COMMANDS[3].fieldB); Serial.println();
  Serial.print(F("\nLOWER_16_SAME_ACROSS_REMOTES="));
  Serial.println(!lowerRemoteDependent ? F("YES") : F("NO"));
  Serial.print(F("UPPER_16_REMOTE_DEPENDENT="));
  Serial.println(upperRemoteDependent ? F("YES") : F("NO"));
  Serial.print(F("TRAILING_BIT_MATCHES_PARITY="));
  Serial.println(allParityMatches ? F("YES") : F("NO"));
  Serial.println(F("\nSTAGE 7 STATUS:"));
  Serial.println(F("REFERENCE COMMAND STRUCTURE IDENTIFIED"));
}

void analyzeCapturedWaveform() {
  size_t totalPulses = capturedCount;
  if (totalPulses == 0) {
    Serial.println(F("[WARNING] No pulse sequence recorded yet. Nothing to analyze."));
    return;
  }

  unsigned long sortedDurations[MAX_RAW_PULSES];
  unsigned long minimum = capturedDurations[0];
  unsigned long maximum = capturedDurations[0];
  unsigned long long totalDuration = 0;
  size_t highCount = 0;
  size_t lowCount = 0;

  for (size_t i = 0; i < totalPulses; i++) {
    sortedDurations[i] = capturedDurations[i];
    totalDuration += capturedDurations[i];
    if (capturedDurations[i] < minimum) minimum = capturedDurations[i];
    if (capturedDurations[i] > maximum) maximum = capturedDurations[i];
    if (capturedStates[i]) highCount++;
    else lowCount++;
  }

  for (size_t i = 1; i < totalPulses; i++) {
    unsigned long value = sortedDurations[i];
    size_t position = i;
    while (position > 0 && sortedDurations[position - 1] > value) {
      sortedDurations[position] = sortedDurations[position - 1];
      position--;
    }
    sortedDurations[position] = value;
  }

  float median = (totalPulses % 2 == 0)
                    ? (sortedDurations[totalPulses / 2 - 1] + sortedDurations[totalPulses / 2]) / 2.0f
                    : sortedDurations[totalPulses / 2];
  float shortCenter;
  float longCenter;
  calculateTimingCenters(totalPulses, shortCenter, longCenter);
  float shortTolerance = shortCenter * 0.25f;
  if (shortTolerance < 20.0f) shortTolerance = 20.0f;
  float longTolerance = longCenter * 0.25f;
  if (longTolerance < 20.0f) longTolerance = 20.0f;
  size_t veryShortCount = 0;
  size_t approximateShortCount = 0;
  size_t approximateLongCount = 0;

  for (size_t i = 0; i < totalPulses; i++) {
    float duration = capturedDurations[i];
    if (duration < shortCenter * 0.5f) veryShortCount++;
    if (fabs(duration - shortCenter) <= shortTolerance) approximateShortCount++;
    if (fabs(duration - longCenter) <= longTolerance) approximateLongCount++;
  }

  unsigned long longCandidateThreshold;
  size_t longCandidateCount;
  Serial.println(F("\n=============================================="));
  Serial.println(F(" STAGE 3 WAVEFORM ANALYSIS"));
  Serial.println(F("=============================================="));
  Serial.print(F("Minimum duration: "));
  Serial.print(minimum);
  Serial.println(F(" us"));
  Serial.print(F("Maximum duration: "));
  Serial.print(maximum);
  Serial.println(F(" us"));
  Serial.print(F("Average duration: "));
  Serial.print((float) totalDuration / totalPulses, 2);
  Serial.println(F(" us"));
  Serial.print(F("Median duration: "));
  Serial.print(median, 2);
  Serial.println(F(" us"));
  Serial.print(F("Very short intervals: "));
  Serial.println(veryShortCount);
  Serial.print(F("Approximately short intervals: "));
  Serial.print(approximateShortCount);
  Serial.print(F(" (center "));
  Serial.print(shortCenter, 2);
  Serial.println(F(" us)"));
  Serial.print(F("Approximately long intervals: "));
  Serial.print(approximateLongCount);
  Serial.print(F(" (center "));
  Serial.print(longCenter, 2);
  Serial.println(F(" us)"));

  printLongDurationCandidates(totalPulses, shortCenter, longCenter,
                              longCandidateThreshold, longCandidateCount);
  printRepeatedSegments(totalPulses, longCandidateThreshold);
  printHighLowPairs(totalPulses);

  Serial.println(F("\nNORMALIZED TIMING (relative to the lower timing center)"));
  for (size_t i = 0; i < totalPulses; i++) {
    Serial.print(i);
    Serial.print(F(": "));
    Serial.print(capturedDurations[i]);
    Serial.print(F(" us -> "));
    Serial.print(capturedDurations[i] / shortCenter, 2);
    Serial.println(F(" units"));
  }

  Serial.println(F("\nCAPTURE FINGERPRINT"));
  Serial.println(F("=============================================="));
  Serial.print(F("Total pulses:              "));
  Serial.println(totalPulses);
  Serial.print(F("Total duration:            "));
  Serial.print(totalDuration);
  Serial.println(F(" us"));
  Serial.print(F("Minimum interval:          "));
  Serial.print(minimum);
  Serial.println(F(" us"));
  Serial.print(F("Maximum interval:          "));
  Serial.print(maximum);
  Serial.println(F(" us"));
  Serial.print(F("Dominant short timing:     "));
  Serial.print(shortCenter, 2);
  Serial.println(F(" us"));
  Serial.print(F("Dominant long timing:      "));
  Serial.print(longCenter, 2);
  Serial.println(F(" us"));
  Serial.print(F("Long-gap candidates:       "));
  Serial.println(longCandidateCount);
  Serial.print(F("HIGH intervals:            "));
  Serial.println(highCount);
  Serial.print(F("LOW intervals:             "));
  Serial.println(lowCount);
  Serial.println(F("=============================================="));
  Serial.println(F("DURATIONS:"));
  for (size_t i = 0; i < totalPulses; i++) {
    if (i > 0) Serial.print(F(","));
    Serial.print(capturedDurations[i]);
  }
  Serial.println();
  Serial.println(F("STATES:"));
  for (size_t i = 0; i < totalPulses; i++) {
    if (i > 0) Serial.print(F(","));
    Serial.print(capturedStates[i] ? F("H") : F("L"));
  }
  Serial.println();
  Serial.println(F("=============================================="));
  printStage5Diagnostic();
  analyzeFieldBoundary();
  analyzeKnownCommands();
}

void loop() {
  // If a clean remote signal was captured
  if (burstCaptured && !hasPrintedCapture) {
    hasPrintedCapture = true;
    printDecodedSignal();
  }

  // Serial Monitor Command Listener
  if (Serial.available() > 0) {
    String input = Serial.readStringUntil('\n');
    input.trim();

    if (input.equalsIgnoreCase("replay")) {
      replayRawWaveform();
    } else if (input.equalsIgnoreCase("analyze")) {
      printDecodedSignal();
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