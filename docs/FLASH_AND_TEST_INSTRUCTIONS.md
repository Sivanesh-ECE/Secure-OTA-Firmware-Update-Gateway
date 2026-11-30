# Safe Flashing & Demonstration Test Guide V2.0

> [!CAUTION]
> In adherence to Rule #10, **NEVER flash hardware automatically**. Follow these manual verification commands when ready to flash physical devices.

---

## 1. Connecting the Hardware & Verifying Serial Ports

Check detected serial devices in PowerShell:
```powershell
Get-PnpDevice -Class Ports -Status OK | Select-Object FriendlyName, InstanceId
```
- Typical ESP32 CP210x Port: `COM7`
- Typical SiWx917 J-Link Port: `COM13`

---

## 2. Flashing the ESP32 Initial Firmware (COM7)

```powershell
. "C:\Espressif\tools\Microsoft.v5.5.5.PowerShell_profile.ps1"

# 1. Erase OTA partition metadata to start fresh in ota_0
idf.py -p COM7 -B C:\build_esp32_v2 erase-otadata

# 2. Flash application, bootloader, and partition table
idf.py -p COM7 -B C:\build_esp32_v2 flash

# 3. Monitor initial boot log
idf.py -p COM7 -B C:\build_esp32_v2 monitor
```

---

## 3. Flashing the SiWx917 Gateway (COM13)

Ensure NWP co-processor firmware (`siwx917_nwp_firmware\SiWG917-B.2.15.5.3.0.1.rps`) remains flashed on the board.

```powershell
cd C:\zephyrproject
.\.venv\Scripts\Activate.ps1
$env:PATH += ";C:\SiliconLabs\SimplicityStudio\v5\developer\adapter_packs\commander"

west flash -d C:\zephyrproject\build\secure_ota_gateway
```

Monitor gateway console:
```powershell
python -m serial.tools.miniterm COM13 115200
```

---

## 4. Starting the Firmware Distribution Server

```powershell
& "C:\Espressif\tools\python\v5.5.5\venv\Scripts\python.exe" "C:\Users\Bapitha Gnanasekar\OneDrive\Desktop\sivanesh project\silicon lab kit board(Minee)\secure ota update gateway v2\firmware_server\server.py" --port 8080
```
Note the printed LAN IP address (e.g. `10.x.x.x`). Ensure `DEFAULT_SERVER_IP` in `gateway_source/src/firmware_client.h` matches your host IP before compiling the gateway.
