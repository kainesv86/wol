#include <Arduino.h>
#include <ArduinoJson.h>
#include <HTTPClient.h>
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <WiFiUdp.h>
#include <UniversalTelegramBot.h>

#include "generated_env_config.h"

#ifndef ENV_LED_PIN
#define ENV_LED_PIN 2
#endif

#ifndef ENV_WIFI_SSID
#define ENV_WIFI_SSID ""
#endif

#ifndef ENV_WIFI_PASSWORD
#define ENV_WIFI_PASSWORD ""
#endif

#ifndef ENV_TELEGRAM_BOT_TOKEN
#define ENV_TELEGRAM_BOT_TOKEN ""
#endif

#ifndef ENV_DEVICES_API_URL
#define ENV_DEVICES_API_URL ""
#endif

#ifndef ENV_ALLOWED_GROUP_CHAT_ID
#define ENV_ALLOWED_GROUP_CHAT_ID ""
#endif

#ifndef ENV_WOL_PORT
#define ENV_WOL_PORT 9
#endif

#ifndef ENV_MAX_DEVICES
#define ENV_MAX_DEVICES 20
#endif

static const int LED_PIN = ENV_LED_PIN;
static const char *WIFI_SSID = ENV_WIFI_SSID;
static const char *WIFI_PASSWORD = ENV_WIFI_PASSWORD;
static const char *TELEGRAM_BOT_TOKEN = ENV_TELEGRAM_BOT_TOKEN;
static const char *DEVICES_API_URL = ENV_DEVICES_API_URL;
static const char *ALLOWED_GROUP_CHAT_ID = ENV_ALLOWED_GROUP_CHAT_ID;
static const uint16_t WOL_PORT = (uint16_t)ENV_WOL_PORT;
static const size_t MAX_DEVICES = (size_t)ENV_MAX_DEVICES;

static unsigned long lastBlinkMs = 0;
static bool ledState = false;
static unsigned long lastReconnectAttemptMs = 0;
static unsigned long lastTelegramPollMs = 0;
static const unsigned long TELEGRAM_POLL_INTERVAL_MS = 250;
static const int TELEGRAM_LONG_POLL_SECONDS = 1;
static const unsigned int TELEGRAM_RESPONSE_TIMEOUT_MS = 1000;

WiFiClientSecure telegramClient;
UniversalTelegramBot bot(TELEGRAM_BOT_TOKEN, telegramClient);
WiFiUDP udp;

struct DeviceEntry
{
  String name;
  String mac;
};

bool isCommand(const String &text, const String &command)
{
  if (text == command)
  {
    return true;
  }

  String withMentionPrefix = command + "@";
  return text.startsWith(withMentionPrefix);
}

void printWifiInfo()
{
  Serial.print("WiFi connected. IP: ");
  Serial.println(WiFi.localIP());
}

bool fetchDevices(DeviceEntry devices[], size_t maxDevices, size_t &count, String &error)
{
  count = 0;
  error = "";

  WiFiClientSecure apiClient;
  apiClient.setInsecure();

  HTTPClient https;
  if (!https.begin(apiClient, DEVICES_API_URL))
  {
    error = "Khong the khoi tao ket noi API.";
    return false;
  }

  const int httpCode = https.GET();
  if (httpCode != HTTP_CODE_OK)
  {
    error = "Loi API. HTTP code: ";
    error += String(httpCode);
    https.end();
    return false;
  }

  const String payload = https.getString();
  https.end();

  JsonDocument doc;
  const DeserializationError jsonError = deserializeJson(doc, payload);
  if (jsonError)
  {
    error = "Khong doc duoc du lieu JSON tu API.";
    return false;
  }

  if (!doc.is<JsonArray>())
  {
    error = "Du lieu API khong dung dinh dang mong doi.";
    return false;
  }

  JsonArray apiDevices = doc.as<JsonArray>();
  for (JsonObject device : apiDevices)
  {
    if (count >= maxDevices)
    {
      break;
    }

    devices[count].name = (const char *)(device["name"] | "Unknown");
    devices[count].mac = (const char *)(device["mac"] | "N/A");
    ++count;
  }

  return true;
}

String buildMenuText(const DeviceEntry devices[], size_t count)
{
  if (count == 0)
  {
    return "Menu trong: khong co thiet bi nao.";
  }

  String menu = "MENU THIET BI\n";
  menu += "-------------\n";
  for (size_t i = 0; i < count; ++i)
  {
    menu += String(i + 1);
    menu += ". ";
    menu += devices[i].name;
    menu += " (";
    menu += devices[i].mac;
    menu += ")\n";
  }

  menu += "\nBam nut Wake ben duoi hoac gui /wake <ten_thiet_bi>.";
  return menu;
}

String buildInlineKeyboard(const DeviceEntry devices[], size_t count)
{
  JsonDocument keyboardDoc;
  JsonArray root = keyboardDoc.to<JsonArray>();

  for (size_t i = 0; i < count; ++i)
  {
    JsonArray row = root.add<JsonArray>();
    JsonObject button = row.add<JsonObject>();
    button["text"] = "Wake " + devices[i].name;
    button["callback_data"] = "/wake " + devices[i].name;
  }

  String keyboardJson;
  serializeJson(root, keyboardJson);
  return keyboardJson;
}

bool parseWakeCommand(const String &text, String &targetName)
{
  if (!text.startsWith("/wake") && !text.startsWith("/wake@"))
  {
    return false;
  }

  int firstSpace = text.indexOf(' ');
  if (firstSpace < 0)
  {
    targetName = "";
    return true;
  }

  targetName = text.substring(firstSpace + 1);
  targetName.trim();
  return true;
}

bool extractWakeTarget(const String &text, String &targetName, bool &explicitCommand)
{
  String trimmed = text;
  trimmed.trim();
  targetName = "";
  explicitCommand = false;

  if (trimmed.length() == 0)
  {
    return false;
  }

  if (parseWakeCommand(trimmed, targetName))
  {
    explicitCommand = true;
    return true;
  }

  String lowered = trimmed;
  lowered.toLowerCase();

  static const char *WAKE_PREFIXES[] = {
      "wake ",
      "bat ",
      "mo ",
      "turn on ",
  };

  for (size_t i = 0; i < (sizeof(WAKE_PREFIXES) / sizeof(WAKE_PREFIXES[0])); ++i)
  {
    const String prefix = WAKE_PREFIXES[i];
    if (lowered.startsWith(prefix))
    {
      targetName = trimmed.substring(prefix.length());
      targetName.trim();
      explicitCommand = true;
      return true;
    }
  }

  targetName = trimmed;
  return true;
}

bool parseMacAddress(const String &macText, uint8_t outMac[6])
{
  int outIndex = 0;
  int nibble = -1;
  for (size_t i = 0; i < macText.length(); ++i)
  {
    char c = macText.charAt(i);
    if (c == ':' || c == '-' || c == ' ')
    {
      continue;
    }

    int value;
    if (c >= '0' && c <= '9')
    {
      value = c - '0';
    }
    else if (c >= 'A' && c <= 'F')
    {
      value = 10 + (c - 'A');
    }
    else if (c >= 'a' && c <= 'f')
    {
      value = 10 + (c - 'a');
    }
    else
    {
      return false;
    }

    if (nibble < 0)
    {
      nibble = value;
    }
    else
    {
      if (outIndex >= 6)
      {
        return false;
      }
      outMac[outIndex++] = (uint8_t)((nibble << 4) | value);
      nibble = -1;
    }
  }

  return outIndex == 6 && nibble < 0;
}

bool sendWakeOnLan(const String &macText)
{
  uint8_t mac[6];
  if (!parseMacAddress(macText, mac))
  {
    return false;
  }

  uint8_t packet[102];
  for (int i = 0; i < 6; ++i)
  {
    packet[i] = 0xFF;
  }

  for (int i = 0; i < 16; ++i)
  {
    memcpy(packet + 6 + (i * 6), mac, 6);
  }

  if (!udp.beginPacket(IPAddress(255, 255, 255, 255), WOL_PORT))
  {
    return false;
  }

  size_t written = udp.write(packet, sizeof(packet));
  bool ok = udp.endPacket();
  return ok && written == sizeof(packet);
}

bool wakeDeviceByName(const String &targetName, String &resultText)
{
  DeviceEntry devices[MAX_DEVICES];
  size_t count = 0;
  String fetchError;
  if (!fetchDevices(devices, MAX_DEVICES, count, fetchError))
  {
    resultText = fetchError;
    return false;
  }

  if (count == 0)
  {
    resultText = "Khong co thiet bi trong danh sach API.";
    return false;
  }

  for (size_t i = 0; i < count; ++i)
  {
    if (devices[i].name.equalsIgnoreCase(targetName))
    {
      bool sent = sendWakeOnLan(devices[i].mac);
      if (!sent)
      {
        resultText = "Khong gui duoc goi WOL cho " + devices[i].name + ".";
        return false;
      }

      resultText = "Da gui WOL cho " + devices[i].name + " (" + devices[i].mac + ").";
      return true;
    }
  }

  resultText = "Khong tim thay thiet bi: " + targetName;
  return false;
}

bool tryWakeDeviceFromText(const String &text, String &resultText, bool &handled)
{
  String targetName;
  bool explicitCommand = false;
  handled = false;

  if (!extractWakeTarget(text, targetName, explicitCommand))
  {
    return false;
  }

  if (targetName.length() == 0)
  {
    if (explicitCommand)
    {
      handled = true;
      resultText = "Dung cu phap: /wake <ten_thiet_bi>";
    }
    return false;
  }

  DeviceEntry devices[MAX_DEVICES];
  size_t count = 0;
  String fetchError;
  if (!fetchDevices(devices, MAX_DEVICES, count, fetchError))
  {
    if (explicitCommand)
    {
      handled = true;
      resultText = fetchError;
    }
    return false;
  }

  for (size_t i = 0; i < count; ++i)
  {
    if (!devices[i].name.equalsIgnoreCase(targetName))
    {
      continue;
    }

    handled = true;
    if (!sendWakeOnLan(devices[i].mac))
    {
      resultText = "Khong gui duoc goi WOL cho " + devices[i].name + ".";
      return false;
    }

    resultText = "Da gui WOL cho " + devices[i].name + " (" + devices[i].mac + ").";
    return true;
  }

  if (explicitCommand)
  {
    handled = true;
    resultText = "Khong tim thay thiet bi: " + targetName;
  }

  return false;
}

void handleTelegramUpdates(int messageCount)
{
  for (int i = 0; i < messageCount; ++i)
  {
    const String chatId = bot.messages[i].chat_id;
    const String text = bot.messages[i].text;
    const String fromName = bot.messages[i].from_name;

    if (chatId != ALLOWED_GROUP_CHAT_ID)
    {
      continue;
    }

    if (bot.messages[i].type == "callback_query")
    {
      bot.answerCallbackQuery(bot.messages[i].query_id, "Dang xu ly...", false);
    }

    Serial.print("Telegram cmd: ");
    Serial.println(text);

    if (isCommand(text, "/start"))
    {
      String welcome = "Xin chao ";
      welcome += fromName.length() ? fromName : "ban";
      welcome += "\nLenh ho tro trong group:\n/menu - xem menu thiet bi";
      bot.sendMessage(chatId, welcome, "");
    }
    else if (isCommand(text, "/menu"))
    {
      DeviceEntry devices[MAX_DEVICES];
      size_t count = 0;
      String fetchError;
      if (!fetchDevices(devices, MAX_DEVICES, count, fetchError))
      {
        bot.sendMessage(chatId, fetchError, "");
        continue;
      }

      const String menuText = buildMenuText(devices, count);
      if (count == 0)
      {
        bot.sendMessage(chatId, menuText, "");
      }
      else
      {
        const String keyboardJson = buildInlineKeyboard(devices, count);
        bot.sendMessageWithInlineKeyboard(chatId, menuText, "", keyboardJson);
      }
    }
    else
    {
      String result;
      bool handled = false;
      tryWakeDeviceFromText(text, result, handled);
      if (handled)
      {
        bot.sendMessage(chatId, result, "");
      }
    }
  }
}

void pollTelegram()
{
  const unsigned long now = millis();
  if (now - lastTelegramPollMs < TELEGRAM_POLL_INTERVAL_MS)
  {
    return;
  }

  lastTelegramPollMs = now;
  int messageCount = bot.getUpdates(bot.last_message_received + 1);
  while (messageCount)
  {
    handleTelegramUpdates(messageCount);
    messageCount = bot.getUpdates(bot.last_message_received + 1);
  }
}

void ensureWifiConnected()
{
  const unsigned long now = millis();
  if (WiFi.status() == WL_CONNECTED)
  {
    return;
  }

  // Retry every 5s to avoid reconnect storm when AP is unavailable.
  if (now - lastReconnectAttemptMs >= 5000)
  {
    lastReconnectAttemptMs = now;
    Serial.println("WiFi disconnected. Reconnecting...");
    WiFi.disconnect();
    WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
  }
}

void setup()
{
  pinMode(LED_PIN, OUTPUT);
  Serial.begin(115200);
  delay(500);

  WiFi.mode(WIFI_STA);
  WiFi.setSleep(false);
  WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
  telegramClient.setInsecure();
  telegramClient.setTimeout(TELEGRAM_RESPONSE_TIMEOUT_MS);
  bot.longPoll = TELEGRAM_LONG_POLL_SECONDS;
  bot.waitForResponse = TELEGRAM_RESPONSE_TIMEOUT_MS;
  udp.begin(0);

  Serial.println("ESP32 started.");
  Serial.println("Trying to connect WiFi...");
}

void loop()
{
  ensureWifiConnected();

  static wl_status_t lastStatus = WL_IDLE_STATUS;
  const wl_status_t currentStatus = WiFi.status();

  if (currentStatus != lastStatus)
  {
    lastStatus = currentStatus;
    if (currentStatus == WL_CONNECTED)
    {
      printWifiInfo();
    }
    else
    {
      Serial.println("WiFi is NOT connected.");
    }
  }

  if (currentStatus == WL_CONNECTED)
  {
    digitalWrite(LED_PIN, LOW);
    pollTelegram();
  }
  else
  {
    digitalWrite(LED_PIN, HIGH);
  }
}
