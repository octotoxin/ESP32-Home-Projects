/**
 * ESP32-C6 433.92 MHz Fan Controller
 *
 * Transmits the eight experimentally verified fan commands using the CC1101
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
};

const FanCommand FAN_1_COMMANDS[] = {
  {"LIGHT",          0xAA85BDD9UL, 0xEC98067FUL},
  {"FAN ON",         0xAA85BDD9UL, 0xEC811FEEUL},
  {"SPEED INCREASE", 0xAA85BDD9UL, 0xEC900EFFUL},
  {"SPEED DECREASE", 0xAA85BDD9UL, 0xEC9016FEUL}
};

const FanCommand FAN_2_COMMANDS[] = {
  {"LIGHT",          0xCA1C8992UL, 0xB418067FUL},
  {"FAN ON",         0xCA1C8992UL, 0xB4011FEEUL},
  {"SPEED INCREASE", 0xCA1C8992UL, 0xB4100EFFUL},
  {"SPEED DECREASE", 0xCA1C8992UL, 0xB41016FEUL}
};

constexpr size_t COMMAND_COUNT = sizeof(FAN_1_COMMANDS) / sizeof(FAN_1_COMMANDS[0]);
bool packetBits[PACKET_BIT_COUNT];

uint8_t countSetBits(uint32_t value) {
  uint8_t count = 0;
  while (value != 0) {
    count += value & 1U;
    value >>= 1;
  }
  return count;
}

bool calculateParity(uint32_t fieldB) {
  return (countSetBits(fieldB) & 1U) != 0;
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
  packetBits[position] = calculateParity(command.fieldB);
  return position + 1 == PACKET_BIT_COUNT;
}

void printHex32(uint32_t value) {
  Serial.printf("0x%08lX", (unsigned long) value);
}

void printCommandTable(const char *fanName, const FanCommand commands[]) {
  Serial.println();
  Serial.println(fanName);
  for (size_t commandIndex = 0; commandIndex < COMMAND_COUNT; commandIndex++) {
    const FanCommand &command = commands[commandIndex];
    bool parity = calculateParity(command.fieldB);
    Serial.printf("  %-16s A=", command.name);
    printHex32(command.fieldA);
    Serial.print(F(" B="));
    printHex32(command.fieldB);
    Serial.print(F(" P="));
    Serial.println(parity ? 1 : 0);
  }
}

void printAllCommands() {
  printCommandTable("Fan 1", FAN_1_COMMANDS);
  printCommandTable("Fan 2", FAN_2_COMMANDS);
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

void transmitCommand(const char *fanName, const FanCommand &command) {
  bool parity = calculateParity(command.fieldB);
  if (!buildPacket(command)) {
    Serial.println(F("Packet construction failed; nothing transmitted."));
    return;
  }

  Serial.println(F("=============================================="));
  Serial.println(F("TRANSMITTING"));
  Serial.println(F("=============================================="));
  Serial.println();
  Serial.print(F("Fan     : ")); Serial.println(fanName);
  Serial.print(F("Command : ")); Serial.println(command.name);
  Serial.println();
  Serial.print(F("Field A : ")); printHex32(command.fieldA); Serial.println();
  Serial.print(F("Field B : ")); printHex32(command.fieldB); Serial.println();
  Serial.print(F("Parity  : ")); Serial.println(parity ? 1 : 0);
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
    if (input == "1" || input == "2" || input == "9") return input[0] - '0';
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
  Serial.println(F("1. Fan 1"));
  Serial.println(F("2. Fan 2"));
  Serial.println(F("9. Print command table"));
  Serial.println();

  int fanChoice = readFanChoice();
  if (fanChoice == 9) {
    printAllCommands();
    return;
  }

  const char *fanName = fanChoice == 1 ? "Fan 1" : "Fan 2";
  const FanCommand *commands = fanChoice == 1 ? FAN_1_COMMANDS : FAN_2_COMMANDS;

  Serial.println();
  Serial.println(F("Select command:"));
  Serial.println();
  Serial.println(F("1. Light"));
  Serial.println(F("2. Fan On"));
  Serial.println(F("3. Speed Increase"));
  Serial.println(F("4. Speed Decrease"));
  Serial.println();

  int commandChoice = readMenuChoice(F("Select command:"), 1, 4);
  transmitCommand(fanName, commands[commandChoice - 1]);
}
