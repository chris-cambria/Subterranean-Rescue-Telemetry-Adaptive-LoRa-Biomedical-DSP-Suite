#include <SPI.h>
#include <LoRa.h>

// Hardware Pin Definitions (Matching Ra-02 to ESP32 VSPI)
#define LORA_SS    5
#define LORA_RST   14
#define LORA_DIO0  2

const long RF_FREQUENCY = 433E6;
const long SIGNAL_BANDWIDTH = 125E3;
const int CODING_RATE = 5; // 4/5
const int TOTAL_PACKETS = 250;

// Standard LoRaWAN ADR Parameter
const int ADR_ACK_LIMIT = 20;

int currentSF = 7;
int seq_num = 1;
int lost_packets = 0;
int consecutive_losses = 0;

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

  Serial.println("\n=== DCS: STANDARD LORAWAN ADR TRANSMITTER ===");

  // Initialize VSPI bus explicitly: SCK=18, MISO=19, MOSI=23, SS=5
  SPI.begin(18, 19, 23, 5);
  LoRa.setPins(LORA_SS, LORA_RST, LORA_DIO0);

  if (!LoRa.begin(RF_FREQUENCY)) {
    Serial.println("FATAL: SX1278 Init Failed! Check 3.3V, GND, and SPI lines.");
    while (1) delay(500);
  }

  LoRa.setSpreadingFactor(currentSF);
  LoRa.setSignalBandwidth(SIGNAL_BANDWIDTH);
  LoRa.setCodingRate4(CODING_RATE);
  LoRa.setTxPower(17, PA_OUTPUT_PA_BOOST_PIN);
  LoRa.setSyncWord(0xA5);
  LoRa.enableCrc();

  Serial.println("STANDARD_ADR_TX_READY");
  // Output format matches Fast-ADR CSV for direct comparative plotting
  Serial.println("SEQ,SF,AIRTIME_MS,ENERGY_MJ,STATUS,ACK_SNR,MARGIN_DB,PER");
}

void loop() {
  if (seq_num <= TOTAL_PACKETS) {
    unsigned long tx_start = millis();
    int tx_sf_used = currentSF;

    // 1. Transmit Frame: DAT,<SEQ>,<TX_SF>,<TIMESTAMP>
    String frame = "DAT," + String(seq_num) + "," + String(currentSF) + "," + String(tx_start);
    LoRa.beginPacket();
    LoRa.print(frame);
    LoRa.endPacket();

    unsigned long airtime = millis() - tx_start;
    float energy_mJ = 0.297f * (float)airtime; // Energy proxy: 3.3V * 90mA * ToA

    // 2. Wait for ACK with timeout window
    unsigned long ack_wait_start = millis();
    bool ack_received = false;
    float ack_snr = 0.0;
    int next_sf = currentSF;

    unsigned long timeout_limit = (currentSF >= 11) ? 1800 : 900;

    while (millis() - ack_wait_start < timeout_limit) {
      int packetSize = LoRa.parsePacket();
      if (packetSize) {
        String ack_payload = "";
        while (LoRa.available()) {
          ack_payload += (char)LoRa.read();
        }

        // ACK Format: "ACK,<SEQ>,<SNR>,<TARGET_SF>"
        if (ack_payload.startsWith("ACK")) {
          int c1 = ack_payload.indexOf(',');
          int c2 = ack_payload.indexOf(',', c1 + 1);
          int c3 = ack_payload.indexOf(',', c2 + 1);

          if (c1 > 0 && c2 > 0) {
            int ack_seq = ack_payload.substring(c1 + 1, c2).toInt();
            if (ack_seq == seq_num) {
              ack_snr = ack_payload.substring(c2 + 1, c3 > 0 ? c3 : ack_payload.length()).toFloat();
              if (c3 > 0) {
                next_sf = ack_payload.substring(c3 + 1).toInt();
              }
              ack_received = true;
              break;
            }
          }
        }
      }
      delay(5);
    }

    // 3. Standard LoRaWAN ADR Decision Logic (20-Frame Blind Escalation Rule)
    float margin = 0.0;
    String status = "TIMEOUT";

    if (ack_received) {
      status = "SUCCESS";
      consecutive_losses = 0;
      margin = ack_snr - getSnrLimit(currentSF);
      currentSF = constrain(next_sf, 7, 12);
    } else {
      lost_packets++;
      consecutive_losses++;

      // Standard LoRaWAN ADR: Escalates SF ONLY after ADR_ACK_LIMIT (20) consecutive drops
      if (consecutive_losses >= ADR_ACK_LIMIT) {
        if (currentSF < 12) {
          currentSF++;
          Serial.printf("[STD-ADR] 20 Packets Lost! Stepping up to SF%d\n", currentSF);
        } else {
          // If already at SF12 and still losing packets, reset to baseline SF7 rendezvous
          currentSF = 7;
        }
        consecutive_losses = 0;
      }
    }

    // Reconfigure radio if SF updated
    LoRa.setSpreadingFactor(currentSF);

    float cumulative_per = ((float)lost_packets / (float)seq_num) * 100.0f;

    // Log CSV Telemetry Row (Reporting tx_sf_used)
    Serial.print(seq_num); Serial.print(",");
    Serial.print(tx_sf_used); Serial.print(",");
    Serial.print(airtime); Serial.print(",");
    Serial.print(energy_mJ, 2); Serial.print(",");
    Serial.print(status); Serial.print(",");
    Serial.print(ack_snr, 2); Serial.print(",");
    Serial.print(margin, 2); Serial.print(",");
    Serial.println(cumulative_per, 2);

    seq_num++;

    // Guard time between frames
    delay(currentSF >= 11 ? 1200 : 350);
  } else {
    Serial.println("\nSTANDARD_ADR_TX_COMPLETE");
    while (1) delay(1000);
  }
}