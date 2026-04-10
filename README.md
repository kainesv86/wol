# ESP32 Telegram Wake-on-LAN Bot

This project turns an ESP32 into a Telegram bot that can wake up computers in your local network using Wake-on-LAN.

## 1. What This Project Does

- Connects to WiFi and automatically reconnects if disconnected.
- Fetches device list from a REST API.
- Shows device menu via Telegram inline keyboard.
- Receives wake commands from Telegram and sends WOL magic packets.
- Restricts bot control to one configured Telegram group chat ID.

## 2. Architecture Overview

- Main firmware: [src/main.cpp](src/main.cpp)
- PlatformIO config: [platformio.ini](platformio.ini)
- Build-time .env loader: [scripts/load_env.py](scripts/load_env.py)
- Auto-generated config header: [include/generated_env_config.h](include/generated_env_config.h)

Flow:

1. ESP32 connects to WiFi.
2. Bot polls Telegram updates periodically.
3. On /menu, firmware calls the API to fetch devices.
4. On /wake <device_name> or Wake button click, firmware sends a WOL broadcast packet (default port 9).

## 3. Required Hardware and Software

Hardware:

- ESP32 Dev Module (current board is esp32dev)
- USB data cable
- Target computer in the same LAN as ESP32

Software:

- VS Code
- PlatformIO IDE extension
- Python virtual environment with local PlatformIO CLI in .venv

## 4. Project Configuration

### 4.1 .env

The [ .env ](.env) file is read at build time. Fill in all required values:

```env
# ESP32 WiFi
WIFI_SSID=your_ssid
WIFI_PASSWORD=your_password

# Telegram Bot
TELEGRAM_BOT_TOKEN=123456:abc...
ALLOWED_GROUP_CHAT_ID=-100xxxxxxxxxx

# API
DEVICES_API_URL=https://your-api/devices

# WOL / device settings
WOL_PORT=9
LED_PIN=2
MAX_DEVICES=20
```

Notes:

- .env is ignored by git in [.gitignore](.gitignore).
- Build will fail early with a clear error if required keys are missing.

### 4.2 platformio.ini

Current settings in [platformio.ini](platformio.ini):

- Board: esp32dev
- Upload port: auto-detected unless you set one explicitly
- Monitor speed: 115200
- Extra script: pre:scripts/load_env.py

If you need to pin a port manually, run `./.venv/Scripts/pio.exe device list` and set `upload_port` to the detected COM port.

## 5. How to Run

You can use either PlatformIO UI or VS Code tasks.

### 5.1 VS Code Tasks (recommended)

- ESP32: Build
- ESP32: Upload
- ESP32: Monitor

### 5.2 PlatformIO UI

- Build (check icon)
- Upload (arrow icon)
- Monitor (plug icon)

## 6. Supported Telegram Commands

In the group that matches ALLOWED_GROUP_CHAT_ID:

- /start: show welcome message
- /menu: fetch and display device menu
- /wake <device_name>: send WOL for the specified device
- wake <device_name>, bat <device_name>, mo <device_name>: plain-text wake commands
- <device_name>: if the message exactly matches a known device name, firmware sends WOL immediately

If device name is invalid, bot will respond with not found.

Important for group chats:

- If the bot only reacts to slash commands and ignores normal messages, disable BotFather privacy mode with `/setprivacy` for this bot.
- Without that Telegram setting, firmware cannot read ordinary group chat messages continuously.

## 7. Expected /devices API Format

Firmware expects a JSON array response, for example:

```json
[
  { "name": "LivingRoom-PC", "mac": "AA:BB:CC:DD:EE:FF" },
  { "name": "NAS-Server", "mac": "11:22:33:44:55:66" }
]
```

## 8. Quick Verification After Deployment

1. Open serial monitor at 115200.
2. Verify WiFi connected log and local IP output.
3. Send /menu in Telegram group.
4. Trigger wake for one device in the list.

## 9. Common Issues

- Upload failed:
  - Check COM port.
  - Check USB cable supports data.
- Bot not responding:
  - Verify TELEGRAM_BOT_TOKEN and ALLOWED_GROUP_CHAT_ID.
  - Verify ESP32 has internet access.
- /menu does not show devices:
  - Verify DEVICES_API_URL and JSON response format.
- WOL does not wake target machine:
  - Verify MAC address.
  - Verify Wake-on-LAN is enabled in BIOS/UEFI and OS.
  - Verify ESP32 and target are in same LAN/broadcast domain.

## 10. Security Notes

- Never commit .env to repository.
- Rotate Telegram token immediately if exposed.
- Restrict control using ALLOWED_GROUP_CHAT_ID.
