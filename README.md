# ezzi54 DNS Monitor Server
   for education only  Use it at your own risk. I disclaim any responsibility for any misuse of the tool.

ESP32-S3 DNS Server that displays all requested domains via USB Serial.

## Features
- DNS Server on port 53
- Serial output with timestamps
- WiFi credentials stored in flash
- Auto-reconnect
- Commands: reset, status, help

## Requirements
- ESP32-S3 board
- Arduino IDE with ESP32 board package
- USB OTG cable + Serial Monitor app

## Setup
1. Flash the code to ESP32-S3.
2. Open Serial Monitor (115200 baud).
3. Enter your WiFi SSID and password when prompted.
4. Set your router's DNS to the ESP32 IP (shown on Serial).
5. Watch the domains appear in real-time.

## Security
- Do NOT hardcode WiFi credentials.
- Credentials are stored in ESP32 flash (Preferences).
