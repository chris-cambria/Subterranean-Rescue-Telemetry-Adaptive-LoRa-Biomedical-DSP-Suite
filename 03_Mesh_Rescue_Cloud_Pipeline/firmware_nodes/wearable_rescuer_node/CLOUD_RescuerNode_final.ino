#include <Wire.h>
#include <SPI.h>
#include <LoRa.h>
#include <ArduinoJson.h>
#include <Adafruit_MPU6050.h>
#include <Adafruit_Sensor.h>
#include "MAX30105.h"
#include "heartRate.h"

// --- SX1278 LoRa SPI Pins (VSPI) ---
#define LORA_SS    5
#define LORA_RST   14
#define LORA_DIO0  26
#define LORA_FREQ  433E6

// --- I2C Pins ---
#define I2C_SDA    21
#define I2C_SCL    22

// --- Physical Button Pins (Button to GPIO and GND) ---
#define BTN_HAZARD   32
#define BTN_MEDICAL  33
#define BTN_SOS      25
#define BTN_REGION   27

// --- Peripherals & State ---
Adafruit_MPU6050 mpu;
MAX30105 particleSensor;
bool mpuAvailable = false;
bool maxAvailable = false;

bool hazardActive   = false;
bool regionClear    = false;
bool sosActive      = false;
bool medicalNeeded  = false;
bool fallDetected   = false;

bool lastBtnHazardState  = HIGH;
bool lastBtnMedicalState = HIGH;
bool lastBtnSosState     = HIGH;
bool lastBtnRegionState  = HIGH;

unsigned long lastDebounceTime = 0;
const unsigned long DEBOUNCE_DELAY = 50;

const float GPS_LAT = 12.8406;
const float GPS_LNG = 80.1534;

unsigned long lastTelemetryTx = 0;
const unsigned long TX_INTERVAL = 2500;

// --- MAX30102 Heart Rate & SpO2 Variables ---
const byte RATE_SIZE = 4;
byte rates[RATE_SIZE] = {0};
byte rateSpot = 0;
long lastBeat = 0;
float beatsPerMinute = 0.0f;
int liveHeartRate = 0;
int liveSpo2 = 0;

void setup() {
  Serial.begin(115200);
  while (!Serial && millis() < 2500);

  Serial.println("\n--- TACTICAL RESCUER ALPHA INITIALIZING ---");

  pinMode(BTN_HAZARD, INPUT_PULLUP);
  pinMode(BTN_MEDICAL, INPUT_PULLUP);
  pinMode(BTN_SOS, INPUT_PULLUP);
  pinMode(BTN_REGION, INPUT_PULLUP);

  Wire.begin(I2C_SDA, I2C_SCL);
  Wire.setClock(100000);

  // 1. Initialize MPU6050
  if (mpu.begin(0x68, &Wire)) {
    Serial.println("[OK] MPU6050 motion sensor active at 0x68.");
    mpu.setAccelerometerRange(MPU6050_RANGE_8_G);
    mpu.setGyroRange(MPU6050_RANGE_500_DEG);
    mpu.setFilterBandwidth(MPU6050_BAND_21_HZ);
    mpuAvailable = true;
  } else {
    Serial.println("[INFO] MPU6050 not detected. Defaulting motion to STABLE.");
  }

  // 2. Initialize MAX30102
  if (particleSensor.begin(Wire, I2C_SPEED_STANDARD)) {
    Serial.println("[OK] MAX30102 pulse oximeter active at 0x57.");
    particleSensor.setup(0x1F, 4, 2, 100, 411, 4096); // Red+IR mode, 100 SPS
    particleSensor.setPulseAmplitudeRed(0x1F);
    particleSensor.setPulseAmplitudeIR(0x1F);
    maxAvailable = true;
  } else {
    Serial.println("[WARN] MAX30102 not detected. Vitals will default to 0.");
  }

  // 3. Initialize SX1278 LoRa
  LoRa.setPins(LORA_SS, LORA_RST, LORA_DIO0);
  if (!LoRa.begin(LORA_FREQ)) {
    Serial.println("[FAIL] SX1278 initialization failed. Check wiring!");
    while (1) delay(1000);
  }

  LoRa.setSpreadingFactor(7);
  LoRa.setSignalBandwidth(125E3);
  LoRa.setCodingRate4(5);
  LoRa.setSyncWord(0x12);
  LoRa.setTxPower(17);

  Serial.println("[OK] SX1278 LoRa online at 433 MHz.");
}

void loop() {
  // 1. Button Debounce & Edge Triggering
  if (millis() - lastDebounceTime > DEBOUNCE_DELAY) {
    bool rawHazard  = digitalRead(BTN_HAZARD);
    bool rawMedical = digitalRead(BTN_MEDICAL);
    bool rawSos     = digitalRead(BTN_SOS);
    bool rawRegion  = digitalRead(BTN_REGION);

    if (lastBtnHazardState == HIGH && rawHazard == LOW) {
      hazardActive = !hazardActive;
      Serial.printf("[BTN] Hazard: %s\n", hazardActive ? "YES" : "NO");
      lastDebounceTime = millis();
    }
    lastBtnHazardState = rawHazard;

    if (lastBtnMedicalState == HIGH && rawMedical == LOW) {
      medicalNeeded = !medicalNeeded;
      Serial.printf("[BTN] Medical: %s\n", medicalNeeded ? "YES" : "NO");
      lastDebounceTime = millis();
    }
    lastBtnMedicalState = rawMedical;

    if (lastBtnSosState == HIGH && rawSos == LOW) {
      sosActive = !sosActive;
      Serial.printf("[BTN] SOS: %s\n", sosActive ? "ENGAGED" : "NORMAL");
      lastDebounceTime = millis();
    }
    lastBtnSosState = rawSos;

    if (lastBtnRegionState == HIGH && rawRegion == LOW) {
      regionClear = !regionClear;
      Serial.printf("[BTN] Region: %s\n", regionClear ? "CLEAR" : "IN PROGRESS");
      lastDebounceTime = millis();
    }
    lastBtnRegionState = rawRegion;
  }

  // 2. Serial Console Commands Fallback
  while (Serial.available()) {
    char ch = Serial.read();
    if (ch == 'h' || ch == 'H') hazardActive = !hazardActive;
    else if (ch == 'm' || ch == 'M') medicalNeeded = !medicalNeeded;
    else if (ch == 's' || ch == 'S') sosActive = !sosActive;
    else if (ch == 'r' || ch == 'R') regionClear = !regionClear;
  }

  // 3. Motion / Fall Detection
  if (mpuAvailable) {
    sensors_event_t a, g, temp;
    mpu.getEvent(&a, &g, &temp);
    float totalAcc = sqrt(sq(a.acceleration.x) + sq(a.acceleration.y) + sq(a.acceleration.z));
    if (totalAcc < 3.0 || totalAcc > 25.0) fallDetected = true;
    else if (totalAcc >= 7.5 && totalAcc <= 12.0) fallDetected = false;
  }

  // 4. Real-Time MAX30102 Heart Rate & SpO2 Acquisition
  if (maxAvailable) {
    long irValue  = particleSensor.getIR();
    long redValue = particleSensor.getRed();

    if (irValue < 50000) {
      // No finger / skin contact detected
      liveHeartRate = 0;
      liveSpo2 = 0;
    } else {
      // Detect heartbeat peak on IR channel
      if (checkForBeat(irValue)) {
        long delta = millis() - lastBeat;
        lastBeat = millis();
        beatsPerMinute = 60.0f / (delta / 1000.0f);

        if (beatsPerMinute > 30.0f && beatsPerMinute < 210.0f) {
          rates[rateSpot++] = (byte)beatsPerMinute;
          rateSpot %= RATE_SIZE;

          int beatAvg = 0;
          for (byte x = 0; x < RATE_SIZE; x++) beatAvg += rates[x];
          liveHeartRate = beatAvg / RATE_SIZE;
        }
      }

      // Ratio-of-ratios SpO2 estimation (clamped to physiological 85-100%)
      if (redValue > 10000) {
        float ratio = (float)redValue / (float)irValue;
        int estSpo2 = (int)(110.0f - 12.0f * ratio);
        liveSpo2 = constrain(estSpo2, 85, 100);
      }
    }
  }

  // 5. Periodic Packet Transmission
  if (millis() - lastTelemetryTx >= TX_INTERVAL) {
    lastTelemetryTx = millis();

    StaticJsonDocument<384> doc;
    doc["rescuerId"]      = "Rescuer Alpha";
    doc["hopCount"]       = 0;
    doc["heartRate"]      = liveHeartRate;
    doc["spo2"]           = liveSpo2;
    doc["motion"]         = fallDetected ? "FALL_DETECTED" : "STABLE";
    doc["sos"]            = sosActive ? 1 : 0;
    doc["hazard"]         = hazardActive ? "YES (Warning)" : "NO (Clear)";
    doc["regionStatus"]   = regionClear ? "CLEAR" : "IN PROGRESS";
    doc["medicalSupport"] = medicalNeeded ? "YES" : "NO";
    doc["lat"]            = GPS_LAT;
    doc["lng"]            = GPS_LNG;

    char txBuffer[384];
    serializeJson(doc, txBuffer);

    LoRa.beginPacket();
    LoRa.print(txBuffer);
    LoRa.endPacket();

    Serial.printf("[TX] %s\n", txBuffer);
  }
}