// RYLR998 serial passthrough - talk to the LoRa module directly with AT commands.
// Open Serial Monitor at 115200, line ending "Both NL & CR", then type e.g. AT, AT+ADDRESS?
// Pins match the main firmware wiring (ESP32 RX2=GPIO17 <- module TXD, TX2=GPIO16 -> module RXD).
#define RXD2 17
#define TXD2 16

void setup() {
  Serial.begin(115200);
  Serial2.begin(115200, SERIAL_8N1, RXD2, TXD2);

  Serial.println("Ready");
}

void loop() {
  while (Serial.available()) {
    Serial2.write(Serial.read());
  }

  while (Serial2.available()) {
    Serial.write(Serial2.read());
  }
}
