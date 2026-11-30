# Secure OTA Firmware Distribution Server

This directory contains the Windows host firmware distribution server and cryptographic key management utilities for the Secure OTA Firmware-Update Gateway architecture.

## Overview
- **`generate_keys_and_manifest.py`**: Generates ECDSA P-256 key pair, signs canonical manifest metadata, and generates `manifest.json`, `manifest.sig`, and `ec_public_key.h`.
- **`server.py`**: Python 3 HTTP server hosting manifest and ESP32 binary.
- **`config.json`**: Server configuration settings.
- **`firmware/`**: Directory containing `esp32_app.bin`, `manifest.json`, `manifest.sig`.

## How to Run

### 1. Build & Copy ESP32 Firmware
Build the ESP32 application (`SecureOTA_ESP32.bin`) and copy it to `firmware/esp32_app.bin`:
```powershell
copy C:\ESPProjects\SecureOTA_ESP32\build\SecureOTA_ESP32.bin C:\firmware_server\firmware\esp32_app.bin
```

### 2. Generate Keys and Sign Manifest
Run the manifest generation script using ESP-IDF or Anaconda Python:
```powershell
& "C:\Espressif\tools\python\v5.5.5\venv\Scripts\python.exe" C:\firmware_server\generate_keys_and_manifest.py 2
```

### 3. Start Firmware HTTP Server
Start the HTTP server on port 8080:
```powershell
& "C:\Espressif\tools\python\v5.5.5\venv\Scripts\python.exe" C:\firmware_server\server.py --port 8080
```

## Windows Firewall Requirements
Ensure inbound HTTP traffic on TCP port 8080 is permitted through Windows Firewall:
```powershell
New-NetFirewallRule -DisplayName "Secure OTA Gateway HTTP Server" -Direction Inbound -LocalPort 8080 -Protocol TCP -Action Allow
```

## Network IP Discovery
Discover laptop LAN IP address:
```powershell
ipconfig
```
Configure this IP address in the SiWx917 gateway configuration (`prj.conf` / `main.c`).
