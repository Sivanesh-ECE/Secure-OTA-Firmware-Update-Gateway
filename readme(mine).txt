Here are the four commands, in order. Each one chains the exact commands we’ve already run, so I’m not adding anything new.

1. ESP32 back to v1.0.0 (ESP-IDF PowerShell):

powershell
. "C:\Espressif\tools\Microsoft.v5.5.5.PowerShell_profile.ps1"; cd C:\ESPProjects\SecureOTA_ESP32; idf.py -p COM7 erase-otadata; idf.py -p COM7 -B build_fixed flash

2. Flash the SiWx917 gateway (new PowerShell, only the SiWx917 connected):

powershell
cd C:\zephyrproject; .\.venv\Scripts\Activate.ps1; $env:PATH += ";C:\SiliconLabs\SimplicityStudio\v5\developer\adapter_packs\commander"; west flash -d C:\zephyrproject\build\secure_ota_gateway

3. PC server (keep this window open):

powershell
& "C:\Espressif\tools\python\v5.5.5\venv\Scripts\python.exe" C:\firmware_server\server.py --port 8080

4. Watch the gateway, then press its reset button:

powershell
python -m serial.tools.miniterm COM13 115200

Two things to check before step 4. The server banner’s IP must match DEFAULT_SERVER_IP in firmware_client.h (it was 10.199.143.169), since the hotspot can change it. And open the ESP32 monitor (idf.py -p COM7 -B build_fixed monitor) in another window so the demo shows its log too.

Why the NWP is needed, and why it isn’t one of the four commands:

The gateway app never controls the radio itself. All the Wi-Fi and Bluetooth work, joining the hotspot and scanning for the ESP32, runs on the separate NWP core, and that core needs its own firmware to do anything. Without it, you get the October 10 symptoms: NWP device not ready, Bluetooth failing, and Wi-Fi failing, so the gateway can’t fetch the manifest or find the ESP32 at all.

It isn’t in the four commands because it’s already installed on your board. It sits in its own flash area, and flashing the gateway app (step 2) doesn’t erase it. You flash it once per board, and it stays unless the board is fully erased.