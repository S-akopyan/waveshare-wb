#include "widget_alice.h"
#include "network_bsp.h"
#include <WiFi.h>
#include <atomic>
#include <algorithm>
#include <time.h>
#include <esp_heap_caps.h>
#include <freertos/idf_additions.h>
#include <esp_http_client.h>
#include <esp_crt_bundle.h>
#include <mbedtls/gcm.h>
#include <mbedtls/platform_util.h>

namespace {
constexpr int maxCards = sizeof(WidgetProfile::cards) / sizeof(WidgetCard);
constexpr size_t maxBody = 32768;
constexpr size_t overviewBody = 192 * 1024;
constexpr uint32_t overviewInterval = 8000;
constexpr uint32_t jobLifetime = 6000;
const char *const rangeType = "devices.capabilities.range";
const char *const onOffType = "devices.capabilities.on_off";
using Binding = decltype(WidgetCard::alice);
using Action = WidgetMqttAction;

struct Pending {
  uint32_t due, expires;
  double value;
  bool dirty;
};
struct Card {
  Binding binding;
  Pending number;
  uint32_t pollAt, lastHealthy;
  uint32_t bulkBlockedUntil;
  double rangeSeen, toggleSeen, propertySeen;
  bool healthy;
};
struct Command {
  int index;
  Action action;
  uint32_t expires;
};
struct State {
  Card cards[maxCards];
  char bearer[560];
  int count, focus, cursor;
  uint32_t backgroundAt, earliestPoll, cooldown;
  uint32_t overviewAt, overviewRequests, overviewCompleted, overviewCards, overviewMs;
  uint32_t rateLimitDelay, lastRateLimit;
  uint32_t requested, completed, lastMs, connections;
  int lastHttp;
  const char *lastError;
  bool cooling, overview;
};
struct Job {
  Binding binding;
  char bearer[sizeof(State::bearer)];
  int index;
  uint32_t gen, expires;
  bool query, overview;
  Action action;
  double value;
};

State *state;
SemaphoreHandle_t lock;
QueueHandle_t commands, events;
TaskHandle_t worker;
std::atomic<bool> allocationFailed{false};
std::atomic<uint32_t> generation{0};
bool reached(uint32_t now, uint32_t due) { return int32_t(now - due) >= 0; }
void wipe(void *data, size_t count) { mbedtls_platform_zeroize(data, count); }
int hexDigit(char c) {
  if (c >= '0' && c <= '9') return c - '0';
  if (c >= 'a' && c <= 'f') return c - 'a' + 10;
  if (c >= 'A' && c <= 'F') return c - 'A' + 10;
  return -1;
}

// The editor seals nonce(12) | GCM tag(16) | ciphertext with the raw pairing key.
bool openCredential(const char *hex, char *bearer) {
  size_t n = strlen(hex);
  if (n <= 56 || n % 2 || n / 2 > 540) return false;
  uint8_t bytes[550], key[32]{};
  for (size_t i = 0; i < n / 2; ++i) {
    int a = hexDigit(hex[2*i]), b = hexDigit(hex[2*i+1]);
    if (a < 0 || b < 0) return false;
    bytes[i] = uint8_t(a * 16 + b);
  }
  mbedtls_gcm_context gcm;
  mbedtls_gcm_init(&gcm);
  size_t size = n/2 - 28;
  memcpy(bearer, "Bearer ", 7);
  bool ok = networkAliceKey(key) &&
            mbedtls_gcm_setkey(&gcm, MBEDTLS_CIPHER_ID_AES, key, 256) == 0 &&
            mbedtls_gcm_auth_decrypt(&gcm, size, bytes, 12, nullptr, 0,
                bytes+12, 16, bytes+28, reinterpret_cast<uint8_t *>(bearer+7)) == 0;
  mbedtls_gcm_free(&gcm);
  wipe(key, sizeof(key));
  wipe(bytes, sizeof(bytes));
  for (size_t i = 7; ok && i < 7+size; ++i)
    ok = bearer[i] >= '!' && bearer[i] <= '~';
  bearer[7+size] = 0;
  if (!ok) wipe(bearer, sizeof(State::bearer));
  return ok;
}

bool identifier(const char *p, bool allowDot = false) {
  if (!*p) return false;
  for (; *p; ++p)
    if (!(isalnum(static_cast<unsigned char>(*p)) || *p == '-' || *p == '_' || (allowDot && *p == '.'))) return false;
  return true;
}
bool current(const Job &j) {
  return j.gen == generation.load() && !reached(millis(), j.expires);
}
bool equals(const cJSON *object, const char *field, const char *value) {
  auto item = cJSON_GetObjectItemCaseSensitive(object, field);
  return cJSON_IsString(item) && !strcmp(item->valuestring, value);
}
const cJSON *channelState(const cJSON *device, const char *type, const char *instance,
                          const char *collection = "capabilities", double *updated = nullptr) {
  auto caps = cJSON_GetObjectItemCaseSensitive(device, collection);
  const cJSON *cap;
  cJSON_ArrayForEach(cap, caps) {
    auto s = cJSON_GetObjectItemCaseSensitive(cap, "state");
    if (equals(cap, "type", type) && equals(s, "instance", instance)) {
      auto stamp = cJSON_GetObjectItemCaseSensitive(cap, "last_updated");
      if (updated && cJSON_IsNumber(stamp) && isfinite(stamp->valuedouble))
        *updated = stamp->valuedouble;
      return s;
    }
  }
  return nullptr;
}

// Only the cloud task owns this client. IDF reuses a live connection across perform() calls.
struct Response {
  char *data;
  size_t size, capacity;
  bool overflow, connected;
  const Job *job;
};
static esp_http_client_handle_t session;
static Response response;
static uint32_t sessionGeneration;
static void closeSession(){
  if(session)esp_http_client_cleanup(session);
  session=nullptr;
}
static esp_err_t collect(esp_http_client_event_t *event){
  if(event->event_id==HTTP_EVENT_ON_CONNECTED)response.connected=true;
  if(event->event_id!=HTTP_EVENT_ON_DATA)return ESP_OK;
  if(!response.job || !current(*response.job) || event->data_len<0 ||
     size_t(event->data_len)>response.capacity-response.size){
    response.overflow=true;return ESP_FAIL;
  }
  memcpy(response.data+response.size,event->data,event->data_len);
  response.size+=event->data_len;
  return ESP_OK;
}
cJSON *request(const Job &j,const char *path,const char *body,int &status,esp_err_t &transportError,unsigned &connections){
  char url[192];
  snprintf(url,sizeof(url),"https://api.iot.yandex.net%s",path);
  if(session && sessionGeneration!=j.gen)closeSession();
  cJSON *root=nullptr;
  // A closed keep-alive socket can be retried safely for a read.
  const int attempts=j.query && session ? 2 : 1;
  for(int i=0;i<attempts && current(j);i++){
    response={}; response.job=&j;
    response.capacity=j.overview ? overviewBody : maxBody;
    response.data=static_cast<char*>(heap_caps_malloc(response.capacity+1,MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT));
    if(!response.data){transportError=ESP_ERR_NO_MEM;break;}
    if(!session){
      esp_http_client_config_t cfg{};
      cfg.url=url;cfg.crt_bundle_attach=esp_crt_bundle_attach;cfg.disable_auto_redirect=true;
      cfg.timeout_ms=3000;cfg.event_handler=collect;
      session=esp_http_client_init(&cfg);sessionGeneration=j.gen;
    }
    esp_err_t err=session ? esp_http_client_set_url(session,url) : ESP_ERR_NO_MEM;
    if(err==ESP_OK)err=esp_http_client_set_method(session,j.query?HTTP_METHOD_GET:HTTP_METHOD_POST);
    if(err==ESP_OK)err=esp_http_client_set_header(session,"Authorization",j.bearer);
    if(err==ESP_OK)err=esp_http_client_set_header(session,"Content-Type","application/json");
    if(err==ESP_OK)err=esp_http_client_set_post_field(session,body?body:"",body?strlen(body):0);
    if(err==ESP_OK)err=esp_http_client_perform(session);
    bool ok=err==ESP_OK;
    transportError=err;
    if(response.connected)connections++;
    if(ok){
      status=esp_http_client_get_status_code(session);
      if(!response.overflow && status==200 && current(j)){
        response.data[response.size]=0;
        root=cJSON_ParseWithLengthOpts(response.data,response.size+1,nullptr,true);
      }
    }
    free(response.data);response={};
    if(ok)break;
    closeSession();
  }
  if(!equals(root,"status","ok")){cJSON_Delete(root);return nullptr;}
  return root;
}
void publish(const Job &j, bool toggle, bool available, double value) {
  AliceEvent event{};
  static_cast<WidgetMqttEvent &>(event) = {j.gen, j.index, available, value, toggle};
  if (j.gen == generation.load()) xQueueSend(events, &event, 0);
}
void publishProperty(const Job &j, const cJSON *root, bool online) {
  const auto &p = j.binding.property;
  char type[32];
  snprintf(type, sizeof(type), "devices.properties.%s", p.type);
  const auto *s = channelState(root, type, p.instance, "properties");
  const auto *v = cJSON_GetObjectItemCaseSensitive(s, "value");
  AliceEvent event{};
  event.generation = j.gen;
  event.index = j.index;
  event.property = true;
  if (online && !strcmp(p.type, "float") && cJSON_IsNumber(v) && isfinite(v->valuedouble)) {
    event.numericReading = true;
    event.value = v->valuedouble;
    snprintf(event.readout, sizeof(event.readout), "%.8g%s%s", v->valuedouble, *p.unit ? " " : "", p.unit);
  }
  else if (online && !strcmp(p.type, "event") && cJSON_IsString(v) &&
           strlen(v->valuestring) <= 64 && identifier(v->valuestring, true))
    strlcpy(event.readout, v->valuestring, sizeof(event.readout));
  event.available = event.readout[0] != 0;
  if (j.gen == generation.load()) xQueueSend(events, &event, 0);
}

static const cJSON *propertyState(const cJSON *device, const Binding &binding, double &updated) {
  char type[32];
  snprintf(type, sizeof(type), "devices.properties.%s", binding.property.type);
  return channelState(device, type, binding.property.instance, "properties", &updated);
}

static void applyOverview(const Job &j, const cJSON *devices) {
  const cJSON *device;
  int refreshed = 0;
  xSemaphoreTake(lock, portMAX_DELAY);
  if (j.gen != generation.load() || !state->overview) {
    xSemaphoreGive(lock);
    return;
  }
  const uint32_t now = millis();
  for (int i = 0; i < state->count; ++i) {
    auto &card = state->cards[i];
    const auto &binding = card.binding;
    if (!binding.deviceId[0] || (card.bulkBlockedUntil && !reached(now, card.bulkBlockedUntil))) continue;
    cJSON_ArrayForEach(device, devices) {
      if (equals(device, "id", binding.deviceId)) break;
    }
    if (!device || equals(device, "state", "offline") || equals(device, "state", "not_found")) continue;
    Job target{};
    target.gen = j.gen;
    target.index = i;
    target.binding = binding;
    double stamp = 0;
    bool updated = false;
    if (binding.range[0] && !binding.relative) {
      auto field = channelState(device, rangeType, binding.range, "capabilities", &stamp);
      auto value = cJSON_GetObjectItemCaseSensitive(field, "value");
      if (stamp > card.rangeSeen && cJSON_IsNumber(value) && isfinite(value->valuedouble)) {
        card.rangeSeen = stamp;
        publish(target, false, true, value->valuedouble);
        updated = true;
      }
    }
    stamp = 0;
    if (binding.toggle && !binding.powerButton) {
      auto field = channelState(device, onOffType, "on", "capabilities", &stamp);
      auto value = cJSON_GetObjectItemCaseSensitive(field, "value");
      if (stamp > card.toggleSeen && cJSON_IsBool(value)) {
        card.toggleSeen = stamp;
        publish(target, true, true, cJSON_IsTrue(value) ? 1 : 0);
        updated = true;
      }
    }
    stamp = 0;
    if (binding.property.type[0]) {
      auto field = propertyState(device, binding, stamp);
      auto value = cJSON_GetObjectItemCaseSensitive(field, "value");
      if (stamp > card.propertySeen && (cJSON_IsNumber(value) || cJSON_IsString(value))) {
        card.propertySeen = stamp;
        publishProperty(target, device, true);
        updated = true;
      }
    }
    if (updated) ++refreshed;
  }
  state->overviewCards = refreshed;
  xSemaphoreGive(lock);
}

static void applyCooldown(int status) {
  if (status == 429) {
    const uint32_t now = millis();
    uint32_t delay = state->rateLimitDelay && now - state->lastRateLimit < 10 * 60000
        ? state->rateLimitDelay * 2 : 60000;
    state->rateLimitDelay = delay > 300000 ? 300000 : delay;
    state->lastRateLimit = now;
    state->cooldown = millis() + state->rateLimitDelay;
    state->cooling = true;
  } else if (status == 401 || status == 403) {
    state->cooldown = millis() + 60000;
    state->cooling = true;
  }
}

static void processOverview(const Job &j, bool online) {
  int status = 0;
  esp_err_t transport = ESP_OK;
  unsigned connections = 0;
  const auto started = millis();
  auto root = online ? request(j, "/v1.0/user/info", nullptr, status, transport, connections) : nullptr;
  auto devices = cJSON_GetObjectItemCaseSensitive(root, "devices");
  if (cJSON_IsArray(devices)) applyOverview(j, devices);
  const bool ok = cJSON_IsArray(devices);
  cJSON_Delete(root);
  xSemaphoreTake(lock, portMAX_DELAY);
  if (j.gen == generation.load()) {
    state->connections += connections;
    state->overviewMs = state->lastMs = millis() - started;
    state->lastHttp = status;
    state->lastError = ok ? nullptr : !online ? "overview_offline" :
        transport != ESP_OK ? esp_err_to_name(transport) : "overview_api_error";
    if (ok) { ++state->completed; ++state->overviewCompleted; }
    else state->overviewAt = millis() + 30000;
    applyCooldown(status);
  }
  xSemaphoreGive(lock);
}

void process(const Job &j, bool wifi, bool clockReady) {
  if (j.overview) {
    processOverview(j, wifi && clockReady);
    return;
  }
  char path[128], body[448], fixedType[48];
  bool number = j.action == Action::Number;
  bool fixed = !j.query && j.action == Action::FixedTap;
  bool hold = !j.query && j.action == Action::Hold;
  const char *type = number ? rangeType : onOffType;
  const char *instance = number ? j.binding.range : "on";
  const char *payload = nullptr;
  if (j.query) snprintf(path, sizeof(path), "/v1.0/devices/%s", j.binding.deviceId);
  else if (hold) snprintf(path, sizeof(path), "/v1.0/scenarios/%s/actions", j.binding.holdScenario);
  else {
    strcpy(path, "/v1.0/devices/actions");
    char value[40];
    if (number) snprintf(value, sizeof(value), "%.17g", j.value);
    else strcpy(value, j.action == Action::On ? "true" : "false");
    const char *actionValue = value;
    if (fixed) {
      snprintf(fixedType, sizeof(fixedType), "devices.capabilities.%s", j.binding.tapCommand.type);
      type = fixedType;
      instance = j.binding.tapCommand.instance;
      actionValue = j.binding.tapCommand.valueJson;
    }
    snprintf(body, sizeof(body),
      "{\"devices\":[{\"id\":\"%s\",\"actions\":[{\"type\":\"%s\",\"state\":{\"instance\":\"%s\",\"value\":%s%s}}]}]}",
      j.binding.deviceId, type, instance, actionValue, number ? (j.binding.relative ? ",\"relative\":true" : ",\"relative\":false") : "");
    payload = body;
  }
  unsigned connections=0;
  uint32_t started=millis();
  int httpStatus = 0;
  esp_err_t transportError = ESP_OK;
  bool online = wifi && clockReady;
  cJSON *root = online ? request(j, path, payload, httpStatus,transportError,connections) : nullptr;
  const char *error = !wifi ? "wifi_offline" : !clockReady ? "waiting_for_clock" :
                      !root ? (transportError!=ESP_OK ? esp_err_to_name(transportError) :
                               httpStatus ? "http_or_api_error" : "connection_failed") : nullptr;
  bool transient=online && !root && (httpStatus==0 || httpStatus>=500);
  bool preserve=false;
  xSemaphoreTake(lock,portMAX_DELAY);
  if(j.gen==generation.load()){
    auto &card=state->cards[j.index];
    if(root && j.query && equals(root,"state","online")){card.healthy=true;card.lastHealthy=millis();}
    else if(j.query && !transient)card.healthy=false;
    preserve=transient && card.healthy && millis()-card.lastHealthy<15000;
    if (root && j.query && equals(root,"id",j.binding.deviceId)) {
      double stamp = 0;
      channelState(root, rangeType, j.binding.range, "capabilities", &stamp);
      if (stamp > card.rangeSeen) card.rangeSeen = stamp;
      stamp = 0;
      channelState(root, onOffType, "on", "capabilities", &stamp);
      if (stamp > card.toggleSeen) card.toggleSeen = stamp;
      stamp = 0;
      propertyState(root, j.binding, stamp);
      if (stamp > card.propertySeen) card.propertySeen = stamp;
    }
  }
  xSemaphoreGive(lock);
  if (j.query && !preserve) {
    bool ok = equals(root, "id", j.binding.deviceId) && equals(root, "state", "online");
    if (!ok && !error) error = "device_offline_or_mismatched";
    if (j.binding.range[0]) {
      auto s = channelState(root, rangeType, j.binding.range);
      auto value = cJSON_GetObjectItemCaseSensitive(s, "value");
      bool valid = ok && (j.binding.relative || (cJSON_IsNumber(value) && isfinite(value->valuedouble)));
      publish(j, false, valid, valid && !j.binding.relative ? value->valuedouble : 0);
    }
    if (j.binding.toggle) {
      auto s = channelState(root, onOffType, "on");
      auto value = cJSON_GetObjectItemCaseSensitive(s, "value");
      publish(j, true, ok && (j.binding.powerButton || cJSON_IsBool(value)), !j.binding.powerButton && cJSON_IsTrue(value) ? 1 : 0);
    }
    if (j.binding.tapCommand.type[0]) publish(j, true, ok, 0);
    if (j.binding.property.type[0]) publishProperty(j, root, ok);
    if (j.binding.statusOnly) {
      AliceEvent event{};
      event.generation = j.gen;
      event.index = j.index;
      event.status = true;
      event.available = ok || (equals(root, "id", j.binding.deviceId) && equals(root, "state", "offline"));
      event.value = ok ? 1 : 0;
      if (j.gen == generation.load()) xQueueSend(events, &event, 0);
    }
  } else if (!j.query && !hold) {
    auto devices = cJSON_GetObjectItemCaseSensitive(root, "devices");
    auto device = cJSON_GetArrayItem(devices, 0);
    auto s = channelState(device, type, instance);
    auto result = cJSON_GetObjectItemCaseSensitive(s, "action_result");
    bool done = equals(device, "id", j.binding.deviceId) && equals(result, "status", "DONE");
    if (!done && !error) error = "action_unconfirmed";
    if(done || !preserve)publish(j, !number, done, number ? (j.binding.relative ? 0 : j.value) : (!j.binding.powerButton && j.action == Action::On));
  }
  cJSON_Delete(root);
  xSemaphoreTake(lock, portMAX_DELAY);
  if (generation.load() == j.gen) {
    state->connections+=connections;state->lastMs=millis()-started;
    state->lastHttp = httpStatus;
    state->lastError = error;
    if (!error) ++state->completed;
    if (!j.query || !online || transient) state->cards[j.index].pollAt = millis()+1000;
    if (!j.query && online) {
      auto &card = state->cards[j.index];
      card.bulkBlockedUntil = millis() + 15000;
      const double stamp = time(nullptr);
      if (number && stamp > card.rangeSeen) card.rangeSeen = stamp;
      if ((j.action == Action::On || j.action == Action::Off) && stamp > card.toggleSeen) card.toggleSeen = stamp;
    }
    applyCooldown(httpStatus);
  }
  xSemaphoreGive(lock);
}

bool selectJob(Job &j) {
  uint32_t now = millis();
  if (state->cooling && !reached(now, state->cooldown)) return false;
  state->cooling = false;
  if (!state->count || !state->bearer[0]) return false;
  Command cmd;
  int i = -1;
  while (xQueueReceive(commands, &cmd, 0) == pdTRUE) {
    if (reached(now, cmd.expires)) continue;
    i = cmd.index;
    j.action = cmd.action;
    j.expires = cmd.expires;
    break;
  }
  int first = state->focus >= 0 ? state->focus : 0;
  for (int n = 0; i < 0 && n < state->count; ++n) {
    int k = (first+n) % state->count;
    auto &p = state->cards[k].number;
    if (!p.dirty || !reached(now, p.due)) continue;
    p.dirty = false;
    if (reached(now, p.expires)) continue;
    i = k;
    j.action = Action::Number;
    j.value = p.value;
    j.expires = p.expires;
  }
  if(i<0)for(int k=0;k<state->count;k++)if(state->cards[k].number.dirty)return false;
  if (i < 0) {
    if (!reached(now, state->earliestPoll)) return false;
    int k = state->focus;
    if (k >= 0 && state->cards[k].binding.deviceId[0] && reached(now, state->cards[k].pollAt)) i = k;
    if (i < 0 && state->overview && reached(now, state->overviewAt)) {
      j.overview = j.query = true;
      j.gen = generation.load();
      j.expires = now + jobLifetime;
      strcpy(j.bearer, state->bearer);
      state->overviewAt = now + overviewInterval;
      state->earliestPoll = now + 1500;
      ++state->overviewRequests;
      ++state->requested;
      return true;
    }
    if (i < 0 && reached(now, state->backgroundAt)) {
      for (int n = 0; n < state->count; ++n) {
        k = state->cursor++ % state->count;
        state->cursor %= state->count;
        if (state->cards[k].binding.deviceId[0] && reached(now, state->cards[k].pollAt)) { i=k; break; }
      }
      state->backgroundAt = now + (state->overview ? 15000 : 5000);
    }
    if (i < 0) return false;
    j.query = true;
    state->earliestPoll = now + 1500;
    j.expires = now + jobLifetime;
    state->cards[i].pollAt = now + (i == state->focus ? 6000 : 60000);
  }
  ++state->requested;
  j.index = i;
  j.gen = generation.load();
  j.binding = state->cards[i].binding;
  strcpy(j.bearer, state->bearer);
  return true;
}

void run(void *) {
  bool clockStarted = false;
  for (;;) {
    if(session && sessionGeneration!=generation.load())closeSession();
    Job job{};
    xSemaphoreTake(lock, portMAX_DELAY);
    bool selected = selectJob(job);
    xSemaphoreGive(lock);
    if (selected) {
      bool online = WiFi.status() == WL_CONNECTED;
      if (online && !clockStarted) {
        configTime(0, 0, "pool.ntp.org", "time.cloudflare.com");
        clockStarted = true;
      }
      process(job, online, time(nullptr) > 1704067200);
      wipe(job.bearer, sizeof(job.bearer));
    }
    ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(selected ? 10 : 70));
  }
}
}

void aliceConfigure(const WidgetProfile &profile, uint32_t gen) {
  bool enabled = false;
  for (int i = 0; i < profile.count; ++i) enabled |= profile.cards[i].alice.deviceId[0] != 0;
  if (!enabled && !state) return;
  if (!state) state = static_cast<State *>(heap_caps_calloc(1, sizeof(State), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
  if (!lock) lock = xSemaphoreCreateMutex();
  if (!commands) commands = xQueueCreate(12, sizeof(Command));
  if (!events) events = xQueueCreateWithCaps(3 * maxCards + 32, sizeof(AliceEvent), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  if (!state || !lock || !commands || !events) {
    allocationFailed.store(true);
    return;
  }
  xSemaphoreTake(lock, portMAX_DELAY);
  generation.store(gen);
  wipe(state, sizeof(State));
  state->count = profile.count;
  state->focus = -1;
  state->earliestPoll = state->backgroundAt = millis();
  xQueueReset(commands);
  xQueueReset(events);
  for (int i=0; i<state->count; ++i) {
    auto binding = profile.cards[i].alice;
    if (!identifier(binding.deviceId) || (binding.range[0] && !identifier(binding.range)) ||
        (binding.holdScenario[0] && !identifier(binding.holdScenario))) continue;
    state->cards[i].binding = binding;
    state->cards[i].pollAt = millis();
  }
  if (enabled && !openCredential(profile.aliceCredential, state->bearer))
    state->lastError = profile.aliceCredential[0] ? "invalid_credential" : "missing_credential";
  xSemaphoreGive(lock);
  if (!worker && enabled) xTaskCreate(run, "alice-cloud", 10240, nullptr, 1, &worker);
  allocationFailed.store(enabled && !worker);
  if (worker) xTaskNotifyGive(worker);
}

bool aliceCommand(int index, double value, uint32_t gen, Action action) {
  if (!worker || !lock || xSemaphoreTake(lock, portMAX_DELAY) != pdTRUE) return false;
  bool ok = gen == generation.load() && index >= 0 && index < state->count && state->bearer[0] &&
            !(state->cooling && !reached(millis(), state->cooldown));
  if (ok) {
    auto &card = state->cards[index];
    uint32_t now = millis();
    if (action == Action::Number) {
      ok = card.binding.range[0] && isfinite(value);
      if (ok) {
        if (!card.number.dirty) card.number.due = now+70;
        double next = card.binding.relative && card.number.dirty && !reached(now,card.number.expires) ? card.number.value+value : value;
        ok = isfinite(next);
        if (ok) {
          card.number.value = next;
          card.number.dirty = !card.binding.relative || next!=0;
          card.number.expires = now+jobLifetime;
        }
      }
    } else {
      ok = action == Action::Hold ? card.binding.holdScenario[0] != 0 :
           action == Action::FixedTap ? card.binding.tapCommand.type[0] != 0 : card.binding.toggle;
      Command c{index, action, now+jobLifetime};
      if (ok) ok = xQueueSend(commands, &c, 0) == pdTRUE;
    }
  }
  xSemaphoreGive(lock);
  if (ok) xTaskNotifyGive(worker);
  return ok;
}
bool alicePoll(AliceEvent &event) {
  while (events && xQueueReceive(events, &event, 0) == pdTRUE) {
    if (event.generation == generation.load()) return true;
  }
  return false;
}
void aliceFocus(int index) {
  if (!worker || xSemaphoreTake(lock, portMAX_DELAY) != pdTRUE) return;
  if (index < 0 || index >= state->count) index = -1;
  bool changed = index != state->focus;
  if (changed) {
    state->focus = index;
    if (index >= 0) state->cards[index].pollAt = millis();
  }
  xSemaphoreGive(lock);
  if (changed) xTaskNotifyGive(worker);
}

void aliceOverview(bool visible) {
  if (!worker || xSemaphoreTake(lock, portMAX_DELAY) != pdTRUE) return;
  const bool changed = visible != state->overview;
  if (changed) {
    state->overview = visible;
    if (visible && (!state->overviewAt || reached(millis(), state->overviewAt)))
      state->overviewAt = millis();
  }
  xSemaphoreGive(lock);
  if (changed) xTaskNotifyGive(worker);
}

void aliceDiagnostics(cJSON *root) {
  uint32_t requested = 0, completed = 0;
  uint32_t lastMs=0,connections=0;
  uint32_t bulk=0, bulkCompleted=0, cards=0, bulkMs=0;
  int http = 0;
  const char *error = "";
  if (state && lock && xSemaphoreTake(lock, portMAX_DELAY) == pdTRUE) {
    requested = state->requested;
    completed = state->completed;
    lastMs=state->lastMs;connections=state->connections;
    bulk=state->overviewRequests;bulkCompleted=state->overviewCompleted;
    cards=state->overviewCards;bulkMs=state->overviewMs;
    http = state->lastHttp;
    if (state->lastError) error = state->lastError;
    xSemaphoreGive(lock);
  }
  if (allocationFailed.load()) error = "worker_allocation_failed";
  auto info = cJSON_AddObjectToObject(root, "aliceCloud");
  if (!info) return;
  cJSON_AddNumberToObject(info,"connections",connections);
  cJSON_AddNumberToObject(info,"lastRequestMs",lastMs);
  cJSON_AddNumberToObject(info,"overviewRequests",bulk);
  cJSON_AddNumberToObject(info,"overviewCompleted",bulkCompleted);
  cJSON_AddNumberToObject(info,"overviewLastMs",bulkMs);
  cJSON_AddNumberToObject(info,"overviewUpdatedCards",cards);
  cJSON_AddNumberToObject(info, "requested", requested);
  cJSON_AddNumberToObject(info, "completed", completed);
  cJSON_AddNumberToObject(info, "lastHttpStatus", http);
  cJSON_AddStringToObject(info, "lastError", error);
}
