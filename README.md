# Aether-Link: Subterranean Rescue Telemetry, Adaptive LoRa & Embedded DSP Suite

An end-to-end embedded systems, wireless protocol, and cloud telemetry engineering stack designed for GPS- and cellular-denied subterranean rescue operations (caves, mines, tunnels, and collapsed structures). The repository integrates three interdependent subsystems spanning real-time deterministic ARM Cortex-M4 signal processing, closed-loop sub-GHz LoRa link adaptation, and multi-hop cloud command telemetry.

---

## System Architecture Overview

```text
[Wearable Rescuer Node] ──(433 MHz LoRa, hop=0)──► [LoRa Mesh Relay Node] ──(hop=1, RSSI tagged)──┐
   │  • ESP32 + SX1278                                                                           ▼
   │  • MAX30102 (HR / SpO2)                                                         [Surface MQTT Gateway]
   │  • MPU-6050 (IMU Fall Detect)                                                      │  • ESP32 + SX1278
   │  • 4x Tactical Status Buttons                                                      │  • Wi-Fi + TLS (Port 8883)
   └─────────────────────────(Direct Path, hop=0)───────────────────────────────────────┘
                                                                                        │
                                                                                        ▼
                                                                              [HiveMQ Cloud Broker]
                                                                                        │
                                                                                        ▼
                                                                          [Node-RED Base Station Engine]
                                                                            ├──► Live Leaflet Sector Map & UI
                                                                            ├──► AWS DynamoDB (Time-Series Audit)
                                                                            └──► AWS SNS (Edge-Triggered Alerts)
