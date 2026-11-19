#include "widget_mqtt.h"
#include <WiFi.h>
#include <PubSubClient.h>
#include <freertos/queue.h>
#include <esp_heap_caps.h>
#include <math.h>
#include <errno.h>

// This worker exclusively owns DNS, TCP and MQTT. Never call LVGL here.
struct Configuration { WidgetProfile profile; uint32_t generation; };
struct Command { uint32_t generation; int index; double value; WidgetMqttAction action; };
static QueueHandle_t configurations, commands, events;
static Configuration *active;
static WiFiClient socketClient;
static PubSubClient client(socketClient);
static bool reportedConnected;
static void topic(char *buffer, size_t size, const WidgetCard &card, bool command = false)
{ snprintf(buffer, size, "/devices/%s/controls/%s%s", card.device, card.control, command ? "/on" : ""); }
static bool bound(const WidgetCard &card)
{ return card.kind != WidgetKind::Group && card.kind != WidgetKind::Media && card.device[0] && card.control[0]; }
static const char *stateTopic(const WidgetCard &card, char (&buffer)[224])
{
  if (card.mqtt.custom) return card.mqtt.switchOnly ? "" : card.mqtt.rangeState;
  if (!bound(card)) return "";
  topic(buffer, sizeof(buffer), card);
  return buffer;
}
static bool subscribeOnce(int index, const char *path)
{
  if (!*path) return true;
  for (int i = 0; i < index; i++)
  {
    const auto &card = active->profile.cards[i];
    char buffer[224];
    if (!strcmp(path, stateTopic(card, buffer)) ||
        (card.mqtt.tap == WidgetTapMode::Toggle && !card.mqtt.commandState && !strcmp(path, card.mqtt.tapState))) return true;
  }
  return client.subscribe(path, 1);
}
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
  if (!active || length > 256) return;
  char text[257]; memcpy(text, payload, length); text[length] = 0;
  if (memchr(text, 0, length)) return;
  char *end; errno = 0;
  double value = strtod(text, &end);
  const bool consumed = end != text;
  while (*end == ' ' || *end == '\r' || *end == '\n' || *end == '\t') end++;
  const bool numeric = consumed && !*end && !errno && isfinite(value);
  for (int i = 0; i < active->profile.count; i++)
  {
    const auto &card = active->profile.cards[i];
    char buffer[224];
    if (!strcmp(stateTopic(card, buffer), incomingTopic))
    {
      WidgetMqttEvent event = { active->generation, i, numeric, numeric ? value : 0 };
      if (card.sensor) {
        event.property = true;
        event.numericReading = numeric;
        event.available = numeric || (length > 0 && length <= 64);
        if (event.available && !numeric) strlcpy(event.readout, text, sizeof(event.readout));
      }
      xQueueSend(events, &event, 0);
    }
    if (card.mqtt.tap == WidgetTapMode::Toggle && !card.mqtt.commandState && !strcmp(card.mqtt.tapState, incomingTopic))
    {
      const bool on = !strcmp(text, card.mqtt.onState), off = !strcmp(text, card.mqtt.offState);
      WidgetMqttEvent event = { active->generation, i, on || off, on ? 1.0 : 0.0, true };
      xQueueSend(events, &event, 0);
    }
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
          char buffer[224];
          const char *range = stateTopic(card, buffer), *toggle = card.mqtt.tapState;
          if (!subscribeOnce(i, range) ||
              (card.mqtt.tap == WidgetTapMode::Toggle && !card.mqtt.commandState && strcmp(range, toggle) && !subscribeOnce(i, toggle)))
          { client.disconnect(); connectionEvent(false); break; }
          if (!card.mqtt.custom && bound(card) && card.kind == WidgetKind::Scenario)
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
      const auto &mqtt = card.mqtt;
      if (card.sensor) continue;
      char legacyTopic[228], number[40];
      const char *target = nullptr, *value = nullptr;
      if (command.action == WidgetMqttAction::Number && isfinite(command.value))
      {
        if (mqtt.custom) target = mqtt.switchOnly ? nullptr : mqtt.rangeCommand;
        else if (bound(card)) { topic(legacyTopic, sizeof(legacyTopic), card, true); target = legacyTopic; }
        snprintf(number, sizeof(number), "%.12g", command.value);
        value = number;
      }
      else if (mqtt.custom && command.action == WidgetMqttAction::On && (mqtt.tap == WidgetTapMode::Toggle || mqtt.tap == WidgetTapMode::Action))
      { target = mqtt.onTopic; value = mqtt.onPayload; }
      else if (mqtt.custom && command.action == WidgetMqttAction::Off && mqtt.tap == WidgetTapMode::Toggle)
      { target = mqtt.offTopic[0] ? mqtt.offTopic : mqtt.onTopic; value = mqtt.offPayload; }
      else if (mqtt.custom && command.action == WidgetMqttAction::Hold)
      { target = mqtt.holdTopic; value = mqtt.holdPayload; }
      if (!target || !*target || !value)continue;
      if (!client.publish(target,value,false)){client.disconnect(); connectionEvent(false);}
      else if(mqtt.commandState && (command.action==WidgetMqttAction::On || command.action==WidgetMqttAction::Off)){
        WidgetMqttEvent event={active->generation,command.index,true,command.action==WidgetMqttAction::On ? 1.0 : 0.0,true};
        xQueueSend(events,&event,0);
      }
    }
    vTaskDelay(pdMS_TO_TICKS(15));
  }
}
void widgetMqttBegin()
{
  configurations = xQueueCreate(1, sizeof(Configuration *));
  commands = xQueueCreate(16, sizeof(Command));
  // A retained-state burst may contain a switch and a range for each card.
  events = xQueueCreateWithCaps(2 * WidgetCardLimit + 1, sizeof(WidgetMqttEvent), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  if (!configurations || !commands || !events) abort();
  if (xTaskCreate(mqttWorker, "widget-mqtt", 6144, nullptr, 1, nullptr) != pdPASS) abort();
}
void widgetMqttConfigure(const WidgetProfile &profile, uint32_t generation)
{
  auto *next = (Configuration *)heap_caps_malloc(sizeof(Configuration), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  if (!next) return;
  next->profile = profile; next->generation = generation;
  Configuration *pending;
  if (xQueueReceive(configurations, &pending, 0) == pdTRUE)
  { memset(pending->profile.password, 0, sizeof(pending->profile.password)); free(pending); }
  if (xQueueSend(configurations, &next, 0) != pdTRUE) { memset(next, 0, sizeof(*next)); free(next); }
}
bool widgetMqttCommand(int index, double value, uint32_t generation, WidgetMqttAction action)
{ Command command = { generation, index, value, action }; return xQueueSend(commands, &command, 0) == pdTRUE; }
bool widgetMqttPoll(WidgetMqttEvent &event)
{ return xQueueReceive(events, &event, 0) == pdTRUE; }
