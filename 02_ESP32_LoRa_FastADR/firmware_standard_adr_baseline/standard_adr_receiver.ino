#include <SPI.h>
#include <LoRa.h>

// Hardware Pin Definitions (Matching Ra-02 to ESP32 VSPI)
#define LORA_SS    5
#define LORA_RST   14
#define LORA_DIO0  2

const long RF_FREQUENCY = 433E6;
const long SIGNAL_BANDWIDTH = 125E3;
const int CODING_RATE = 5;

// Standard LoRaWAN History Buffer Size
const int HISTORY_SIZE = 20;
float snr_buffer[HISTORY_SIZE];
int history_idx = 0;
int total_buffered = 0;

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
  delay(1000); // Allow USB-Serial enumeration

  Serial.println("\n=== DCS: STANDARD LORAWAN ADR RECEIVER (STABLE) ===");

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

  Serial.println("STANDARD_ADR_RX_READY");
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

    // Payload format: "DAT,<SEQ>,<TX_SF>,<TIMESTAMP>"
    if (payload.startsWith("DAT")) {
      int c1 = payload.indexOf(',');
      int c2 = payload.indexOf(',', c1 + 1);
      int c3 = payload.indexOf(',', c2 + 1);

      int seq = payload.substring(c1 + 1, c2).toInt();
      int tx_sf = payload.substring(c2 + 1, c3 > 0 ? c3 : payload.length()).toInt();

      // Catch-up synchronization if transmitter shifted SF on timeout escalation
      if (tx_sf >= 7 && tx_sf <= 12 && tx_sf != activeSF) {
        activeSF = tx_sf;
        LoRa.setSpreadingFactor(activeSF);
        Serial.printf("[SYNC] Adjusted listening rate to SF%d\n", activeSF);
      }

      // 1. Maintain True Circular Buffer (Never wiped on state changes)
      snr_buffer[history_idx] = snr;
      history_idx = (history_idx + 1) % HISTORY_SIZE;
      if (total_buffered < HISTORY_SIZE) {
        total_buffered++;
      }

      // Compute instantaneous link margin for telemetry logging
      float margin = snr - getSnrLimit(activeSF);
      int target_sf = activeSF;

      // 2. Continuous Sliding Window Evaluation (Standard LoRaWAN Style)
      // Evaluates once the node has gathered at least 20 historical frames
      if (total_buffered >= HISTORY_SIZE) {
        float max_snr = -99.0;
        for (int i = 0; i < HISTORY_SIZE; i++) {
          if (snr_buffer[i] > max_snr) {
            max_snr = snr_buffer[i];
          }
        }

        float buffered_margin = max_snr - getSnrLimit(activeSF);

        // Parametric sensitivity thresholds
        if (buffered_margin < 3.0f && activeSF < 12) {
          target_sf = activeSF + 1; // Step-up when max SNR has insufficient headroom
        } else if (buffered_margin > 15.0f && activeSF > 7) {
          target_sf = activeSF - 1; // Step-down when channel conditions clear
        }
      }

      // 3. Telemetry Output (Matches Fast-ADR formatting)
      Serial.print(seq); Serial.print(",");
      Serial.print(activeSF); Serial.print(",");
      Serial.print(rssi); Serial.print(",");
      Serial.print(snr, 2); Serial.print(",");
      Serial.print(margin, 2); Serial.print(",");
      Serial.println(target_sf);

      // 4. Return ACK at CURRENT active SF first
      delay(40); // Guard time for half-duplex RF turnaround
      LoRa.beginPacket();
      LoRa.print("ACK," + String(seq) + "," + String(snr, 2) + "," + String(target_sf));
      LoRa.endPacket();

      // 5. Update Radio SF ONLY after ACK transmission is complete
      if (target_sf != activeSF) {
        activeSF = target_sf;
        LoRa.setSpreadingFactor(activeSF);
        Serial.printf("[ADR] Target SF updated to SF%d\n", activeSF);
      }
    }
  }

  // 6. Watchdog Scaled for 20-Packet Window at High SFs
  // At SF11/SF12, transmitting 20 packets requires ~20 to 25 seconds.
  // 35000 ms avoids resetting prematurely while the transmitter is running its 20-drop cycle.
  if (millis() - last_rx_time > 35000) {
    if (activeSF != 7) {
      activeSF = 7;
      LoRa.setSpreadingFactor(activeSF);
      Serial.println("[WATCHDOG] Link lost! Listening reset to baseline SF7 rendezvous");
      total_buffered = 0;
      history_idx = 0;
    }
    last_rx_time = millis();
  }
}