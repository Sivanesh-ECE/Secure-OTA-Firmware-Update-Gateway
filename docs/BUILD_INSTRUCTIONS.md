# Build Instructions V2.0

## 1. Prerequisites
- **Zephyr RTOS Toolchain:** `C:\zephyrproject\.venv` (West 1.5.0, Python 3.12.10)
- **ESP-IDF Toolchain:** `C:\esp\v5.5.5\esp-idf` with PowerShell environment script at `C:\Espressif\tools\Microsoft.v5.5.5.PowerShell_profile.ps1`
- **Simplicity Commander (for SiWx917):** `C:\SiliconLabs\SimplicityStudio\v5\developer\adapter_packs\commander`

---

## 2. Compiling the ESP32 Target Firmware

```powershell
# Open PowerShell and activate ESP-IDF environment
. "C:\Espressif\tools\Microsoft.v5.5.5.PowerShell_profile.ps1"
cd "C:\Users\Bapitha Gnanasekar\OneDrive\Desktop\sivanesh project\silicon lab kit board(Minee)\secure ota update gateway v2\esp32_project"

# Build using out-of-tree build directory to avoid Windows MAX_PATH limitations
idf.py -B C:\build_esp32_v2 build
```

Output Binary: `C:\build_esp32_v2\SecureOTA_ESP32.bin`

---

## 3. Compiling the SiWx917 Gateway Firmware

```powershell
cd C:\zephyrproject
.\.venv\Scripts\Activate.ps1
$env:PATH += ";C:\SiliconLabs\SimplicityStudio\v5\developer\adapter_packs\commander"

# Sync V2 sources into zephyr workspace
Copy-Item "C:\Users\Bapitha Gnanasekar\OneDrive\Desktop\sivanesh project\silicon lab kit board(Minee)\secure ota update gateway v2\gateway_source\src\*" "C:\zephyrproject\apps\secure_ota_gateway\src\" -Force

# Build Gateway App
west build -p auto -b siwx917_dk2605a/siwg917m111mgtba apps\secure_ota_gateway
```

Output Binary: `C:\zephyrproject\build\zephyr\zephyr.elf`

---

## 4. Running Host-Side Automated Tests

```powershell
& "C:\Espressif\tools\python\v5.5.5\venv\Scripts\python.exe" -m unittest discover -s "C:\Users\Bapitha Gnanasekar\OneDrive\Desktop\sivanesh project\silicon lab kit board(Minee)\secure ota update gateway v2\tests" -p "test_*.py"
```
All 24 test cases across cryptographic signature verification and BLE protocol sequencing must pass.
