#include <cassert>
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cctype>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <deque>
#include <string>
#include <vector>
#include <cJSON.h>

// ALICE_DECLARATIONS

// Deterministic substitutes for time, task scheduling, key storage, and HTTPS.
// The request logic, JSON parsing, and command worker below are the actual firmware.
static uint32_t ticks = 1000;
uint32_t millis() { return ticks; }
using SemaphoreHandle_t = int;
using TaskHandle_t = int;
struct Queue {
  size_t itemSize;
  size_t capacity;
  std::deque<std::vector<unsigned char>> records;
};
using QueueHandle_t = Queue *;
const int pdTRUE = 1, pdPASS = 1, portMAX_DELAY = 0, MALLOC_CAP_SPIRAM = 1, MALLOC_CAP_8BIT = 2;
int xSemaphoreCreateMutex() { return 1; }
int xSemaphoreTake(SemaphoreHandle_t, int) { return pdTRUE; }
void xSemaphoreGive(SemaphoreHandle_t) {}
QueueHandle_t xQueueCreate(int length, size_t size) { return new Queue{size, size_t(length), {}}; }
QueueHandle_t xQueueCreateWithCaps(int length, size_t size, int) { return xQueueCreate(length, size); }
void xQueueReset(QueueHandle_t queue) { queue->records.clear(); }
int xQueueSend(QueueHandle_t queue, const void *value, int) {
  if (queue->records.size() == queue->capacity) return 0;
  const auto *bytes = static_cast<const unsigned char *>(value);
  queue->records.emplace_back(bytes, bytes + queue->itemSize);
  return pdTRUE;
}
int xQueueReceive(QueueHandle_t queue, void *value, int) {
  if (queue->records.empty()) return 0;
  memcpy(value, queue->records.front().data(), queue->itemSize);
  queue->records.pop_front();
  return pdTRUE;
}
int xTaskCreate(void (*)(void *), const char *, int, void *, int, TaskHandle_t *out) { *out = 1; return pdPASS; }
void xTaskNotifyGive(TaskHandle_t) {}
void ulTaskNotifyTake(int, int) {}
int pdMS_TO_TICKS(int count) { return count; }
void *heap_caps_malloc(size_t n, int) { return malloc(n); }
void *heap_caps_calloc(size_t n, size_t size, int) { return calloc(n, size); }
void mbedtls_platform_zeroize(void *p, size_t n) { memset(p, 0, n); }
struct mbedtls_gcm_context {};
const int MBEDTLS_CIPHER_ID_AES = 1;
bool networkAliceKey(uint8_t *) { return true; }
void mbedtls_gcm_init(mbedtls_gcm_context *) {}
int mbedtls_gcm_setkey(mbedtls_gcm_context *, int, uint8_t *, int) { return 0; }
int mbedtls_gcm_auth_decrypt(mbedtls_gcm_context *, size_t n, void *, int, void *, int, void *, int, void *, uint8_t *out) {
  memset(out, 'x', n);
  return 0;
}
void mbedtls_gcm_free(mbedtls_gcm_context *) {}
constexpr int WL_CONNECTED = 1;
struct { int status() { return WL_CONNECTED; } } WiFi;
void configTime(int, int, const char *, const char *) {}
size_t strlcpy(char *out, const char *in, size_t size) {
  const size_t length = strlen(in);
  if (size) { const size_t n = length < size ? length : size - 1; memcpy(out, in, n); out[n] = 0; }
  return length;
}

using esp_err_t = int;
constexpr int ESP_OK = 0, ESP_FAIL = -1, ESP_ERR_NO_MEM = 257;
constexpr int HTTP_EVENT_ON_CONNECTED = 1, HTTP_EVENT_ON_DATA = 2;
constexpr int HTTP_METHOD_GET = 1, HTTP_METHOD_POST = 2;
struct esp_http_client_event_t { int event_id; const void *data; int data_len; };
struct esp_http_client_config_t {
  const char *url;
  void (*crt_bundle_attach)();
  bool disable_auto_redirect;
  int timeout_ms;
  esp_err_t (*event_handler)(esp_http_client_event_t *);
};
struct Client {
  esp_err_t (*event)(esp_http_client_event_t *);
  std::string url, payload, authorization, contentType;
  int method;
  bool used;
};
using esp_http_client_handle_t = Client *;
void esp_crt_bundle_attach() {}
const char *esp_err_to_name(int) { return "mock_transport_error"; }
Client *esp_http_client_init(const esp_http_client_config_t *config) {
  assert(config->disable_auto_redirect && config->crt_bundle_attach == esp_crt_bundle_attach);
  return new Client{config->event_handler, config->url};
}
void esp_http_client_cleanup(Client *client) { delete client; }
int esp_http_client_set_url(Client *client, const char *url) { client->url = url; return ESP_OK; }
int esp_http_client_set_method(Client *client, int method) { client->method = method; return ESP_OK; }
int esp_http_client_set_header(Client *client, const char *header, const char *value) {
  if (!strcmp(header, "Authorization")) client->authorization = value;
  if (!strcmp(header, "Content-Type")) client->contentType = value;
  return ESP_OK;
}
int esp_http_client_set_post_field(Client *client, const char *data, int len) { client->payload.assign(data, len); return ESP_OK; }
static constexpr auto host = "https://api.iot.yandex.net";
struct Exchange {
  int method;
  std::string path, expected, reply;
  int status = 200, error = ESP_OK;
  uint32_t latency = 0;
};
static std::deque<Exchange> replies;
static int responseStatus, completedExchanges;
int esp_http_client_perform(Client *client) {
  assert(!replies.empty());
  auto next = replies.front();
  replies.pop_front();
  assert(client->method == next.method);
  assert(client->url == host + next.path);
  assert(client->authorization == "Bearer x");
  assert(client->contentType == "application/json");
  if (next.expected.empty()) assert(client->payload.empty());
  else {
    auto *actual = cJSON_Parse(client->payload.c_str()), *expected = cJSON_Parse(next.expected.c_str());
    assert(actual && expected && cJSON_Compare(actual, expected, true));
    cJSON_Delete(actual);
    cJSON_Delete(expected);
  }
  ++completedExchanges;
  ticks += next.latency;
  if (next.error != ESP_OK) return next.error;
  if (!client->used) {
    esp_http_client_event_t connected{HTTP_EVENT_ON_CONNECTED, nullptr, 0};
    assert(client->event(&connected) == ESP_OK);
    client->used = true;
  }
  responseStatus = next.status;
  // Real HTTP events may fragment a JSON object across arbitrary boundaries.
  for (size_t i = 0; i < next.reply.size(); i += 19) {
    const auto n = std::min<size_t>(19, next.reply.size() - i);
    esp_http_client_event_t data{HTTP_EVENT_ON_DATA, next.reply.data() + i, (int)n};
    if (auto result = client->event(&data); result != ESP_OK) return result;
  }
  return ESP_OK;
}
int esp_http_client_get_status_code(Client *) { return responseStatus; }

using std::isfinite;
// ALICE_IMPLEMENTATION

static void equal(const char *left, const char *right) {
  if (left && right && !strcmp(left, right)) return;
  fprintf(stderr, "After %d exchanges expected %s, got %s\n", completedExchanges,
          right ? right : "<null>", left ? left : "<null>");
  assert(false);
}
static AliceEvent pop() { AliceEvent event{}; assert(alicePoll(event)); return event; }
static void empty() { AliceEvent event{}; assert(!alicePoll(event)); assert(replies.empty()); }
static void configure(AliceBinding binding) {
  auto *profile = new WidgetProfile{};
  profile->count = 1;
  profile->cards[0].alice = binding;
  strcpy(profile->cards[0].alice.deviceId, "fixture");
  memset(profile->aliceCredential, '0', 58);
  aliceConfigure(*profile, 7);
  aliceFocus(0);
  delete profile;
}
static void execute() {
  ticks += 71;
  Job job{};
  assert(selectJob(job));
  process(job, true, true);
}
static std::string actionBody(std::string channelType, std::string instance, std::string value, std::string suffix = "") {
  return R"({"devices":[{"id":"fixture","actions":[{"type":"devices.capabilities.)" + channelType +
         R"(","state":{"instance":")" + instance + R"(","value":)" + value + suffix + "}}]}]}";
}
static std::string actionResult(std::string channelType, std::string instance, std::string result = "DONE",
                                std::string id = "fixture") {
  return R"({"status":"ok","devices":[{"id":")" + id + R"(","capabilities":[{"type":"devices.capabilities.)" + channelType +
         R"(","state":{"instance":")" + instance + R"(","action_result":{"status":")" + result + R"("}}}]}]})";
}
static void command(std::string type, std::string instance, std::string value, std::string suffix = "",
                    std::string result = "DONE", std::string id = "fixture") {
  replies.push_back({HTTP_METHOD_POST, "/v1.0/devices/actions", actionBody(type, instance, value, suffix),
                     actionResult(type, instance, result, id)});
}
static void query(std::string reply, int status = 200) {
  replies.push_back({HTTP_METHOD_GET, "/v1.0/devices/fixture", "", reply, status});
}
static void configureLoad()
{
  auto *profile = new WidgetProfile{};
  profile->count = 100;
  memset(profile->aliceCredential, '0', 58);
  for (int index = 0; index < profile->count; ++index) {
    auto &binding = profile->cards[index].alice;
    snprintf(binding.deviceId, sizeof(binding.deviceId), "load-%03d", index);
    binding.toggle = true;
  }
  aliceConfigure(*profile, 20);
  aliceFocus(0);
  delete profile;
}

static void stressPolling(uint32_t latency, int rateLimitEvery = 0)
{
  configureLoad();
  const uint32_t start = ticks, stop = ticks + 30 * 60 * 1000;
  uint32_t last[100]{}, firstSweep = 0, focusGap = 0, backgroundGap = 0;
  int touched = 0, reads = 0, throttles = 0;
  while (ticks < stop) {
    Job job{};
    if (!selectJob(job)) {
      ticks += 70; // idle worker wait
      continue;
    }
    const uint32_t sent = ticks;
    assert(job.query);
    ++reads;
    const bool limited = rateLimitEvery && reads % rateLimitEvery == 0;
    const std::string id = job.binding.deviceId;
    const std::string body = R"({"status":"ok","id":")" + id +
      R"(","state":"online","capabilities":[{"type":"devices.capabilities.on_off","state":{"instance":"on","value":true}}]})";
    replies.push_back({HTTP_METHOD_GET, "/v1.0/devices/" + id, "", body, limited ? 429 : 200, ESP_OK, latency});
    process(job, true, true);
    const auto event = pop();
    assert(event.index == job.index && event.toggle && event.available == !limited);
    if (limited) {
      ++throttles;
      const uint32_t deadline = state->cooldown;
      ticks = deadline - 1;
      Job forbidden{};
      assert(!selectJob(forbidden));
      ++ticks;
    } else {
      if (last[job.index]) {
        auto &gap = job.index == 0 ? focusGap : backgroundGap;
        gap = std::max(gap, sent - last[job.index]);
      } else if (++touched == 100) {
        firstSweep = ticks - start;
      }
      last[job.index] = sent;
    }
    ticks += 10; // worker wait after a request
  }
  empty();
  assert(focusGap);
  if (!rateLimitEvery) assert(touched == 100 && firstSweep && backgroundGap);
  else assert(throttles && touched > 1);
  printf("100 devices, HTTP %ums, simulated 30 min: %d reads, %d HTTP 429, %d devices read, max focus gap %.1fs",
         latency, reads, throttles, touched, focusGap / 1000.);
  if (firstSweep) printf(", first full pass %.1fs", firstSweep / 1000.);
  if (backgroundGap) printf(", max background gap %.1fs", backgroundGap / 1000.);
  puts("");
}

static void stressCommandBurst(uint32_t latency)
{
  configureLoad();
  int accepted = 0, sent = 0, confirmed = 0;
  for (int i = 0; i < 20; ++i) accepted += aliceCommand(0, 0, 20, Action::On);
  assert(accepted == 12);
  for (;;) {
    Job job{};
    if (!selectJob(job) || job.query) break;
    assert(job.index == 0 && job.action == Action::On);
    ++sent;
    const std::string id = job.binding.deviceId;
    const std::string body = R"({"devices":[{"id":")" + id +
      R"(","actions":[{"type":"devices.capabilities.on_off","state":{"instance":"on","value":true}}]}]})";
    replies.push_back({HTTP_METHOD_POST, "/v1.0/devices/actions", body, actionResult("on_off", "on", "DONE", id),
                       200, ESP_OK, latency});
    process(job, true, true);
    confirmed += pop().available;
    assert(replies.empty());
    ticks += 10;
  }
  const int withinDeadline = int(5999 / (latency + 10) + 1);
  assert(sent == std::min(accepted, withinDeadline));
  assert(confirmed == std::min(accepted, int((5999 - latency) / (latency + 10) + 1)));
  printf("20 queued taps at once, HTTP %ums: %d confirmed, %d sent without confirmation, %d expired before send, %d rejected immediately\n",
         latency, confirmed, sent - confirmed, accepted - sent, 20 - accepted);
}

static void overviewSnapshot()
{
  configureLoad();
  aliceFocus(-1);
  aliceOverview(true);
  int priorExchanges = completedExchanges;
  auto poll = [](int stamp, int expected, bool on) {
    Job job{};
    assert(selectJob(job) && job.overview && job.query);
    std::string body = R"({"status":"ok","devices":[)";
    for (int index = 0; index < 100; ++index) {
      const auto id = state->cards[index].binding.deviceId;
      if (index) body += ",";
      body += R"({"id":")" + std::string(id) + R"(","name":")" + std::string(220, 'x') +
              R"(","capabilities":[{"type":"devices.capabilities.on_off","last_updated":)" + std::to_string(stamp) +
              R"(,"state":{"instance":"on","value":)" + (on ? "true" : "false") + "}}]}";
    }
    body += "]}";
    assert(body.size() > maxBody && body.size() < overviewBody);
    replies.push_back({HTTP_METHOD_GET, "/v1.0/user/info", "", body, 200, ESP_OK, 600});
    process(job, true, true);
    int checked = 0;
    AliceEvent event{};
    while (alicePoll(event)) {
      assert(event.index == checked && event.available && event.value == on);
      ++checked;
    }
    assert(checked == expected);
    assert(state->overviewCards == uint32_t(expected));
    ticks += 8000;
  };
  poll(100, 100, true);
  poll(99, 0, false);
  poll(101, 100, false);
  assert(completedExchanges == priorExchanges + 3);
  printf("PASS: batch reads 100 devices in one 600ms request, ignores an older snapshot, applies 100 fresh changes on the next snapshot\n");
}

static constexpr auto knownState = R"({"status":"ok","id":"fixture","state":"online","capabilities":[
  {"type":"devices.capabilities.range","state":{"instance":"brightness","value":41}},
  {"type":"devices.capabilities.on_off","state":{"instance":"on","value":true}}]})";
int main() {
  AliceBinding binding{};
  binding.toggle = true;
  strcpy(binding.range, "brightness");
  strcpy(binding.holdScenario, "test-scenario");
  configure(binding);
  query(knownState);
  execute();
  auto event = pop(); assert(event.available && !event.toggle && event.value == 41);
  event = pop(); assert(event.available && event.toggle && event.value == 1);
  empty();
  for (const auto &on : {true, false}) {
    command("on_off", "on", on ? "true" : "false");
    assert(aliceCommand(0, 0, 7, on ? Action::On : Action::Off));
    execute();
    auto toggle = pop(); assert(toggle.available && toggle.toggle && toggle.value == on);
    empty();
  }
  command("range", "brightness", "53", R"(,"relative":false)");
  assert(aliceCommand(0, 52, 7, Action::Number));
  assert(aliceCommand(0, 53, 7, Action::Number));
  execute();
  event = pop(); assert(event.available && !event.toggle && event.value == 53);
  empty();
  replies.push_back({HTTP_METHOD_POST, "/v1.0/scenarios/test-scenario/actions", "", R"({"status":"ok","request_id":"fixture"})"});
  assert(aliceCommand(0, 0, 7, Action::Hold));
  execute();
  assert(state->lastError == nullptr);
  empty();
  replies.push_back({HTTP_METHOD_POST, "/v1.0/scenarios/test-scenario/actions", "", R"({"status":"error"})", 404});
  assert(aliceCommand(0, 0, 7, Action::Hold));
  execute();
  equal(state->lastError, "http_or_api_error");
  assert(state->lastHttp == 404);
  empty();

  binding = {};
  binding.relative = true;
  strcpy(binding.range, "channel");
  configure(binding);
  for (const int direction : {-1, 1}) {
    command("range", "channel", std::to_string(direction * 3), R"(,"relative":true)");
    assert(aliceCommand(0, direction, 7, Action::Number));
    assert(aliceCommand(0, direction * 2, 7, Action::Number));
    execute();
    event = pop(); assert(event.available && !event.toggle && event.value == 0);
    empty();
  }

  binding = {};
  binding.toggle = binding.powerButton = true;
  configure(binding);
  query(R"({"status":"ok","id":"fixture","state":"online"})");
  execute();
  event = pop(); assert(event.available && event.toggle && event.value == 0);
  command("on_off", "on", "true");
  assert(aliceCommand(0, 0, 7, Action::On));
  execute();
  event = pop(); assert(event.available && event.toggle && event.value == 0);
  empty();

  struct FixedCase { const char *type, *instance, *value; };
  for (const auto &test : std::vector<FixedCase>{
           {"on_off","on","true"}, {"on_off","on","false"},
           {"toggle","mute","true"}, {"toggle","mute","false"}, {"mode","thermostat",R"("cool")"},
           {"range","channel","1250"}, {"color_setting","rgb","16711680"},
           {"color_setting","hsv",R"({"h":130,"s":50,"v":60})"}, {"color_setting","temperature_k","3200"},
           {"color_setting","scene",R"("party")"}}) {
    binding = {};
    strcpy(binding.tapCommand.type, test.type);
    strcpy(binding.tapCommand.instance, test.instance);
    strcpy(binding.tapCommand.valueJson, test.value);
    configure(binding);
    assert(!aliceCommand(0, 0, 7, Action::On));
    assert(!aliceCommand(0, 0, 7, Action::Hold));
    assert(!aliceCommand(0, 2, 7, Action::Number));
    for (const auto &status : {"DONE", "ERROR"}) {
      command(test.type, test.instance, test.value, "", status);
      assert(aliceCommand(0, 0, 7, Action::FixedTap));
      execute();
      auto result = pop();
      const bool done = !strcmp(status, "DONE");
      assert(result.available == done && result.toggle && result.value == 0);
      if (done) assert(state->lastError == nullptr);
      else equal(state->lastError, "action_unconfirmed");
      empty();
    }
  }
  command("color_setting", "scene", R"("party")", "", "DONE", "other-device");
  assert(aliceCommand(0, 0, 7, Action::FixedTap));
  execute();
  assert(!pop().available);
  equal(state->lastError, "action_unconfirmed");
  empty();

  binding = {};
  binding.statusOnly = true;
  strcpy(binding.property.type, "float");
  strcpy(binding.property.instance, "pm2.5_density");
  strcpy(binding.property.unit, "ug/m3");
  configure(binding);
  query(R"({"status":"ok","id":"fixture","state":"online","properties":[
        {"type":"devices.properties.float","state":{"instance":"pm2.5_density","value":23.7}}]})");
  execute();
  event = pop(); assert(event.property); equal(event.readout, "23.7 ug/m3");
  event = pop(); assert(event.status && event.available && event.value == 1);
  empty();
  configure(binding);
  query(R"({"status":"ok","id":"fixture","state":"offline"})");
  execute();
  event = pop(); assert(event.property && !*event.readout);
  event = pop(); assert(event.status && event.available && event.value == 0);
  empty();
  strcpy(binding.property.type, "event");
  strcpy(binding.property.instance, "open");
  configure(binding);
  query(R"({"status":"ok","id":"fixture","state":"online","properties":[
        {"type":"devices.properties.event","state":{"instance":"open","value":"opened"}}]})");
  execute();
  event = pop(); assert(event.property); equal(event.readout, "opened");
  assert(pop().available);
  empty();

  binding = {};
  binding.toggle = true;
  configure(binding);
  assert(!aliceCommand(0, 0, 99, Action::On));
  assert(!aliceCommand(-1, 0, 7, Action::On));
  assert(!aliceCommand(1, 0, 7, Action::On));
  query(knownState);
  execute();
  assert(pop().available);
  empty();

  ticks += 7000;
  query(R"({"status":"error"})", 503);
  execute();
  empty(); // brief server failures preserve the last available state.
  ticks += 1600;
  replies.push_back({HTTP_METHOD_GET, "/v1.0/devices/fixture", "", "", 0, ESP_FAIL});
  replies.push_back({HTTP_METHOD_GET, "/v1.0/devices/fixture", "", "", 0, ESP_FAIL});
  execute();
  equal(state->lastError, "mock_transport_error");
  assert(state->lastHttp == 0); // ESP_FAIL is negative, never a positive HTTP status.
  empty(); // both transport attempts failed, but the last good state is still fresh.
  ticks += 16000;
  query("invalid json");
  execute();
  assert(!pop().available);
  empty();
  assert(aliceCommand(0, 0, 7, Action::On));
  replies.push_back({HTTP_METHOD_POST, "/v1.0/devices/actions", actionBody("on_off", "on", "true"), "", 0, ESP_FAIL});
  execute();
  equal(state->lastError, "mock_transport_error");
  assert(!pop().available);
  empty(); // POSTs must never be sent twice.
  ticks += 1600;
  query(knownState);
  execute();
  assert(pop().available);
  ticks += 6100;
  replies.push_back({HTTP_METHOD_GET, "/v1.0/devices/fixture", "", "", 0, ESP_FAIL});
  query(knownState);
  execute();
  assert(pop().available); // A closed keepalive connection may be retried for a GET.
  empty();
  for (const int code : {401, 403, 429}) {
    configure(binding);
    query(R"({"status":"error"})", code);
    execute();
    assert(!pop().available && !aliceCommand(0, 0, 7, Action::On));
    empty();
  }
  for (const bool wifi : {false, true}) {
    configure(binding);
    Job job{};
    assert(selectJob(job));
    process(job, wifi, false);
    equal(state->lastError, wifi ? "waiting_for_clock" : "wifi_offline");
    assert(!pop().available);
    empty();
  }
  printf("PASS: %d synthetic Yandex HTTP exchanges covering power, rotation, fixed actions, hold, state, sensors, and failures\n",
         completedExchanges);
  stressPolling(600);
  stressPolling(2200);
  stressPolling(600, 20);
  stressCommandBurst(600);
  stressCommandBurst(2200);
  overviewSnapshot();
}
