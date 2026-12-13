#include "honeycomb.h"
#include "network_bsp.h"
#include "icon_bsp.h"
#include "widget_bsp.h"
#include "power_bsp.h"
#include <WiFi.h>
#include <WebServer.h>
#include <Preferences.h>
#include <Update.h>
#include <ESPmDNS.h>
#include <esp_ota_ops.h>
#include <esp_system.h>
#include <mbedtls/md.h>
#include "lvgl.h"

static Preferences preferences;
static WiFiServer tcp(18789, 1);
static WiFiClient peer;
static WebServer web(18790);
static String pairKey, savedSsid, savedPassword, nonce, apName, apPassword;
static bool authenticated = false, apActive = false, provisioning = false, wifiReported = false;
static uint32_t authStarted = 0, wifiStarted = 0, rebootAt = 0, lastRetry = 0;
static uint32_t wifiDisconnects;
static uint32_t lastPeerMessage = 0;
static char rx[4097];
static size_t rxSize = 0;
static bool dropping = false;
static bool uploadAuthorized = false, uploadStarted = false, uploadSuccess = false;

static String randomHex(size_t bytes)
{
  String value; value.reserve(bytes * 2);
  for (size_t i = 0; i < bytes; i++) { char part[3]; snprintf(part, sizeof(part), "%02x", (unsigned)(esp_random() & 255)); value += part; }
  return value;
}

static const char *field(cJSON *root, const char *name)
{
  const auto *item = cJSON_GetObjectItemCaseSensitive(root, name);
  return cJSON_IsString(item) && item->valuestring ? item->valuestring : "";
}

static bool isHexKey(const String &key)
{
  if (key.length() != 64) return false;
  for (size_t i = 0; i < key.length(); i++) if (!isxdigit((unsigned char)key[i])) return false;
  return true;
}

// The HTTPS worker can read this copy while setup changes the pairing.
static portMUX_TYPE keyLock=portMUX_INITIALIZER_UNLOCKED;
static uint8_t aliceKey[32];
static bool hasAliceKey;
static void updateAliceKey()
{
  uint8_t decoded[32]={};
  const bool valid=isHexKey(pairKey);
  if(valid)for(int i=0;i<32;i++){
    char pair[]={pairKey[2*i],pairKey[2*i+1],0};
    decoded[i]=(uint8_t)strtoul(pair,nullptr,16);
  }
  portENTER_CRITICAL(&keyLock);
  memcpy(aliceKey,decoded,sizeof(decoded));hasAliceKey=valid;
  portEXIT_CRITICAL(&keyLock);
  memset(decoded,0,sizeof(decoded));
}
bool networkAliceKey(uint8_t key[32])
{
  portENTER_CRITICAL(&keyLock);
  bool valid=hasAliceKey;
  memcpy(key,aliceKey,32);
  portEXIT_CRITICAL(&keyLock);
  return valid;
}
static void stopPeer()
{
  authenticated = false; peer.stop(); rxSize = 0; dropping = false;
}

static void startAp()
{
  if (apActive) return;
  WiFi.mode(WIFI_AP_STA);
  apPassword = randomHex(6);
  apActive = WiFi.softAP(apName.c_str(), apPassword.c_str());
}

static void beginStation(const String &ssid, const String &password)
{
  stopPeer();
  savedSsid = ssid; savedPassword = password;
  WiFi.disconnect(false, false);
  WiFi.setAutoReconnect(true);
  WiFi.begin(savedSsid.c_str(), savedPassword.c_str());
  wifiStarted = lastRetry = millis(); wifiReported = false;
}

static bool saveNetwork(const String &ssid, const String &password, const String &key)
{
  if (ssid.isEmpty() || ssid.length() > 32 || password.length() > 63 ||
      (!password.isEmpty() && password.length() < 8) || !isHexKey(key)) return false;
  cJSON *config = cJSON_CreateObject();
  cJSON_AddStringToObject(config, "ssid", ssid.c_str());
  cJSON_AddStringToObject(config, "password", password.c_str());
  cJSON_AddStringToObject(config, "key", key.c_str());
  char *serialized = cJSON_PrintUnformatted(config);
  bool saved = serialized && preferences.putString("config", serialized) > 0;
  cJSON_free(serialized); cJSON_Delete(config);
  if (!saved) return false;
  pairKey = key; updateAliceKey();
  beginStation(ssid, password);
  return true;
}

static bool fromAp()
{
  return apActive && web.client().localIP() == WiFi.softAPIP();
}

static bool authorizeHttp()
{
  // Credentials never appear in the URL or logs. This is a local LAN endpoint.
  const String authorization = web.header("Authorization");
  const String expected = "Bearer " + pairKey;
  if (pairKey.length() != 64 || authorization.length() != expected.length()) return false;
  uint8_t difference = 0;
  for (size_t i = 0; i < expected.length(); i++) difference |= authorization[i] ^ expected[i];
  return difference == 0;
}

static void setupWeb()
{
  const char *headers[] = { "Authorization" }; web.collectHeaders(headers, 1);
  web.on("/", HTTP_GET, []()
  {
    if (!fromAp()) { web.send(403, "text/plain", "Setup is available only through the device access point."); return; }
    web.sendHeader("Cache-Control", "no-store");
    web.send(200, "text/html; charset=utf-8", R"HTML(<!doctype html><html lang="ru"><meta charset="utf-8"><meta name="viewport" content="width=device-width"><title>MediaKnob Wi-Fi</title><style>body{font:18px system-ui;background:#111820;color:#e7eef4;max-width:460px;margin:50px auto;padding:20px}input,button{box-sizing:border-box;width:100%;padding:13px;margin:10px 0;font:inherit}button{background:#71c7c0;border:0}small{color:#a0b3c2}</style><h1>MediaKnob · Wi-Fi</h1><p>Введите данные вашей сети 2,4 ГГц.</p><form action="/configure" method="post"><label>Название сети (SSID)<input name="ssid" maxlength="32" required autocomplete="off"></label><label>Пароль сети<input name="password" type="password" maxlength="63" autocomplete="new-password"></label><button>Подключить</button></form><small>После сохранения скопируйте код сопряжения в приложение на ПК. Пароль сети останется на устройстве.</small></html>)HTML");
  });
  web.on("/configure", HTTP_POST, []()
  {
    if (!fromAp()) { web.send(403, "text/plain", "AP only"); return; }
    const String key = randomHex(32);
    if (!saveNetwork(web.arg("ssid"), web.arg("password"), key)) { web.send(400, "text/plain; charset=utf-8", "Проверьте SSID и пароль (пустой либо 8–63 символа)."); return; }
    web.sendHeader("Cache-Control", "no-store");
    web.send(200, "text/html; charset=utf-8", "<meta charset='utf-8'><meta name='viewport' content='width=device-width'><h2>Настройки сохранены</h2><p>IP ручки появится на её экране после подключения к сети. Введите IP и этот код сопряжения в приложении ПК:</p><textarea readonly style='width:95%;height:90px'>" + key + "</textarea><p>Вернитесь в домашнюю сеть, затем подключите приложение. Если сеть недоступна, точка настройки останется включённой.</p>");
  });
  web.on("/info", HTTP_GET, []()
  {
    if (!authorizeHttp()) { web.send(401, "text/plain", "Unauthorized"); return; }
    cJSON *info = cJSON_CreateObject();
    cJSON_AddStringToObject(info, "firmware", "MediaKnob-0.19.29");
    cJSON_AddStringToObject(info, "deviceId", WiFi.macAddress().c_str());
    cJSON_AddStringToObject(info, "chip", "esp32s3");
    iconDiagnostics(info);
    cJSON_AddNumberToObject(info,"wifiDisconnects",wifiDisconnects);
    cJSON_AddNumberToObject(info,"wifiRssi",WiFi.RSSI());
    companionUiDiagnostics(info);
    cJSON_AddStringToObject(info, "runningPartition", esp_ota_get_running_partition()->label);
    const auto *partition = esp_ota_get_next_update_partition(NULL);
    cJSON_AddNumberToObject(info, "otaMaxSize", partition ? partition->size : 0);
    char *json = cJSON_PrintUnformatted(info); web.send(200, "application/json", json); cJSON_free(json); cJSON_Delete(info);
  });
  web.on("/profile", HTTP_GET, []()
  {
    if (!authorizeHttp()) { web.send(401, "text/plain", "Unauthorized"); return; }
    web.sendHeader("Cache-Control", "no-store");
    char *json = widgetSafeProfile();
    if (!json) { web.send(503, "text/plain", "Profile unavailable"); return; }
    const size_t bytes = strlen(json);
    web.setContentLength(bytes);
    web.send(200, "application/json; charset=utf-8", "");
    web.sendContent(json, bytes);
    cJSON_free(json);
  });
  web.on("/power/calibration", HTTP_POST, []()
  {
    if (!authorizeHttp()) { web.send(401, "text/plain", "Unauthorized"); return; }
    const bool saved = powerCalibrateSupply(web.arg("cellMv").toInt(), web.arg("cableMv").toInt());
    web.send(saved ? 200 : 400, "text/plain", saved ? "OK" : "Invalid supply calibration");
  });
  web.on("/update", HTTP_POST, []()
  {
    if (!uploadAuthorized || !authorizeHttp()) { web.send(401, "text/plain", "Unauthorized"); return; }
    web.sendHeader("Connection", "close");
    web.send(uploadSuccess ? 200 : 400, "text/plain", uploadSuccess ? "OK" : "Invalid or incomplete firmware");
    if (uploadSuccess) rebootAt = millis() + 1500;
  }, []()
  {
    HTTPUpload &upload = web.upload();
    if (upload.status == UPLOAD_FILE_START)
    {
      uploadAuthorized = authorizeHttp(); uploadSuccess = uploadStarted = false;
      if (!uploadAuthorized) return;
      powerLoop(true);
      uploadStarted = Update.begin(UPDATE_SIZE_UNKNOWN, U_FLASH);
    }
    else if (upload.status == UPLOAD_FILE_WRITE && uploadStarted)
    {
      if (Update.write(upload.buf, upload.currentSize) != upload.currentSize) { Update.abort(); uploadStarted = false; }
      lv_timer_handler();
    }
    else if (upload.status == UPLOAD_FILE_END && uploadStarted)
    {
      uploadSuccess = Update.end(true); uploadStarted = false;
    }
    else if (upload.status == UPLOAD_FILE_ABORTED)
    { if (uploadStarted) Update.abort(); uploadStarted = uploadSuccess = false; }
  });
  web.on("/touch-trace/arm",HTTP_POST,[](){
    if(!authorizeHttp()){web.send(401,"text/plain","Unauthorized");return;}
    if(!honeycombArmTouchTrace()){web.send(409,"text/plain","Capture busy");return;}
    web.send(200,"text/plain","Armed");
  });
  web.onNotFound([]() {
    const String path=web.uri();
    if(web.method()==HTTP_GET&&path.startsWith("/overview-trace/")){
      if(!authorizeHttp()){web.send(401,"text/plain","Unauthorized");return;}
      cJSON *trace=cJSON_CreateArray();
      honeycombTracePage(trace,path.substring(16).toInt());
      char *json=cJSON_PrintUnformatted(trace);
      if(json)web.send(200,"application/json",json);
      else web.send(503,"text/plain","Trace unavailable");
      cJSON_free(json);cJSON_Delete(trace);return;
    }
    web.send(404, "text/plain", "Not found"); });
  web.begin();
}

void networkBegin()
{
  preferences.begin("mediaknob", false);
  cJSON *config = cJSON_Parse(preferences.getString("config", "{}").c_str());
  if (config) { pairKey = field(config, "key"); savedSsid = field(config, "ssid"); savedPassword = field(config, "password"); cJSON_Delete(config); }
  updateAliceKey();
  WiFi.mode(WIFI_STA); WiFi.setSleep(false);
  String suffix = WiFi.macAddress(); suffix.replace(":", ""); suffix = suffix.substring(8);
  apName = "MediaKnob-" + suffix;
  tcp.begin(); setupWeb();
  if (!savedSsid.isEmpty() && isHexKey(pairKey)) beginStation(savedSsid, savedPassword);
  else startAp();
}

bool networkHandleUsb(cJSON *root)
{
  const String type = field(root, "type");
  if (type == "wifi_config")
  {
    bool ok = saveNetwork(field(root, "ssid"), field(root, "password"), field(root, "key"));
    provisioning = ok;
    Serial.println(ok ? "{\"type\":\"wifi_status\",\"status\":\"connecting\"}" : "{\"type\":\"wifi_status\",\"status\":\"invalid_config\"}");
    return true;
  }
  if (type == "wifi_ap") { startAp(); Serial.println("{\"type\":\"wifi_status\",\"status\":\"ap_started\"}"); return true; }
  if (type == "wifi_status")
  {
    cJSON *reply = cJSON_CreateObject();
    cJSON_AddStringToObject(reply, "type", "wifi_status");
    cJSON_AddStringToObject(reply, "status", WiFi.status() == WL_CONNECTED ? "connected" : "disconnected");
    cJSON_AddStringToObject(reply, "ip", WiFi.localIP().toString().c_str());
    cJSON_AddStringToObject(reply, "deviceId", WiFi.macAddress().c_str());
    char *json = cJSON_PrintUnformatted(reply); Serial.println(json); cJSON_free(json); cJSON_Delete(reply); return true;
  }
  return false;
}

static void tcpLine()
{
  rx[rxSize] = 0;
  if (authenticated) { lastPeerMessage = millis(); companionReceiveNetworkLine(rx); return; }
  cJSON *root = cJSON_Parse(rx);
  if (!root) { stopPeer(); return; }
  const String type = field(root, "type"), proof = field(root, "proof"), clientNonce = field(root, "clientNonce");
  if (clientNonce.length() != 32) { cJSON_Delete(root); stopPeer(); return; }
  for (size_t i = 0; i < clientNonce.length(); i++) if (!isxdigit((unsigned char)clientNonce[i])) { cJSON_Delete(root); stopPeer(); return; }
  unsigned char digest[32];
  const String challenge = nonce + ":" + clientNonce;
  const String clientChallenge = "client:" + challenge;
  mbedtls_md_hmac(mbedtls_md_info_from_type(MBEDTLS_MD_SHA256), (const unsigned char *)pairKey.c_str(), pairKey.length(),
    (const unsigned char *)clientChallenge.c_str(), clientChallenge.length(), digest);
  String expected; expected.reserve(64);
  for (auto byte : digest) { char part[3]; snprintf(part, sizeof(part), "%02x", byte); expected += part; }
  uint8_t difference = proof.length() == expected.length() ? 0 : 1;
  if (!difference) for (size_t i = 0; i < expected.length(); i++) difference |= proof[i] ^ expected[i];
  cJSON_Delete(root);
  if (type != "auth" || difference) { stopPeer(); return; }
  authenticated = true; lastPeerMessage = millis();
  const String deviceChallenge = "device:" + challenge;
  mbedtls_md_hmac(mbedtls_md_info_from_type(MBEDTLS_MD_SHA256), (const unsigned char *)pairKey.c_str(), pairKey.length(),
    (const unsigned char *)deviceChallenge.c_str(), deviceChallenge.length(), digest);
  String deviceProof; deviceProof.reserve(64);
  for (auto byte : digest) { char part[3]; snprintf(part, sizeof(part), "%02x", byte); deviceProof += part; }
  cJSON *greeting = cJSON_CreateObject();
  cJSON_AddStringToObject(greeting,"type","hello"); cJSON_AddNumberToObject(greeting,"version",1);
  cJSON_AddBoolToObject(greeting,"authenticated",true); cJSON_AddStringToObject(greeting,"proof",deviceProof.c_str());
  cJSON_AddStringToObject(greeting,"firmware","MediaKnob-0.19.29"); cJSON_AddNumberToObject(greeting,"brightness",powerBrightness());
  powerAddState(greeting); char *greetingJson = cJSON_PrintUnformatted(greeting);
  if (greetingJson) { peer.println(greetingJson); cJSON_free(greetingJson); } cJSON_Delete(greeting);
  if (apActive && WiFi.status() == WL_CONNECTED) { WiFi.softAPdisconnect(true); apActive = false; }
}

void networkLoop()
{
  web.handleClient();
  if (rebootAt && (int32_t)(millis() - rebootAt) >= 0) {
    powerBlankForRestart();
    ESP.restart();
  }
  if (WiFi.status() == WL_CONNECTED)
  {
    if (!wifiReported)
    {
      wifiReported = true;
      if (MDNS.begin("mediaknob")) MDNS.addService("mediaknob", "tcp", 18789);
      if (provisioning)
      {
        Serial.printf("{\"type\":\"wifi_status\",\"status\":\"connected\",\"ip\":\"%s\",\"deviceId\":\"%s\"}\n", WiFi.localIP().toString().c_str(), WiFi.macAddress().c_str());
        provisioning = false;
      }
    }
  }
  else
  {
    if (wifiReported) { wifiDisconnects++; wifiReported = false; stopPeer(); }
    if (!savedSsid.isEmpty() && (uint32_t)(millis() - lastRetry) > 30000) { WiFi.reconnect(); lastRetry = millis(); }
    if (!savedSsid.isEmpty() && (uint32_t)(millis() - wifiStarted) > 30000)
    {
      startAp();
      if (provisioning) { Serial.println("{\"type\":\"wifi_status\",\"status\":\"connection_failed\"}"); provisioning = false; }
    }
  }
  if (!peer || !peer.connected())
  {
    stopPeer();
    auto candidate = tcp.accept();
    if (candidate)
    {
      if (WiFi.status() != WL_CONNECTED || !isHexKey(pairKey)) { candidate.stop(); return; }
      peer = candidate; peer.setNoDelay(true); peer.setTimeout(100);
      nonce = randomHex(16); authStarted = millis();
      peer.printf("{\"type\":\"challenge\",\"version\":1,\"nonce\":\"%s\"}\n", nonce.c_str());
    }
  }
  if (peer.connected() && !authenticated && (uint32_t)(millis() - authStarted) > 5000) { stopPeer(); return; }
  if (peer.connected() && authenticated && (uint32_t)(millis() - lastPeerMessage) > 10000) { stopPeer(); return; }
  uint8_t block[1024];
  for (int budget = 8192; budget > 0 && peer.connected(); )
  {
    int available = peer.available();
    if (available <= 0) break;
    int requested = min(min(available, budget), (int)sizeof(block));
    int count = peer.read(block, requested);
    if (count <= 0) break;
    budget -= count;
    for (int i = 0; i < count; i++)
    {
      char c = block[i];
      if (c == '\n')
      {
        if (!dropping && rxSize) tcpLine();
        rxSize = 0; dropping = false;
        if (!peer.connected()) return;
      }
      else if (!dropping)
      { if (rxSize == sizeof(rx) - 1) { rxSize = 0; dropping = true; } else rx[rxSize++] = c; }
    }
  }
}

bool networkSend(const char *line)
{
  if (!authenticated || !peer.connected()) return false;
  return peer.println(line) > 0;
}
String networkHint() { return WiFi.status() == WL_CONNECTED ? "Wi-Fi " + WiFi.localIP().toString() : apActive ? "Настройка: 192.168.4.1:18790" : "Wi-Fi: подключение…"; }
bool networkApActive() { return apActive; }
String networkApName() { return apName; }
String networkApPassword() { return apPassword; }

bool networkOtaActive() { return uploadStarted || rebootAt != 0; }
