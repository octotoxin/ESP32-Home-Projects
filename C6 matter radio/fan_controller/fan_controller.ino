/**
 * ESP32-C6 433.92 MHz Fan Controller
 *
 * Transmits the twenty experimentally verified fan commands using the CC1101
 * asynchronous OOK interface on GDO0.
 */

#include <Arduino.h>
#include <SPI.h>
#include <ELECHOUSE_CC1101_SRC_DRV.h>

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

struct FanCommand {
  const char *name;
  uint32_t fieldA;
  uint32_t fieldB;
  bool trailingBit;
};

const FanCommand FAN_1_COMMANDS[] = {
  {"Light",   0xAA85BDD9UL, 0xEC98067FUL, 1},
  {"Fan On",  0xAA85BDD9UL, 0xEC811FEEUL, 0},
  {"Speed +", 0xAA85BDD9UL, 0xEC900EFFUL, 0},
  {"Speed -", 0xAA85BDD9UL, 0xEC9016FEUL, 1}
};

const FanCommand FAN_2_COMMANDS[] = {
  {"Light",   0xCA1C8992UL, 0xB418067FUL, 1},
  {"Fan On",  0xCA1C8992UL, 0xB4011FEEUL, 0},
  {"Speed +", 0xCA1C8992UL, 0xB4100EFFUL, 0},
  {"Speed -", 0xCA1C8992UL, 0xB41016FEUL, 1}
};

const FanCommand FAN_3_COMMANDS[] = {
  {"Light",   0xB76E9B07UL, 0xFE98067FUL, 1},
  {"Fan On",  0xB76E9B07UL, 0xFE811FEEUL, 0},
  {"Speed +", 0xB76E9B07UL, 0xFE900EFFUL, 0},
  {"Speed -", 0xB76E9B07UL, 0xFE9016FEUL, 1}
};

const FanCommand FAN_4_COMMANDS[] = {
  {"Light",   0x9683865CUL, 0xF398067FUL, 1},
  {"Fan On",  0x9683865CUL, 0xF3811FEEUL, 0},
  {"Speed +", 0x9683865CUL, 0xF3900EFFUL, 0},
  {"Speed -", 0x9683865CUL, 0xF39016FEUL, 1}
};

const FanCommand FAN_5_COMMANDS[] = {
  {"Light",   0xD7883803UL, 0x1498067FUL, 1},
  {"Fan On",  0xD7883803UL, 0x14811FEEUL, 0},
  {"Speed +", 0xD7883803UL, 0x14900EFFUL, 0},
  {"Speed -", 0xD7883803UL, 0x149016FEUL, 1}
};

struct Fan {
  const char *name;
  const FanCommand *commands;
  size_t commandCount;
};

const Fan FANS[] = {
  {"Office Fan", FAN_1_COMMANDS, sizeof(FAN_1_COMMANDS) / sizeof(FAN_1_COMMANDS[0])},
  {"Guest Fan",  FAN_2_COMMANDS, sizeof(FAN_2_COMMANDS) / sizeof(FAN_2_COMMANDS[0])},
  {"Kids Fan",   FAN_3_COMMANDS, sizeof(FAN_3_COMMANDS) / sizeof(FAN_3_COMMANDS[0])},
  {"Master Fan", FAN_4_COMMANDS, sizeof(FAN_4_COMMANDS) / sizeof(FAN_4_COMMANDS[0])},
  {"Spare Fan",  FAN_5_COMMANDS, sizeof(FAN_5_COMMANDS) / sizeof(FAN_5_COMMANDS[0])}
};

constexpr size_t FAN_COUNT = sizeof(FANS) / sizeof(FANS[0]);
bool packetBits[PACKET_BIT_COUNT];

uint8_t countSetBits(uint32_t value) {
  uint8_t count = 0;
  while (value != 0) {
    count += value & 1U;
    value >>= 1;
  }
  return count;
}

void appendField(uint32_t value, size_t &position) {
  for (int bit = 31; bit >= 0; bit--) {
    packetBits[position++] = (value & (1UL << bit)) != 0;
  }
}

bool buildPacket(const FanCommand &command) {
  size_t position = 0;
  appendField(command.fieldA, position);
  appendField(command.fieldB, position);
  packetBits[position] = command.trailingBit;
  return position + 1 == PACKET_BIT_COUNT;
}

void printHex32(uint32_t value) {
  Serial.printf("0x%08lX", (unsigned long) value);
}

void printCommandTable(const Fan &fan) {
  Serial.println();
  Serial.println(fan.name);
  for (size_t commandIndex = 0; commandIndex < fan.commandCount; commandIndex++) {
    const FanCommand &command = fan.commands[commandIndex];
    Serial.printf("  %-16s A=", command.name);
    printHex32(command.fieldA);
    Serial.print(F(" B="));
    printHex32(command.fieldB);
    Serial.print(F(" T="));
    Serial.println(command.trailingBit ? 1 : 0);
  }
}

void printAllCommands() {
  for (size_t fanIndex = 0; fanIndex < FAN_COUNT; fanIndex++) {
    printCommandTable(FANS[fanIndex]);
  }
  Serial.println();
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

void transmitPacket() {
  for (size_t repeat = 0; repeat < TRANSMISSION_COUNT; repeat++) {
    for (size_t bitIndex = 0; bitIndex < PACKET_BIT_COUNT; bitIndex++) {
      bool bit = packetBits[bitIndex];
      digitalWrite(PIN_CC1101_GDO0, HIGH);
      delayMicroseconds(bit ? LONG_US : SHORT_US);
      digitalWrite(PIN_CC1101_GDO0, LOW);
      delayMicroseconds(bit ? SHORT_US : LONG_US);
    }

    // The captured protocol contains one final unmatched HIGH interval.
    digitalWrite(PIN_CC1101_GDO0, HIGH);
    delayMicroseconds(SHORT_US);

    digitalWrite(PIN_CC1101_GDO0, LOW);
    delayMicroseconds(FRAME_GAP_US);
  }
}

void transmitCommand(const Fan &fan, const FanCommand &command) {
  if (!buildPacket(command)) {
    Serial.println(F("Packet construction failed; nothing transmitted."));
    return;
  }

  Serial.println(F("=============================================="));
  Serial.println(F("TRANSMITTING"));
  Serial.println(F("=============================================="));
  Serial.println();
  Serial.print(F("Fan: ")); Serial.println(fan.name);
  Serial.print(F("Command: ")); Serial.println(command.name);
  Serial.println();
  Serial.print(F("Field A: ")); printHex32(command.fieldA); Serial.println();
  Serial.print(F("Field B: ")); printHex32(command.fieldB); Serial.println();
  Serial.print(F("Trailing Bit: ")); Serial.println(command.trailingBit ? 1 : 0);
  Serial.println(F("Transmitting..."));
  Serial.println();
  Serial.println(F("=============================================="));

  configureRadioForTransmit();
  transmitPacket();
  configureRadioForReceive();

  Serial.println();
  Serial.println(F("Transmission complete."));
  Serial.println();
}

int readMenuChoice(const __FlashStringHelper *prompt, int minimum, int maximum) {
  Serial.println(prompt);
  while (true) {
    while (Serial.available() == 0) delay(1);
    String input = Serial.readStringUntil('\n');
    input.trim();
    if (input.length() == 1 && input[0] >= '0' + minimum && input[0] <= '0' + maximum) {
      return input[0] - '0';
    }
    Serial.println(F("Invalid selection. Try again:"));
  }
}

int readFanChoice() {
  Serial.println(F("Select fan:"));
  while (true) {
    while (Serial.available() == 0) delay(1);
    String input = Serial.readStringUntil('\n');
    input.trim();
    if (input == "1" || input == "2" || input == "3" ||
      input == "4" || input == "5") return input[0] - '0';
    Serial.println(F("Invalid selection. Try again:"));
  }
}

void setup() {
  Serial.begin(115200);
  while (!Serial && millis() < 3000) {}

  ELECHOUSE_cc1101.setSpiPin(PIN_SPI_SCK, PIN_SPI_MISO, PIN_SPI_MOSI, PIN_SPI_CSN);
  ELECHOUSE_cc1101.Init();
  if (!ELECHOUSE_cc1101.getCC1101()) {
    Serial.println(F("[ERROR] CC1101 hardware not detected! Check SPI wiring."));
    while (true) delay(1000);
  }

  ELECHOUSE_cc1101.setMHZ(CARRIER_FREQ_MHZ);
  configureRadioForReceive();

  Serial.println(F("=============================================="));
  Serial.println(F("433.92 MHz FAN CONTROLLER"));
  Serial.println(F("=============================================="));
  Serial.println();
}

void loop() {
  for (size_t fanIndex = 0; fanIndex < FAN_COUNT; fanIndex++) {
    Serial.print(fanIndex + 1);
    Serial.print(F(". "));
    Serial.println(FANS[fanIndex].name);
  }
  Serial.println();

  int fanChoice = readMenuChoice(F("Select fan:"), 1, FAN_COUNT);
  const Fan &fan = FANS[fanChoice - 1];

  Serial.println();
  Serial.println(F("Select command:"));
  Serial.println();
  Serial.println(F("1. Light"));
  Serial.println(F("2. Fan On"));
  Serial.println(F("3. Speed +"));
  Serial.println(F("4. Speed -"));
  Serial.println();

  int commandChoice = readMenuChoice(F("Select command:"), 1, fan.commandCount);
  transmitCommand(fan, fan.commands[commandChoice - 1]);
}
