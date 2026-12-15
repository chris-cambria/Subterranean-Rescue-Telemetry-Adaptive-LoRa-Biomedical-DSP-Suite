#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <PubSubClient.h>
#include <SPI.h>
#include <LoRa.h>
#include <ArduinoJson.h>

// --- Network Configuration ---
const char* WIFI_SSID     = "XXX";
const char* WIFI_PASSWORD = "XXX";

// --- HiveMQ Cloud Configuration ---
const char* MQTT_BROKER   = "XXX"; 
const int   MQTT_PORT     = 8883;                                 
const char* MQTT_USER     = "XXX";
const char* MQTT_PASSWORD = "XXX";
const char* MQTT_TOPIC    = "XXX";

// --- SX1278 LoRa Pins ---
#define LORA_SS    5
#define LORA_RST   14
#define LORA_DIO0  26
#define LORA_FREQ  433E6

WiFiClientSecure secureClient;
PubSubClient mqttClient(secureClient);

void connectToWiFi() {
  Serial.print("[WIFI] Connecting to ");
  Serial.println(WIFI_SSID);
  WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
  while (WiFi.status() != WL_CONNECTED) {
    delay(500);
    Serial.print(".");
  }
  Serial.println("\n[WIFI] Connected! IP: " + WiFi.localIP().toString());
}

void connectToMQTT() {
  while (!mqttClient.connected()) {
    Serial.print("[MQTT] Connecting to HiveMQ Cloud...");
    String clientId = "BaseStationGateway-" + String(random(0xffff), HEX);
    if (mqttClient.connect(clientId.c_str(), MQTT_USER, MQTT_PASSWORD)) {
      Serial.println(" Connected!");
    } else {
      Serial.print(" Failed (rc=");
      Serial.print(mqttClient.state());
      Serial.println("). Retrying in 3s...");
      delay(3000);
    }
  }
}

void setup() {
  Serial.begin(115200);
  while (!Serial && millis() < 2500);

  Serial.println("\n--- TACTICAL BASE STATION GATEWAY ---");

  connectToWiFi();
  secureClient.setInsecure(); // Bypass TLS root CA certificate verification
  mqttClient.setServer(MQTT_BROKER, MQTT_PORT);
  mqttClient.setBufferSize(512);

  LoRa.setPins(LORA_SS, LORA_RST, LORA_DIO0);
  if (!LoRa.begin(LORA_FREQ)) {
    Serial.println("[FAIL] SX1278 initialization failed.");
    while (1) delay(1000);
  }

  LoRa.setSpreadingFactor(7);
  LoRa.setSignalBandwidth(125E3);
  LoRa.setCodingRate4(5);
  LoRa.setSyncWord(0x12);

  Serial.println("[OK] Gateway ready. Ingesting LoRa packets to HiveMQ...");
}

void loop() {
  if (WiFi.status() != WL_CONNECTED) connectToWiFi();
  if (!mqttClient.connected()) connectToMQTT();
  mqttClient.loop();

  int packetSize = LoRa.parsePacket();
  if (packetSize) {
    String payload = "";
    while (LoRa.available()) {
      payload += (char)LoRa.read();
    }

    StaticJsonDocument<512> doc;
    DeserializationError err = deserializeJson(doc, payload);

    if (!err) {
      char mqttPayload[512];
      serializeJson(doc, mqttPayload);
      mqttClient.publish(MQTT_TOPIC, mqttPayload);

      int hops = doc["hopCount"] | 0;
      Serial.printf("[GATEWAY UPLINK] Hops: %d | Forwarded to MQTT: %s\n", hops, mqttPayload);
    }
  }
}