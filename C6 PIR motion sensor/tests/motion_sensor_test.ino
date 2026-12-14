const uint8_t PIR_PIN = 4;
const unsigned long UPDATE_INTERVAL_MS = 500;

unsigned long lastUpdateMs = 0;

void setup() {
  pinMode(PIR_PIN, INPUT);
  Serial.begin(115200);
}

void loop() {
  const unsigned long now = millis();
  if (now - lastUpdateMs >= UPDATE_INTERVAL_MS) {
    lastUpdateMs = now;

    if (digitalRead(PIR_PIN) == HIGH) {
      Serial.println("Motion detected");
    } else {
      Serial.println("No motion");
    }
  }
}