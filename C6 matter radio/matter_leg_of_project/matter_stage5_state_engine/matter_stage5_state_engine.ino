#include <Arduino.h>

struct FanState {
  bool powerOn;
  uint8_t speed;
  uint8_t lastSpeed;
};

enum Command {
  FAN_ON,
  FAN_OFF,
  SPEED_UP,
  SPEED_DOWN
};

struct CommandList {
  Command commands[4];
  uint8_t count;
};

FanState fanState = {false, 1, 1};

const char *commandName(Command command) {
  switch (command) {
    case FAN_ON:
      return "FAN_ON";
    case FAN_OFF:
      return "FAN_OFF";
    case SPEED_UP:
      return "SPEED_UP";
    case SPEED_DOWN:
      return "SPEED_DOWN";
  }
  return "UNKNOWN";
}

void enforceStateInvariants() {
  if (fanState.lastSpeed < 1 || fanState.lastSpeed > 4) {
    fanState.lastSpeed = 1;
  }

  if (fanState.speed < 1 || fanState.speed > 4) {
    fanState.speed = fanState.lastSpeed;
  }
}

void addCommand(CommandList &result, Command command) {
  if (result.count < sizeof(result.commands) / sizeof(result.commands[0])) {
    result.commands[result.count++] = command;
  }
}

void addSpeedCommands(CommandList &result, uint8_t currentSpeed, uint8_t requestedSpeed) {
  while (currentSpeed < requestedSpeed) {
    addCommand(result, SPEED_UP);
    currentSpeed++;
  }

  while (currentSpeed > requestedSpeed) {
    addCommand(result, SPEED_DOWN);
    currentSpeed--;
  }
}

CommandList handleRequestedSpeed(uint8_t requestedSpeed) {
  CommandList result = {{}, 0};
  enforceStateInvariants();

  if (requestedSpeed < 1 || requestedSpeed > 4) {
    return result;
  }

  if (!fanState.powerOn) {
    addCommand(result, FAN_ON);
    addSpeedCommands(result, fanState.lastSpeed, requestedSpeed);
    fanState.powerOn = true;
    fanState.speed = requestedSpeed;
    fanState.lastSpeed = requestedSpeed;
    return result;
  }

  addSpeedCommands(result, fanState.speed, requestedSpeed);
  fanState.speed = requestedSpeed;
  fanState.lastSpeed = requestedSpeed;
  return result;
}

CommandList handlePowerOn() {
  CommandList result = {{}, 0};
  enforceStateInvariants();

  if (!fanState.powerOn) {
    addCommand(result, FAN_ON);
    fanState.powerOn = true;
    fanState.speed = fanState.lastSpeed;
  }

  return result;
}

CommandList handlePowerOff() {
  CommandList result = {{}, 0};
  enforceStateInvariants();

  if (fanState.powerOn) {
    addCommand(result, FAN_OFF);
    fanState.powerOn = false;
  }

  return result;
}

void printState(const FanState &state) {
  Serial.print("Power: ");
  Serial.println(state.powerOn ? "ON" : "OFF");
  Serial.print("Speed: ");
  Serial.println(state.speed);
  Serial.print("Last Speed: ");
  Serial.println(state.lastSpeed);
}

void printCommands(const CommandList &result) {
  Serial.println("Required RF commands:");
  if (result.count == 0) {
    Serial.println("NONE");
    return;
  }

  for (uint8_t index = 0; index < result.count; index++) {
    Serial.print(index + 1);
    Serial.print(". ");
    Serial.println(commandName(result.commands[index]));
  }
}

void printRequestHeader(const String &request) {
  Serial.println();
  Serial.println("========================================");
  Serial.println("REQUEST");
  Serial.println("========================================");
  Serial.println();
  Serial.print("Requested: ");
  Serial.println(request);
  Serial.println();
  Serial.println("Current state:");
  printState(fanState);
  Serial.println();
}

void printHelp() {
  Serial.println();
  Serial.println("Supported commands:");
  Serial.println("ON");
  Serial.println("OFF");
  Serial.println("SPEED 1");
  Serial.println("SPEED 2");
  Serial.println("SPEED 3");
  Serial.println("SPEED 4");
  Serial.println("STATUS");
  Serial.println("RESET");
  Serial.println("HELP");
}

void processRequest(String request) {
  request.trim();
  request.toUpperCase();

  if (request == "") {
    return;
  }

  if (request == "STATUS") {
    Serial.println();
    Serial.println("Current state:");
    printState(fanState);
    return;
  }

  if (request == "HELP") {
    printHelp();
    return;
  }

  if (request == "RESET") {
    fanState = {false, 1, 1};
    Serial.println();
    Serial.println("State reset. No RF command generated.");
    printState(fanState);
    return;
  }

  CommandList result = {{}, 0};

  if (request == "ON") {
    printRequestHeader(request);
    result = handlePowerOn();
  } else if (request == "OFF") {
    printRequestHeader(request);
    result = handlePowerOff();
  } else if (request.startsWith("SPEED ")) {
    const int requestedSpeed = request.substring(6).toInt();
    if (requestedSpeed < 1 || requestedSpeed > 4) {
      Serial.println("Invalid speed. Use SPEED 1, SPEED 2, SPEED 3, or SPEED 4.");
      return;
    }
    printRequestHeader(request);
    result = handleRequestedSpeed(static_cast<uint8_t>(requestedSpeed));
  } else {
    Serial.println("Unknown command. Type HELP for supported commands.");
    return;
  }

  printCommands(result);
  if (result.count == 0) {
    Serial.println();
    Serial.println("Reason:");
    Serial.println("Requested state is already active.");
  }
  Serial.println();
  Serial.println("New state:");
  printState(fanState);
  Serial.println();
  Serial.println("========================================");
}

void setup() {
  Serial.begin(115200);
  delay(1000);

  Serial.println("========================================");
  Serial.println("Stage 5 - Fan State Engine");
  Serial.println("========================================");
  Serial.println();
  Serial.println("Physical fan model:");
  Serial.println("4 speeds");
  Serial.println("Speed + / Speed -");
  Serial.println("No wraparound");
  Serial.println("Fan On resumes last speed");
  Serial.println("Fan Off preserves last speed");
  Serial.println();
  Serial.println("Matter: DISABLED");
  Serial.println("CC1101: DISABLED");
  Serial.println("RF transmission: DISABLED");
  Serial.println();
  printState(fanState);
  printHelp();
  Serial.println();
  Serial.println("Enter a command:");
}

void loop() {
  if (Serial.available() > 0) {
    processRequest(Serial.readStringUntil('\n'));
    Serial.println();
    Serial.println("Enter a command:");
  }
}
