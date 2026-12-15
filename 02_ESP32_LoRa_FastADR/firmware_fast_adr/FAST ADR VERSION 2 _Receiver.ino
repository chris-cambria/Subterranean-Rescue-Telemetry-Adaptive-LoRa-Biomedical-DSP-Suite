#include <SPI.h>
#include <LoRa.h>

// Hardware Pin Definitions (Matching Ra-02 to ESP32 VSPI)
#define LORA_SS    5
#define LORA_RST   14
#define LORA_DIO0  2

const long RF_FREQUENCY = 433E6;
const long SIGNAL_BANDWIDTH = 125E3;
const int CODING_RATE = 5;

int activeSF = 7;
unsigned long last_rx_time = 0;

float getSnrLimit(int sf) {
  switch (sf) {
    case 7:  return -7.5;
    case 8:  return -10.0;
    case 9:  return -12.5;
    case 10: return -15.0;
    case 11: return -17.5;
    case 12: return -20.0;
    default: return -7.5;
  }
}

void setup() {
  Serial.begin(115200);
  delay(1000); // Allow USB-Serial enumeration without blocking setup()

  Serial.println("\n=== DCS: FAST-ADR RECEIVER ===");

  // Initialize VSPI bus explicitly: SCK=18, MISO=19, MOSI=23, SS=5
  SPI.begin(18, 19, 23, 5);
  LoRa.setPins(LORA_SS, LORA_RST, LORA_DIO0);

  if (!LoRa.begin(RF_FREQUENCY)) {
    Serial.println("FATAL: SX1278 Init Failed! Check 3.3V, GND, and SPI lines.");
    while (1) delay(500);
  }

  LoRa.setSpreadingFactor(activeSF);
  LoRa.setSignalBandwidth(SIGNAL_BANDWIDTH);
  LoRa.setCodingRate4(CODING_RATE);
  LoRa.setSyncWord(0xA5);
  LoRa.enableCrc();

  Serial.println("FAST_ADR_RX_READY");
  Serial.println("SEQ,SF,RSSI,SNR,MARGIN,RECOMMENDED_SF");
  last_rx_time = millis();
}

void loop() {
  int packetSize = LoRa.parsePacket();
  if (packetSize) {
    last_rx_time = millis();
    String payload = "";
    while (LoRa.available()) {
      payload += (char)LoRa.read();
    }

    int rssi = LoRa.packetRssi();
    float snr = LoRa.packetSnr();

    // Payload: "DAT,<SEQ>,<TX_SF>,<TIMESTAMP>"
    if (payload.startsWith("DAT")) {
      int c1 = payload.indexOf(',');
      int c2 = payload.indexOf(',', c1 + 1);
      int c3 = payload.indexOf(',', c2 + 1);

      int seq = payload.substring(c1 + 1, c2).toInt();
      int tx_sf = payload.substring(c2 + 1, c3 > 0 ? c3 : payload.length()).toInt();

      // Catch-up synchronization if transmitter shifted SF
      if (tx_sf >= 7 && tx_sf <= 12 && tx_sf != activeSF) {
        activeSF = tx_sf;
        LoRa.setSpreadingFactor(activeSF);
      }

      // Compute instantaneous link margin
      float margin = snr - getSnrLimit(activeSF);
      int target_sf = activeSF;

      // Fast-ADR dynamic rule
      if (margin < 3.0f && activeSF < 12) {
        target_sf = activeSF + 1;
      } else if (margin > 10.0f && activeSF > 7) {
        target_sf = activeSF - 1;
      }

      // Print telemetry
      Serial.print(seq); Serial.print(",");
      Serial.print(activeSF); Serial.print(",");
      Serial.print(rssi); Serial.print(",");
      Serial.print(snr, 2); Serial.print(",");
      Serial.print(margin, 2); Serial.print(",");
      Serial.println(target_sf);

      // Transmit ACK on CURRENT active SF so transmitter receives it cleanly
      delay(40); // Guard window for transmitter RF turnaround
      LoRa.beginPacket();
      LoRa.print("ACK," + String(seq) + "," + String(snr, 2) + "," + String(target_sf));
      LoRa.endPacket();

      // Advance radio to recommended SF AFTER ACK has left the antenna
      if (target_sf != activeSF) {
        activeSF = target_sf;
        LoRa.setSpreadingFactor(activeSF);
      }
    }
  }

  // Failsafe Watchdog: If no packet is detected for 4 seconds, reset to SF7
  if (millis() - last_rx_time > 4000) {
    if (activeSF != 7) {
      activeSF = 7;
      LoRa.setSpreadingFactor(activeSF);
      Serial.println("[WATCHDOG] Link lost! Listening reset to baseline SF7");
    }
    last_rx_time = millis();
  }
}