# Secure OTA Firmware-Update Gateway: Demo Guide

SiWx917 (Zephyr) gateway downloads a signed firmware manifest + image from a laptop HTTP server, verifies it (ECDSA P-256 signature, SHA-256, anti-rollback), then sends the image to an ESP32 over BLE. The ESP32 verifies it again, switches to its OTA partition, and reboots on the new version.

## 1. What goes where

| Item | Goes on | File / folder | How |
|---|---|---|---|
| SiWx917 network-processor (NWP) firmware | SiWx917 board (one time only) | `siwx917_nwp_firmware\SiWG917-B.2.15.5.3.0.1.rps` | `commander flash <file>` |
| Gateway application | SiWx917 board | `gateway_build\zephyr.rps` (built in `C:\zephyrproject\build\secure_ota_gateway`) | `west flash` |
| ESP32 starting image (v1.0.0, "fixed") | ESP32 DevKit V1 (`factory` partition) | `esp32_project\build_fixed\` (bootloader, partition table, `SecureOTA_ESP32.bin`) | `idf.py -p COM7 -B build_fixed flash` |
| Update payload (v2.0.0) | NOT flashed. Served over HTTP | `firmware_server\firmware\esp32_app.bin` + `manifest.json` + `manifest.sig` | `server.py` serves it to the gateway |

**Never flash the v2.0.0 payload (or anything from a `build_v2` folder) to the ESP32.** The ESP32 must start at 1.0.0 so the demo shows it change to 2.0.0.

The SiWx917 NWP firmware is already on the board. Reflash it only if the boot log shows `Unexpected NWP firmware version` or `NWP device not ready`.

## 2. Hardware and network

- Gateway: SiWx917 Dev Kit (BRD2605A, SiWG917M111MGTBA), serial COM13.
- Target: ESP32 DevKit V1 (ESP32-D0WD-V3), serial COM7. Place it within about a metre of the gateway.
- Wi-Fi: the SiWx917 supports **2.4 GHz only**. The gateway joins the phone hotspot `OPPO A59 5G` (set to 2.4 GHz). Credentials live in `gateway_source\src\wifi_manager.h` (do not share this file).
- The laptop must be on the same hotspot. **The hotspot can give the laptop a different address each session.** The gateway has the laptop address compiled into `gateway_source\src\firmware_client.h` (`DEFAULT_SERVER_IP`, port 8080). Last working value: `10.199.143.169`. Check with `ipconfig` (Wi-Fi adapter, IPv4). If it differs, edit the header, rebuild and reflash the gateway (section 4).
- Firewall: inbound TCP 8080 must be allowed (rule "Secure OTA Gateway HTTP Server" already exists).

## 3. Server (laptop)

Folder: `firmware_server`. Files served: `/manifest.json`, `/manifest.sig`, `/firmware/esp32_app.bin`.

Start it and leave the window open:

```powershell
& "C:\Espressif\tools\python\v5.5.5\venv\Scripts\python.exe" C:\firmware_server\server.py --port 8080
```

The banner must show the same laptop IP as `DEFAULT_SERVER_IP`. Manifest: target `ESP32_DEVKIT_V1`, version 2 (`2.0.0`), size 714976 bytes.

Payload check (proven run used SHA-256 `EBFD8CC93FD95812D8D754B4C11796A6231EAED91EFADFD015142C2C72775565`):

```powershell
Get-FileHash C:\firmware_server\firmware\esp32_app.bin -Algorithm SHA256
Select-String C:\firmware_server\firmware\manifest.json -Pattern '"sha256"|"size"|"version"'
```

The hash of the file and the `sha256` in the manifest must be identical. Never regenerate the keys (`keys\`): the gateway has the public key compiled in (`ec_public_key.h`) and would reject the manifest.

**Known limitation of the proven payload:** that v2.0.0 image was built from the older ESP32 code, so after the update the ESP32 runs 2.0.0 but does not advertise over BLE. The update itself is unaffected. A cleaner payload (built from the fixed source at version 2.0.0) is optional.

## 4. Flash commands (you run these; nothing here is run automatically)

### SiWx917 gateway application (only the SiWx917 connected)

```powershell
cd C:\zephyrproject; .\.venv\Scripts\Activate.ps1
$env:PATH += ";C:\SiliconLabs\SimplicityStudio\v5\developer\adapter_packs\commander"
west flash -d C:\zephyrproject\build\secure_ota_gateway
```

Activate the environment first: activation resets PATH and would remove Commander. Expected end of output: `Flashing completed successfully!`

To rebuild first (needed after any source change):

```powershell
west build -b siwx917_dk2605a/siwg917m111mgtba -d C:\zephyrproject\build\secure_ota_gateway C:\zephyrproject\apps\secure_ota_gateway
```

### SiWx917 NWP firmware (only if needed)

```powershell
& "C:\SiliconLabs\SimplicityStudio\v5\developer\adapter_packs\commander\commander.exe" flash "C:\zephyrproject\modules\hal\silabs\zephyr\blobs\wiseconnect\connectivity_firmware\standard\SiWG917-B.2.15.5.3.0.1.rps"
```

### ESP32 (reset to v1.0.0 before each demo run)

```powershell
. "C:\Espressif\tools\Microsoft.v5.5.5.PowerShell_profile.ps1"
cd C:\ESPProjects\SecureOTA_ESP32
idf.py -p COM7 erase-otadata
idf.py -p COM7 -B build_fixed flash
idf.py -p COM7 -B build_fixed monitor
```

`erase-otadata` clears the boot record so the ESP32 boots `factory` (1.0.0) again after an earlier update. Press the **EN** button on the ESP32 and confirm:

- `Running partition: 'factory'`
- `Firmware Version: 1.0.0 (Build Version: 1)`
- `BLE Advertising started successfully`

Note: the ESP32 remembers a minimum allowed version in NVS (it showed `Min Allowed Version: 2` after the first update). Version 2 manifests were still accepted afterwards. If a repeat run is rejected with a rollback status, tell the person helping you; the fix is to also erase NVS.

## 5. Demo sequence

1. Hotspot on (2.4 GHz). Laptop connected to it. Run `ipconfig` and confirm the IP matches `DEFAULT_SERVER_IP`.
2. Start the server (section 3). Keep the window visible.
3. Reset the ESP32 to 1.0.0 (section 4) and leave its monitor open (COM7, 115200).
4. Open the gateway monitor (COM13, 115200):

```powershell
python -m serial.tools.miniterm COM13 115200
```

5. Press reset on the SiWx917 and don't touch anything. The transfer takes about a minute.

## 6. What a successful run looks like

Gateway (COM13):

- `Connected to Access Point successfully!` and `DHCP IP Address Obtained` (first attempt may fail and retry. The log shows `attempt 2/4`, which is normal).
- `[HTTP] Connected successfully!`, `Manifest Parsed successfully ... Version=2, Size=714976`
- `ECDSA P-256 Signature verification SUCCESSFUL`, `Manifest authenticated successfully!`
- `Target device found by name! Name: 'SecureOTA_ESP32'`, `ATT MTU = 247`, three handles discovered, `Status subscription active (err 0)`
- `Target accepted OTA START command!`, then progress up to `714976 / 714976`, `SHA-256 verified SUCCESSFUL!`, `ESP32 accepted FINISH`, `UPDATE_COMPLETE [SUCCESS]`
- (Progress percentage prints as `*float*%` in the current build. This is cosmetic.)

Server window: `[HTTP GET] /manifest.json` and `/firmware/esp32_app.bin` from the gateway's address, `Successfully sent 714976 bytes`.

ESP32 (COM7), the actual proof:

- `OTA_START ... validation passed for version 2 (714976 bytes)`, writing to `ota_0`
- `Final firmware SHA-256 integrity check PASSED!`
- `Boot partition set to 'ota_0'. OTA image activated!`, then a reboot
- New boot: `Running partition: 'ota_0'` and `Firmware Version: 2.0.0 (Build Version: 2)`

The gateway's success banner alone is not proof. The ESP32's own log is.

## 7. Troubleshooting

| Symptom | Likely cause / action |
|---|---|
| `[HTTP] Connection failed: 116` | Laptop IP changed (compare `ipconfig` with `DEFAULT_SERVER_IP`), server not running, or firewall. One earlier run timed out with the correct address and worked on the next try, so retry once. |
| `Wi-Fi ... attempt 1/4` fails then succeeds | Normal. The retry logic handles it. |
| `Target device scan timeout` | ESP32 not advertising (check its log for `BLE Advertising started successfully`), too far away, or something else is connected to it. Close BLE apps on phones. |
| `commander not found` in `west flash` | Add Commander to PATH after activating the venv. |
| ESP32 boots `ota_0` / 2.0.0 before the demo | Run `idf.py -p COM7 erase-otadata`, then flash `build_fixed`. |
| `Unexpected NWP firmware version` | Flash the NWP `.rps` (section 4). |
| Repeating `BT_HCI ... rsn 0x13` warnings on the ESP32 | Another BLE device nearby keeps trying to connect. Harmless here. |

## 8. Notes on sharing this folder

`wifi_manager.h` (Wi-Fi password) and `firmware_server\keys\private_key.pem` (manifest signing key) are inside the project copy. If the folder syncs to OneDrive or is shared, remove or protect those two files first.
