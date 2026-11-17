#include "widget_mqtt.h"
#include <WiFi.h>
#include <PubSubClient.h>
#include <freertos/queue.h>
#include <math.h>
#include <errno.h>

// This worker exclusively owns DNS, TCP and MQTT. Never call LVGL here.
struct Configuration { WidgetProfile profile; uint32_t generation; };
struct Command { uint32_t generation; int index; double value; };
static QueueHandle_t configurations, commands, events;
static Configuration *active;
static WiFiClient socketClient;
static PubSubClient client(socketClient);
static bool reportedConnected;
static void topic(char *buffer, size_t size, const WidgetCard &card, bool command = false)
{ snprintf(buffer, size, "/devices/%s/controls/%s%s", card.device, card.control, command ? "/on" : ""); }
static bool bound(const WidgetCard &card)
{ return card.kind != WidgetKind::Group && card.kind != WidgetKind::Media && card.device[0] && card.control[0]; }
static void connectionEvent(bool connected)
{
  // Disconnect must never be lost behind a burst of retained values.
  if (!connected) xQueueReset(events);
  WidgetMqttEvent event = { active ? active->generation : 0, -1, connected, 0 };
  xQueueSend(events, &event, 0);
  reportedConnected = connected;
}
static void received(char *incomingTopic, byte *payload, unsigned int length)
{
  if (!active || length == 0 || length > 64) return;
  char text[65]; memcpy(text, payload, length); text[length] = 0;
  if (memchr(text, 0, length)) return;
  char *end; errno = 0;
  double value = strtod(text, &end);
  while (*end == ' ' || *end == '\r' || *end == '\n' || *end == '\t') end++;
  if (end == text || *end || errno || !isfinite(value)) return;
  for (int i = 0; i < active->profile.count; i++)
  {
    const auto &card = active->profile.cards[i];
    if (!bound(card)) continue;
    char stateTopic[224]; topic(stateTopic, sizeof(stateTopic), card);
    if (strcmp(stateTopic, incomingTopic)) continue;
    WidgetMqttEvent event = { active->generation, i, true, value };
    xQueueSend(events, &event, 0);
  }
}
static void mqttWorker(void *)
{
  client.setBufferSize(768);
  client.setSocketTimeout(1);
  client.setKeepAlive(15);
  client.setCallback(received);
  socketClient.setTimeout(1000);
  uint32_t reconnectAt = 0;
  for (;;)
  {
    Configuration *next = nullptr;
    if (xQueueReceive(configurations, &next, 0) == pdTRUE)
    {
      client.disconnect(); socketClient.stop();
      if (active) { memset(active->profile.password, 0, sizeof(active->profile.password)); free(active); }
      active = next;
      connectionEvent(false); reconnectAt = 0;
      xQueueReset(commands);
      client.setServer(active->profile.host, active->profile.port);
    }
    bool connected = client.connected() && WiFi.status() == WL_CONNECTED;
    if (!connected && reportedConnected) { client.disconnect(); socketClient.stop(); connectionEvent(false); }
    if (active && active->profile.host[0] && WiFi.status() == WL_CONNECTED && !connected &&
        (reconnectAt == 0 || (int32_t)(millis() - reconnectAt) >= 0))
    {
      reconnectAt = millis() + 5000;
      String id = "MediaKnob-" + WiFi.macAddress(); id.replace(":", "");
      connected = client.connect(id.c_str(), (active->profile.username[0] || active->profile.password[0]) ? active->profile.username : nullptr,
                                 active->profile.password[0] ? active->profile.password : nullptr);
      if (connected)
      {
        connectionEvent(true);
        for (int i = 0; i < active->profile.count; i++)
        {
          const auto &card = active->profile.cards[i];
          if (!bound(card)) continue;
          char stateTopic[224]; topic(stateTopic, sizeof(stateTopic), card);
          if (!client.subscribe(stateTopic)) { client.disconnect(); connectionEvent(false); break; }
          if (card.kind == WidgetKind::Scenario)
          { WidgetMqttEvent event = {active->generation, i, true, 0}; xQueueSend(events, &event, 0); }
        }
      }
    }
    if (connected) client.loop();
    Command command;
    for (int budget = 0; budget < 8 && xQueueReceive(commands, &command, 0) == pdTRUE; budget++)
    {
      if (!active || command.generation != active->generation || !client.connected() ||
          command.index < 0 || command.index >= active->profile.count) continue;
      const auto &card = active->profile.cards[command.index];
      if (!bound(card) || !isfinite(command.value)) continue;
      char commandTopic[228], value[40]; topic(commandTopic, sizeof(commandTopic), card, true);
      snprintf(value, sizeof(value), "%.10g", command.value);
      if (!client.publish(commandTopic, value, false)) { client.disconnect(); connectionEvent(false); }
    }
    vTaskDelay(pdMS_TO_TICKS(15));
  }
}
void widgetMqttBegin()
{
  configurations = xQueueCreate(1, sizeof(Configuration *));
  commands = xQueueCreate(16, sizeof(Command));
  events = xQueueCreate(64, sizeof(WidgetMqttEvent));
  if (!configurations || !commands || !events) abort();
  if (xTaskCreate(mqttWorker, "widget-mqtt", 6144, nullptr, 1, nullptr) != pdPASS) abort();
}
void widgetMqttConfigure(const WidgetProfile &profile, uint32_t generation)
{
  auto *next = (Configuration *)malloc(sizeof(Configuration));
  if (!next) return;
  next->profile = profile; next->generation = generation;
  Configuration *pending;
  if (xQueueReceive(configurations, &pending, 0) == pdTRUE)
  { memset(pending->profile.password, 0, sizeof(pending->profile.password)); free(pending); }
  if (xQueueSend(configurations, &next, 0) != pdTRUE) { memset(next, 0, sizeof(*next)); free(next); }
}
bool widgetMqttCommand(int index, double value, uint32_t generation)
{ Command command = { generation, index, value }; return xQueueSend(commands, &command, 0) == pdTRUE; }
bool widgetMqttPoll(WidgetMqttEvent &event)
{ return xQueueReceive(events, &event, 0) == pdTRUE; }
