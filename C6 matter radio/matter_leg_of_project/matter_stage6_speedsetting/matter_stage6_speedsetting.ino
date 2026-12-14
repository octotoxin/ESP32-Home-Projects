/*
  SprayBot / Ceiling Fan Controller
  Stage 6 - Matter Fan Control SpeedSetting / SpeedCurrent Test

  Target:
    - ESP32-C6
    - Arduino-ESP32 3.3.11
    - Matter over Wi-Fi

  Purpose:
    - Test Matter FanControl MultiSpeed support
    - SpeedMax = 4
    - SpeedSetting = 1..4
    - SpeedCurrent = 0..4
    - Observe controller-driven SpeedSetting changes
    - Observe application-driven SpeedCurrent changes

  Intentionally NOT included:
    - CC1101
    - RF transmission
    - lights
    - multiple fans
    - RF/state-engine command translation
    - percentage-based MatterFan
*/

#include <Arduino.h>
#include <Matter.h>
#include <MatterEndPoint.h>

#include <esp_matter.h>
#include <esp_matter_core.h>
#include <esp_matter_attribute_utils.h>

#include <app-common/zap-generated/ids/Clusters.h>

using namespace esp_matter;
using namespace esp_matter::endpoint;
using namespace chip::app::Clusters;

class MatterSpeedFan : public MatterEndPoint, public ArduinoMatter {
public:
  bool begin(uint8_t initialSpeed = 1);
  bool setSpeedCurrent(uint8_t speed);
  uint8_t getSpeedSetting() const { return speedSetting; }
  uint8_t getSpeedCurrent() const { return speedCurrent; }

  bool attributeChangeCB(
      uint16_t endpoint_id,
      uint32_t cluster_id,
      uint32_t attribute_id,
      esp_matter_attr_val_t *val);

private:
  bool started = false;
  uint8_t speedSetting = 1;
  uint8_t speedCurrent = 1;
};

MatterSpeedFan fan;

static void printBanner() {
  Serial.println();
  Serial.println("========================================");
  Serial.println("Stage 6 - Matter SpeedSetting Test");
  Serial.println("========================================");
  Serial.println("ESP32-C6");
  Serial.println("Matter over Wi-Fi");
  Serial.println("SpeedMax    = 4");
  Serial.println("SpeedSetting= 1..4");
  Serial.println("SpeedCurrent= 0..4");
  Serial.println("CC1101      = DISABLED");
  Serial.println("Lights      = DISABLED");
  Serial.println("RF          = DISABLED");
  Serial.println("========================================");
  Serial.println();
}

static void printMatterState() {
  Serial.println();
  Serial.println("----- Matter Fan State -----");
  Serial.print("Endpoint ID   : ");
  Serial.println(fan.getEndPointId());
  Serial.print("SpeedMax      : 4");
  Serial.println();
  Serial.print("SpeedSetting  : ");
  Serial.println(fan.getSpeedSetting());
  Serial.print("SpeedCurrent  : ");
  Serial.println(fan.getSpeedCurrent());
  Serial.println("----------------------------");
}

bool MatterSpeedFan::begin(uint8_t initialSpeed) {
  if (initialSpeed < 1 || initialSpeed > 4) {
    Serial.println("ERROR: Initial speed must be 1..4.");
    return false;
  }

  Serial.println("[MatterSpeedFan] Initializing Arduino Matter node...");

  // Create the Arduino/ESP-Matter node before creating our custom endpoint.
  ArduinoMatter::_init();

  if (getEndPointId() != 0) {
    Serial.println("[MatterSpeedFan] ERROR: Endpoint already exists.");
    return false;
  }

  speedSetting = initialSpeed;
  speedCurrent = initialSpeed;

  // Create a standard Matter Fan endpoint.
  endpoint::fan::config_t fanConfig = {};

  endpoint_t *endpoint =
      endpoint::fan::create(
          node::get(),
          &fanConfig,
          ENDPOINT_FLAG_NONE,
          (void *)this);

  if (endpoint == nullptr) {
    Serial.println("[MatterSpeedFan] ERROR: Failed to create Fan endpoint.");
    return false;
  }

  setEndPointId(endpoint::get_id(endpoint));

  Serial.print("[MatterSpeedFan] Fan endpoint created. Endpoint ID = ");
  Serial.println(getEndPointId());

  // endpoint::fan::create() provides the FanControl cluster.
  cluster_t *fanControlCluster =
      cluster::get(getEndPointId(), FanControl::Id);

  if (fanControlCluster == nullptr) {
    Serial.println("[MatterSpeedFan] ERROR: FanControl cluster not found.");
    return false;
  }

  Serial.println("[MatterSpeedFan] FanControl cluster found.");

  // Add MultiSpeed feature and configure it for our real 4-speed fan.
  cluster::fan_control::feature::multi_speed::config_t multiSpeedConfig = {};
  multiSpeedConfig.speed_max = 4;
  multiSpeedConfig.speed_setting = initialSpeed;
  multiSpeedConfig.speed_current = initialSpeed;

  esp_err_t err =
      cluster::fan_control::feature::multi_speed::add(
          fanControlCluster,
          &multiSpeedConfig);

  if (err != ESP_OK) {
    Serial.print("[MatterSpeedFan] ERROR: Failed to add MultiSpeed. err = ");
    Serial.println(err);
    return false;
  }

  started = true;

  Serial.println("[MatterSpeedFan] MultiSpeed feature added successfully.");
  Serial.println("[MatterSpeedFan] Initial SpeedSetting = 1..4 model enabled.");
  Serial.println("[MatterSpeedFan] Initial SpeedCurrent = 1..4 model enabled.");

  return true;
}

bool MatterSpeedFan::setSpeedCurrent(uint8_t speed) {
  if (!started) {
    Serial.println("[MatterSpeedFan] ERROR: Fan not started.");
    return false;
  }

  if (speed > 4) {
    Serial.println("[MatterSpeedFan] ERROR: SpeedCurrent must be 0..4.");
    return false;
  }

  if (speedCurrent == speed) {
    Serial.print("[MatterSpeedFan] SpeedCurrent already ");
    Serial.println(speed);
    return true;
  }

  Serial.println();
  Serial.println("[APPLICATION] Updating SpeedCurrent");
  Serial.print("Old SpeedCurrent = ");
  Serial.println(speedCurrent);
  Serial.print("New SpeedCurrent = ");
  Serial.println(speed);

  esp_matter_attr_val_t val = esp_matter_uint8(speed);

  esp_err_t err =
      updateAttributeVal(
          FanControl::Id,
          FanControl::Attributes::SpeedCurrent::Id,
          &val);

  if (err != ESP_OK) {
    Serial.print("[APPLICATION] ERROR updating SpeedCurrent. err = ");
    Serial.println(err);
    return false;
  }

  speedCurrent = speed;

  Serial.println("[APPLICATION] SpeedCurrent update successful.");
  return true;
}

bool MatterSpeedFan::attributeChangeCB(
    uint16_t endpoint_id,
    uint32_t cluster_id,
    uint32_t attribute_id,
    esp_matter_attr_val_t *val) {

  if (!started) {
    Serial.println("[MatterSpeedFan] attributeChangeCB called before start.");
    return false;
  }

  // Print every attribute callback so we can see exactly what Matter does.
  Serial.println();
  Serial.println("========================================");
  Serial.println("[MATTER ATTRIBUTE CHANGE]");
  Serial.print("Endpoint   : ");
  Serial.println(endpoint_id);
  Serial.print("Cluster ID : 0x");
  Serial.println(cluster_id, HEX);
  Serial.print("Attribute  : 0x");
  Serial.println(attribute_id, HEX);

  if (cluster_id == FanControl::Id &&
      attribute_id == FanControl::Attributes::SpeedSetting::Id) {

    uint8_t newSpeed = val->val.u8;

    Serial.println("Attribute  : SpeedSetting");
    Serial.print("Old value  : ");
    Serial.println(speedSetting);
    Serial.print("New value  : ");
    Serial.println(newSpeed);

    if (newSpeed >= 1 && newSpeed <= 4) {
      speedSetting = newSpeed;
      Serial.print("[MATTER] SpeedSetting accepted = ");
      Serial.println(speedSetting);

      Serial.println(
          "[TEST] SpeedCurrent is NOT changed automatically here.");
      Serial.println(
          "       Use CURRENT 0..4 in Serial to simulate physical state.");
    } else {
      Serial.println(
          "[MATTER] WARNING: Received SpeedSetting outside expected 1..4.");
    }
  }
  else if (cluster_id == FanControl::Id &&
           attribute_id == FanControl::Attributes::SpeedCurrent::Id) {

    Serial.println("Attribute  : SpeedCurrent");
    Serial.print("Reported value: ");
    Serial.println(val->val.u8);
  }
  else if (cluster_id == FanControl::Id &&
           attribute_id == FanControl::Attributes::SpeedMax::Id) {

    Serial.println("Attribute  : SpeedMax");
    Serial.print("Reported value: ");
    Serial.println(val->val.u8);
  }
  else {
    Serial.println("Attribute  : Other");
    Serial.print("Value (u8) : ");
    Serial.println(val->val.u8);
  }

  Serial.println("========================================");

  return true;
}

static void printHelp() {
  Serial.println();
  Serial.println("Serial test commands:");
  Serial.println("  STATUS");
  Serial.println("  CURRENT 0");
  Serial.println("  CURRENT 1");
  Serial.println("  CURRENT 2");
  Serial.println("  CURRENT 3");
  Serial.println("  CURRENT 4");
  Serial.println("  HELP");
  Serial.println();
  Serial.println("Google Home:");
  Serial.println("  Change the fan speed and watch SpeedSetting output.");
  Serial.println();
}

static void processSerialCommand(String command) {
  command.trim();
  command.toUpperCase();

  if (command.length() == 0) {
    return;
  }

  if (command == "STATUS") {
    printMatterState();
    return;
  }

  if (command == "HELP") {
    printHelp();
    return;
  }

  if (command.startsWith("CURRENT ")) {
    int requested = command.substring(8).toInt();

    if (requested < 0 || requested > 4) {
      Serial.println("Invalid CURRENT value. Use 0..4.");
      return;
    }

    fan.setSpeedCurrent(static_cast<uint8_t>(requested));
    printMatterState();
    return;
  }

  Serial.println("Unknown command. Type HELP.");
}

void setup() {
  Serial.begin(115200);
  delay(1000);

  printBanner();

  if (!fan.begin(1)) {
    Serial.println();
    Serial.println("FATAL: Matter Speed Fan initialization failed.");
    return;
  }

  Serial.println();
  Serial.println("[Matter] Starting Matter stack...");
  Matter.begin();

  Serial.println("[Matter] Matter.begin() completed.");

  if (!Matter.isDeviceCommissioned()) {
    Serial.println();
    Serial.println("Matter device is NOT commissioned yet.");
    Serial.println("Commission this device with Google Home.");
    Serial.println();
    Serial.print("Manual pairing code: ");
    Serial.println(Matter.getManualPairingCode());
    Serial.print("QR code URL: ");
    Serial.println(Matter.getOnboardingQRCodeUrl());
  } else {
    Serial.println();
    Serial.println("Matter device is already commissioned.");
  }

  printMatterState();
  printHelp();

  Serial.println();
  Serial.println("Ready.");
  Serial.println("Change fan speed from Google Home and watch the serial output.");
}

void loop() {
  if (Serial.available() > 0) {
    processSerialCommand(Serial.readStringUntil('\n'));
  }
}
