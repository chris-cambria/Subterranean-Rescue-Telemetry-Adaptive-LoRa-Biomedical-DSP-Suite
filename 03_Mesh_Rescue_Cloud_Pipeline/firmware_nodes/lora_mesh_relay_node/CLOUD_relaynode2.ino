#include <SPI.h>
#include <LoRa.h>
#include <ArduinoJson.h>

#define LORA_SS    5
#define LORA_RST   14
#define LORA_DIO0  26
#define LORA_FREQ  433E6

void setup() {
  Serial.begin(115200);
  while (!Serial && millis() < 2500);

  Serial.println("\n--- TACTICAL RESCUE LORA RELAY NODE ---");

  LoRa.setPins(LORA_SS, LORA_RST, LORA_DIO0);
  if (!LoRa.begin(LORA_FREQ)) {
    Serial.println("[FAIL] SX1278 initialization failed.");
    while (1) delay(1000);
  }

  LoRa.setSpreadingFactor(7);
  LoRa.setSignalBandwidth(125E3);
  LoRa.setCodingRate4(5);
  LoRa.setSyncWord(0x12);

  Serial.println("[OK] Relay active. Listening on 433 MHz...");
}

void loop() {
  int packetSize = LoRa.parsePacket();
  if (packetSize) {
    String payload = "";
    while (LoRa.available()) {
      payload += (char)LoRa.read();
    }

    int incomingRssi = LoRa.packetRssi();
    StaticJsonDocument<512> doc;
    DeserializationError err = deserializeJson(doc, payload);

    if (!err) {
      int hops = doc["hopCount"] | 0;

      // Only forward original packets from Rescuer Alpha to prevent loop storms
      if (hops == 0) {
        doc["hopCount"]  = hops + 1;
        doc["relayedBy"] = "Relay Node 01";
        doc["relayRssi"] = incomingRssi;

        char outBuffer[512];
        serializeJson(doc, outBuffer);

        delay(random(40, 80)); // Channel jitter

        LoRa.beginPacket();
        LoRa.print(outBuffer);
        LoRa.endPacket();

        Serial.printf("[RELAY FORWARD] Hop 1 -> %s\n", outBuffer);
      }
    }
  }
}