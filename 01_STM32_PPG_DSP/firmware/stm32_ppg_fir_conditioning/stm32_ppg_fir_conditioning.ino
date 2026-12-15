#include <Wire.h>

#define MAX30102_ADDR 0x57
#define MPU_ADDR      0x68
#define Telemetry     Serial2

// ---------------------------------------------------------------------------
// 29-Tap FIR Bandpass Filter (fs = 50 Hz, Passband 0.5 Hz - 3.5 Hz)
// ---------------------------------------------------------------------------
#define NUM_TAPS 29
const float fir_coeffs[NUM_TAPS] = {
  -0.0051f, -0.0084f, -0.0112f, -0.0098f,  0.0000f,  0.0202f,  0.0489f,
   0.0798f,  0.1042f,  0.1146f,  0.1042f,  0.0798f,  0.0489f,  0.0202f,
   0.0000f, -0.0098f, -0.0112f, -0.0084f, -0.0051f,  0.0000f,  0.0051f,
   0.0084f,  0.1146f,  0.0098f,  0.0000f, -0.0098f, -0.0112f, -0.0084f, -0.0051f
};
float fir_hist[NUM_TAPS] = {0};

float apply_filter(float val) {
  for (int i = NUM_TAPS - 1; i > 0; i--) {
    fir_hist[i] = fir_hist[i - 1];
  }
  fir_hist[0] = val;
  float sum = 0.0f;
  for (int i = 0; i < NUM_TAPS; i++) {
    sum += fir_coeffs[i] * fir_hist[i];
  }
  return sum;
}

void writeRegister8(uint8_t address, uint8_t reg, uint8_t value) {
  Wire.beginTransmission(address);
  Wire.write(reg);
  Wire.write(value);
  Wire.endTransmission(true);
}

float prev_raw = 0.0f;
float prev_hp  = 0.0f;
unsigned long last_sample_time = 0;

void setup() {
  Telemetry.begin(115200);
  delay(500);
  Wire.begin();
  Wire.setClock(100000);

  // 1. Wake MPU6050
  writeRegister8(MPU_ADDR, 0x6B, 0x00);

  // 2. Hardware Reset & Configure MAX30102
  // 2. Hardware Reset & Configure MAX30102
  writeRegister8(MAX30102_ADDR, 0x09, 0x40); // Reset
  delay(100);
  writeRegister8(MAX30102_ADDR, 0x04, 0x00); // Write Ptr
  writeRegister8(MAX30102_ADDR, 0x05, 0x00); // Overflow Ptr
  writeRegister8(MAX30102_ADDR, 0x06, 0x00); // Read Ptr
  
  // Sample Average = 1, FIFO roll-over enabled (prevents buffer lockup)
  writeRegister8(MAX30102_ADDR, 0x08, 0x10); 
  
  // SpO2 Mode (Red + IR active)
  writeRegister8(MAX30102_ADDR, 0x09, 0x03); 
  
  // 0x23 = 50 Samples/sec, 411us pulse width (18-bit resolution)
  // Matches our 20ms STM32 polling rate exactly!
  writeRegister8(MAX30102_ADDR, 0x0A, 0x23); 

  // Moderate LED Currents (~15-20 mA) to prevent optical ceiling saturation
  writeRegister8(MAX30102_ADDR, 0x0C, 0x1F); // Red LED
  writeRegister8(MAX30102_ADDR, 0x0D, 0x1F); // IR LED

  Telemetry.println("Raw_HP,FIR_Filtered,Accel_Z,BPM");
}

void loop() {
  if (millis() - last_sample_time >= 20) { // 50 Hz loop
    last_sample_time = millis();

    // Read MAX30102 FIFO
    Wire.beginTransmission(MAX30102_ADDR);
    Wire.write(0x07);
    Wire.endTransmission(false);
    Wire.requestFrom((uint8_t)MAX30102_ADDR, (uint8_t)6);

    uint32_t raw_red = 0;
    uint32_t raw_ir  = 0;

    if (Wire.available() == 6) {
      raw_red = ((uint32_t)Wire.read() << 16) | ((uint32_t)Wire.read() << 8) | Wire.read();
      raw_red &= 0x03FFFF;
      raw_ir  = ((uint32_t)Wire.read() << 16) | ((uint32_t)Wire.read() << 8) | Wire.read();
      raw_ir  &= 0x03FFFF;
    }

    // Read MPU6050 Accel-Z
    Wire.beginTransmission(MPU_ADDR);
    Wire.write(0x3F);
    Wire.endTransmission(false);
    Wire.requestFrom((uint8_t)MPU_ADDR, (uint8_t)2);
    int16_t accel_raw = 0;
    if (Wire.available() == 2) {
      accel_raw = (int16_t)((Wire.read() << 8) | Wire.read());
    }
    float accel_g = accel_raw / 16384.0f;

    // Filter Pipeline
    if (raw_ir > 10000) {
      // 1. High-pass filter for DC baseline removal
      float hp_sample = (float)raw_ir - prev_raw + 0.95f * prev_hp;
      prev_raw = raw_ir;
      prev_hp  = hp_sample;

      // 2. 29-Tap FIR Bandpass
      float filtered = apply_filter(hp_sample);

      // Output CSV row
      Telemetry.print(hp_sample, 2);
      Telemetry.print(",");
      Telemetry.print(filtered, 2);
      Telemetry.print(",");
      Telemetry.print(accel_g, 2);
      Telemetry.print(",");
      Telemetry.println("75.0"); // Placeholder BPM (heart rate computed offline via FFT)
    } else {
      Telemetry.println("0.0,0.0,1.0,0.0");
    }
  }
}