#include <Arduino.h>
#include <Matter.h>

MatterFan officeFan;

const char *fanModeName(MatterFan::FanMode_t mode) {
  if (mode <= MatterFan::FAN_MODE_SMART) {
    return MatterFan::getFanModeString(mode);
  }
  return "UNKNOWN";
}


bool onFanModeChanged(MatterFan::FanMode_t mode) {
  if (mode == MatterFan::FAN_MODE_OFF) {
    Serial.println();
    Serial.println("Matter Fan Power Command");
    Serial.println("Fan: Office Fan");
    Serial.println("Power: OFF");
  } else {
    Serial.println();
    Serial.println("Matter Fan Mode Command");
    Serial.println("Fan: Office Fan");
    Serial.printf("Requested mode: %s\r\n", fanModeName(mode));
  }
  return true;
}

bool onFanSpeedChanged(uint8_t speedPercent) {
  Serial.println();
  Serial.println("Matter Fan Speed Command");
  Serial.println("Fan: Office Fan");
  Serial.printf("Requested speed: %u%%\r\n", speedPercent);
  return true;
}


void setup() {
  Serial.begin(115200);
  delay(1000);

  Serial.println("========================================");
  Serial.println("Stage 4 - Matter Fan Endpoint");
  Serial.println("========================================");
  Serial.println();
  Serial.println("Endpoint: Office Fan");
  Serial.println("Type: Matter Fan");
  Serial.println("RF control: DISABLED");
  Serial.println("Matter starting...");

  officeFan.begin(0, MatterFan::FAN_MODE_OFF, MatterFan::FAN_MODE_SEQ_OFF_HIGH);
  officeFan.onChangeMode(onFanModeChanged);
  officeFan.onChangeSpeedPercent(onFanSpeedChanged);

  Matter.begin();

  Serial.println("Matter started");
  Serial.printf("Matter over Wi-Fi enabled: %s\r\n", Matter.isWiFiStationEnabled() ? "YES" : "NO");
  Serial.printf("Matter commissioned: %s\r\n", Matter.isDeviceCommissioned() ? "YES" : "NO");

  if (!Matter.isDeviceCommissioned()) {
    Serial.println("Commission this device to Google Home using the Matter pairing code or QR code.");
    Serial.printf("Manual pairing code: %s\r\n", Matter.getManualPairingCode().c_str());
    Serial.printf("QR code URL: %s\r\n", Matter.getOnboardingQRCodeUrl().c_str());
  }
}

void loop() {
  static bool previousCommissionedState = false;
  static uint32_t lastStatusTime = 0;
  const bool commissioned = Matter.isDeviceCommissioned();

  if (commissioned && !previousCommissionedState) {
    Serial.println("Matter device is commissioned and connected.");
  }
  previousCommissionedState = commissioned;

  if (millis() - lastStatusTime >= 10000) {
    lastStatusTime = millis();
    Serial.printf("Matter connection: %s\r\n", Matter.isDeviceConnected() ? "CONNECTED" : "NOT CONNECTED");
    Serial.printf("Wi-Fi connection: %s\r\n", Matter.isWiFiConnected() ? "CONNECTED" : "NOT CONNECTED");
  }

  delay(50);
}
