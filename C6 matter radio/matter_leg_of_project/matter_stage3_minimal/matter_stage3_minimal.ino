// Stage 3 - Minimal Matter On/Off Light

#include <Arduino.h>
#include <Matter.h>

// The single application endpoint exposed by this Matter node.
MatterOnOffLight onOffLight;

bool onOffStateChanged(bool state) {
	Serial.println("Matter command received");
	Serial.printf("On/Off state: %s\r\n", state ? "ON" : "OFF");
	return true;
}

void setup() {
	Serial.begin(115200);
	delay(1000);

	Serial.println("========================================");
	Serial.println("Stage 3 - Minimal Matter Device");
	Serial.println("========================================");
	Serial.println();
	Serial.println("Matter starting...");

	onOffLight.begin(false);
	onOffLight.onChange(onOffStateChanged);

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
