#include <mbedtls/platform.h>
#include <esp_heap_caps.h>
#include <Arduino.h>
#include <Preferences.h>
#include <esp_heap_caps.h>
#include <esp_system.h>
#include <math.h>
#include <cJSON.h>
#include "lcd_bsp.h"
#include "lcd_bl_pwm_bsp.h"
#include "cst816.h"
#include "bidi_switch_knob.h"
#include "freertos/queue.h"
#include "network_bsp.h"
#include "icon_bsp.h"
#include "media_view.h"
#include "touch_policy.h"
#include "widget_bsp.h"
#include "power_bsp.h"
#include "electric_demo.h"
#include "honeycomb.h"

LV_FONT_DECLARE(media_font_18);

static lv_obj_t *volumeArc, *volumeLabel, *titleLabel, *artistLabel, *statusLabel, *progressBar, *networkLabel;
static bool stateFromWifi = false;
static lv_obj_t *channelLabel;
static lv_obj_t *playGlyph, *pauseGlyph;
static lv_obj_t *transportMenu;
static lv_obj_t *transportButtons[3];
static constexpr int MediaButtonSize = 40, MediaButtonSpacing = 60, MediaButtonHitPadding = 10;
static_assert(MediaButtonSize + 2 * MediaButtonHitPadding <= MediaButtonSpacing, "media hit zones must not overlap");
static bool menuOpen = false, touchMoved = false;
static bool contactHandled = false;
static lv_point_t touchOrigin;
static uint32_t touchStarted = 0;
static uint32_t menuLastUsed = 0;
static char mixerTarget[21] = "master";
static bool mixerAvailable = false, selectionPending = false;
static int selectionRequest = 0;
static uint32_t selectionStarted = 0;
static knob_handle_t knob;
static uint32_t lastState = 0, lastHello = 0;
static bool hasState = false, online = false;
static int currentVolume = -1;
static bool muted = false;
static char incoming[4097];
static size_t incomingSize = 0;
static bool dropLine = false;
static Preferences displaySettings;
static int displayBrightness = 78;

static void hello(bool wifi = false)
{
  cJSON *root = cJSON_CreateObject();
  cJSON_AddStringToObject(root,"type","hello"); cJSON_AddNumberToObject(root,"version",1);
  cJSON_AddStringToObject(root,"firmware","MediaKnob-0.19.29");
  cJSON_AddNumberToObject(root,"brightness",displayBrightness); powerAddState(root);
  char *message = cJSON_PrintUnformatted(root);
  if (message) { if (wifi) networkSend(message); else Serial.println(message); cJSON_free(message); }
  cJSON_Delete(root);
  lastHello = millis();
}

static void sendCommand(const char *type)
{
  if (!online) return;
  powerHaptic();
  char message[80]; snprintf(message, sizeof(message), "{\"type\":\"%s\"}", type);
  if (stateFromWifi) networkSend(message); else Serial.println(message);
}

static void showMenu(bool visible)
{
  menuOpen = visible; menuLastUsed = millis();
  if (visible) lv_obj_clear_flag(transportMenu, LV_OBJ_FLAG_HIDDEN);
  else lv_obj_add_flag(transportMenu, LV_OBJ_FLAG_HIDDEN);
}

static void dispatchSwipe(TouchPolicy::Swipe direction)
{
  if (direction == TouchPolicy::Swipe::Down && menuOpen) { showMenu(false); return; }
  if (direction == TouchPolicy::Swipe::Down) { electricDemoOpenOverview(); return; }
  if (widgetSwipe(direction)) { powerHaptic(HapticCue::Swipe); if (menuOpen) showMenu(false); return; }
  if (direction == TouchPolicy::Swipe::Up) { showMenu(true); return; }
  if (!online || selectionPending) return;
  mediaViewSwipe(direction == TouchPolicy::Swipe::Left ? 1 : -1);
  selectionRequest = selectionRequest >= 2147483647 ? 1 : selectionRequest + 1;
  selectionPending = true; selectionStarted = millis(); powerHaptic(HapticCue::Swipe);
  char message[120];
  snprintf(message, sizeof(message), "{\"type\":\"mixer_select\",\"delta\":%d,\"request\":%d}", direction == TouchPolicy::Swipe::Left ? 1 : -1, selectionRequest);
  if (stateFromWifi) networkSend(message); else Serial.println(message);
}

static void trackTouch(lv_event_t *event)
{
  auto *input = lv_indev_get_act();
  if (!input) return;
  lv_point_t point; lv_indev_get_point(input, &point);
  if (lv_event_get_code(event) == LV_EVENT_PRESSED)
  { touchOrigin = point; touchMoved = false; contactHandled = false; touchStarted = millis(); }
  else
  {
    const int dx = point.x - touchOrigin.x, dy = point.y - touchOrigin.y;
    if (TouchPolicy::moved(dx, dy)) touchMoved = true;
    const auto direction = TouchPolicy::swipe(dx, dy);
    if (!contactHandled && direction != TouchPolicy::Swipe::None)
    {
      contactHandled = true; touchMoved = true;
      dispatchSwipe(direction);
      if (lv_event_get_code(event) != LV_EVENT_RELEASED) lv_indev_wait_release(input);
    }
  }
  if (menuOpen) menuLastUsed = millis();
}

static bool mediaGesture(const char *action)
{
  if (!online || !strcmp(action,"none")) return false;
  if (strcmp(action,"mute")) { sendCommand(action); return true; }
  if (!mixerAvailable) return false;
  powerHaptic();
  char command[120]; snprintf(command,sizeof(command),"{\"type\":\"mixer_mute\",\"target\":\"%s\"}",mixerTarget);
  if(stateFromWifi)networkSend(command);else Serial.println(command);
  return true;
}
static void onCenter(lv_event_t *event)
{
  if (touchMoved || contactHandled) return;
  if (!widgetMediaActive())
  {
    if (lv_event_get_code(event) == LV_EVENT_LONG_PRESSED && widgetHold()) { contactHandled = true; powerHaptic(); }
    if (lv_event_get_code(event) == LV_EVENT_SHORT_CLICKED && TouchPolicy::tap(touchMoved, (uint32_t)(millis() - touchStarted))) { widgetTap(); powerHaptic(); }
    return;
  }
  if (selectionPending) return;
  if (lv_event_get_code(event) == LV_EVENT_SHORT_CLICKED)
  {
    if (!TouchPolicy::tap(touchMoved, (uint32_t)(millis() - touchStarted))) return;
    if (menuOpen) showMenu(false);
    else mediaGesture(widgetMediaCard()->mediaTap);
  }
  if (lv_event_get_code(event) == LV_EVENT_LONG_PRESSED) contactHandled = mediaGesture(widgetMediaCard()->mediaHold);
}

static void onTrack(lv_event_t *event)
{
  if (!TouchPolicy::tap(touchMoved, (uint32_t)(millis() - touchStarted))) return;
  menuLastUsed = millis();
  sendCommand((const char *)lv_event_get_user_data(event));
}

static lv_obj_t *label(const char *text, int width, int y)
{
  auto *obj = lv_label_create(lv_scr_act());
  lv_obj_set_width(obj, width);
  lv_obj_set_style_text_align(obj, LV_TEXT_ALIGN_CENTER, 0);
  lv_obj_set_style_text_font(obj, &media_font_18, 0);
  lv_label_set_text(obj, text);
  lv_obj_align(obj, LV_ALIGN_TOP_MID, 0, y);
  return obj;
}

static void hideReadouts()
{
  lv_obj_t *items[] = { volumeLabel, titleLabel, artistLabel, statusLabel, channelLabel, networkLabel, progressBar };
  for (auto *item : items) if (item) lv_obj_add_flag(item, LV_OBJ_FLAG_HIDDEN);
}

// Native LVGL strokes use a 24px Lucide-style grid; points outlive lv_line.
static const lv_point_t playPoints[] = { {8, 5}, {18, 12}, {8, 19}, {8, 5} };
static const lv_point_t pauseLeftPoints[] = { {8, 5}, {8, 19} };
static const lv_point_t pauseRightPoints[] = { {16, 5}, {16, 19} };
static const lv_point_t previousPoints[] = { {18, 5}, {8, 12}, {18, 19}, {18, 5} };
static const lv_point_t previousBarPoints[] = { {5, 5}, {5, 19} };
static const lv_point_t nextPoints[] = { {6, 5}, {16, 12}, {6, 19}, {6, 5} };
static const lv_point_t nextBarPoints[] = { {19, 5}, {19, 19} };

static void glyphStroke(lv_obj_t *parent, const lv_point_t *points, uint16_t count)
{
  auto *line = lv_line_create(parent);
  lv_line_set_points(line, points, count);
  lv_obj_set_pos(line, 0, 0);
  lv_obj_set_style_line_color(line, lv_color_hex(0xFAFAFA), 0);
  lv_obj_set_style_line_width(line, 2, 0);
  lv_obj_set_style_line_rounded(line, true, 0);
  lv_obj_clear_flag(line, LV_OBJ_FLAG_CLICKABLE);
}

static lv_obj_t *glyphContainer(lv_obj_t *button)
{
  auto *glyph = lv_obj_create(button);
  lv_obj_remove_style_all(glyph);
  lv_obj_set_size(glyph, 24, 24);
  lv_obj_center(glyph);
  lv_obj_clear_flag(glyph, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
  return glyph;
}

static void setPlaybackGlyph(bool playing)
{
  if (playing)
  {
    lv_obj_add_flag(playGlyph, LV_OBJ_FLAG_HIDDEN);
    lv_obj_clear_flag(pauseGlyph, LV_OBJ_FLAG_HIDDEN);
  }
  else
  {
    lv_obj_add_flag(pauseGlyph, LV_OBJ_FLAG_HIDDEN);
    lv_obj_clear_flag(playGlyph, LV_OBJ_FLAG_HIDDEN);
  }
}

static float smoothUnion(float a, float b)
{
  const float blend = 48.0f;
  const float h = fmaxf(blend - fabsf(a - b), 0.0f) / blend;
  return fminf(a, b) - h * h * blend * 0.25f;
}

static void createMenuShape(lv_obj_t *parent)
{
  // The peanut's upper contour is filled down to the physical screen edge.
  const int width = 200, height = 90;
  auto *buffer = heap_caps_calloc(1, LV_IMG_BUF_SIZE_TRUE_COLOR_ALPHA(width, height), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  assert(buffer);
  auto *canvas = lv_canvas_create(parent);
  lv_canvas_set_buffer(canvas, buffer, width, height, LV_IMG_CF_TRUE_COLOR_ALPHA);
  lv_obj_set_pos(canvas, 10, 18);
  lv_obj_clear_flag(canvas, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
  auto *image = lv_canvas_get_img(canvas);
  for (int x = 0; x < width; x++)
  {
    float columnDistance = INFINITY;
    for (int y = 0; y < height; y++)
    {
    const float px = x + 0.5f, py = y + 0.5f;
    const float left = hypotf(px - 40, py - 38) - 24;
    const float middle = hypotf(px - 100, py - 56) - 24;
    const float right = hypotf(px - 160, py - 38) - 24;
    columnDistance = fminf(columnDistance, smoothUnion(smoothUnion(left, middle), right));
    const float distance = columnDistance;
    const auto alpha = (lv_opa_t)(fminf(fmaxf(0.5f - distance, 0.0f), 1.0f) * 255);
    lv_img_buf_set_px_color(image, x, y, lv_color_hex(distance > -1.2f ? 0x3F3F46 : 0x18181B));
    lv_img_buf_set_px_alpha(image, x, y, alpha);
    }
  }
  lv_obj_invalidate(canvas);
}

static void createUi()
{
  lv_obj_set_style_bg_color(lv_scr_act(), lv_color_hex(0x09090B), 0);
  lv_obj_set_style_text_color(lv_scr_act(), lv_color_hex(0xFAFAFA), 0);
  lv_obj_clear_flag(lv_scr_act(), LV_OBJ_FLAG_SCROLLABLE);
  mediaViewBegin(lv_scr_act());
  iconInit(mediaViewContent());
  volumeArc = lv_arc_create(mediaViewContent());
  lv_obj_set_size(volumeArc, 342, 342);
  lv_obj_center(volumeArc);
  lv_arc_set_rotation(volumeArc, 0);
  lv_arc_set_bg_angles(volumeArc, 130, 50); // 80-degree lower gap leaves space around the dock.
  lv_arc_set_range(volumeArc, 0, 100);
  lv_arc_set_mode(volumeArc, LV_ARC_MODE_NORMAL);
  lv_arc_set_value(volumeArc, 0);
  lv_obj_remove_style(volumeArc, NULL, LV_PART_KNOB);
  lv_obj_clear_flag(volumeArc, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_set_style_arc_width(volumeArc, 8, LV_PART_MAIN);
  lv_obj_set_style_arc_width(volumeArc, 8, LV_PART_INDICATOR);
  lv_obj_set_style_arc_color(volumeArc, lv_color_hex(0x27272A), LV_PART_MAIN);
  lv_obj_set_style_arc_color(volumeArc, lv_color_hex(0x3B82F6), LV_PART_INDICATOR);
  mediaViewAttachArc(volumeArc);
  statusLabel = label("Ожидание ПК", 240, 32);
  lv_obj_set_style_text_color(statusLabel, lv_color_hex(0x3B82F6), 0);
  channelLabel = label("Общая громкость", 264, 117);
  lv_label_set_long_mode(channelLabel, LV_LABEL_LONG_SCROLL_CIRCULAR);
  titleLabel = label("Waveshare Companion", 244, 211);
  lv_label_set_long_mode(titleLabel, LV_LABEL_LONG_SCROLL_CIRCULAR);
  artistLabel = label("Свайп — выбор приложения", 244, 236);
  lv_label_set_long_mode(artistLabel, LV_LABEL_LONG_SCROLL_CIRCULAR);
  volumeLabel = label("--", 220, 149);
  lv_obj_set_style_text_font(volumeLabel, &lv_font_montserrat_48, 0);

  auto *center = lv_obj_create(lv_scr_act());
  lv_obj_set_size(center, 360, 360);
  lv_obj_set_pos(center, 0, 0);
  lv_obj_set_style_bg_opa(center, LV_OPA_TRANSP, 0);
  lv_obj_set_style_border_width(center, 0, 0);
  lv_obj_clear_flag(center, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_add_event_cb(center, onCenter, LV_EVENT_SHORT_CLICKED, NULL);
  lv_obj_add_event_cb(center, onCenter, LV_EVENT_LONG_PRESSED, NULL);
  lv_obj_add_event_cb(center, trackTouch, LV_EVENT_PRESSED, NULL);
  lv_obj_add_event_cb(center, trackTouch, LV_EVENT_PRESSING, NULL);
  lv_obj_add_event_cb(center, trackTouch, LV_EVENT_RELEASED, NULL);

  progressBar = lv_bar_create(lv_scr_act());
  lv_obj_set_size(progressBar, 208, 5);
  lv_obj_align(progressBar, LV_ALIGN_TOP_MID, 0, 261);
  lv_bar_set_range(progressBar, 0, 1000);
  lv_obj_set_style_bg_color(progressBar, lv_color_hex(0x3B82F6), LV_PART_INDICATOR);

  transportMenu = lv_obj_create(lv_scr_act());
  lv_obj_set_size(transportMenu, 220, 94);
  lv_obj_set_pos(transportMenu, 70, 266);
  lv_obj_set_style_bg_opa(transportMenu, LV_OPA_TRANSP, 0);
  lv_obj_set_style_border_width(transportMenu, 0, 0);
  lv_obj_set_style_radius(transportMenu, 0, 0);
  lv_obj_set_style_pad_all(transportMenu, 0, 0);
  lv_obj_clear_flag(transportMenu, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_add_event_cb(transportMenu, trackTouch, LV_EVENT_PRESSED, NULL);
  lv_obj_add_event_cb(transportMenu, trackTouch, LV_EVENT_PRESSING, NULL);
  lv_obj_add_event_cb(transportMenu, trackTouch, LV_EVENT_RELEASED, NULL);
  createMenuShape(transportMenu);
  const char *commands[] = { "previous", "play_pause", "next" };
  for (int i = 0; i < 3; i++)
  {
    auto *button = lv_btn_create(transportMenu);
    transportButtons[i] = button;
    lv_obj_set_size(button, MediaButtonSize, MediaButtonSize);
    lv_obj_set_ext_click_area(button, MediaButtonHitPadding);
    lv_obj_set_pos(button, 30 + i * 60, i == 1 ? 54 : 36);
    lv_obj_set_style_bg_color(button, lv_color_hex(i == 1 ? 0x3B82F6 : 0x18181B), 0);
    lv_obj_set_style_bg_opa(button, i == 1 ? LV_OPA_COVER : LV_OPA_TRANSP, 0);
    lv_obj_set_style_bg_color(button, lv_color_hex(0x27272A), LV_STATE_PRESSED);
    lv_obj_set_style_border_color(button, lv_color_hex(0x3F3F46), 0);
    lv_obj_set_style_border_opa(button, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(button, 0, 0);
    lv_obj_set_style_radius(button, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_pad_all(button, 0, 0);
    lv_obj_set_style_shadow_width(button, 0, 0);
    lv_obj_add_event_cb(button, onTrack, LV_EVENT_SHORT_CLICKED, (void *)commands[i]);
    lv_obj_add_event_cb(button, trackTouch, LV_EVENT_PRESSED, NULL);
    lv_obj_add_event_cb(button, trackTouch, LV_EVENT_PRESSING, NULL);
    lv_obj_add_event_cb(button, trackTouch, LV_EVENT_RELEASED, NULL);
    auto *glyph = glyphContainer(button);
    if (i == 0)
    {
      glyphStroke(glyph, previousPoints, 4);
      glyphStroke(glyph, previousBarPoints, 2);
    }
    else if (i == 2)
    {
      glyphStroke(glyph, nextPoints, 4);
      glyphStroke(glyph, nextBarPoints, 2);
    }
    else
    {
      playGlyph = glyph;
      glyphStroke(playGlyph, playPoints, 4);
      pauseGlyph = glyphContainer(button);
      glyphStroke(pauseGlyph, pauseLeftPoints, 2);
      glyphStroke(pauseGlyph, pauseRightPoints, 2);
      setPlaybackGlyph(true);
    }
  }
  networkLabel = label("USB · MediaKnob", 250, 316);
  showMenu(false);
  hideReadouts();
}

static const char *stringValue(cJSON *root, const char *key, const char *fallback)
{
  const auto *value = cJSON_GetObjectItemCaseSensitive(root, key);
  return cJSON_IsString(value) && value->valuestring ? value->valuestring : fallback;
}

static void setChangedText(lv_obj_t *obj, const char *text)
{
  // Preserve the scrolling animation while the host repeats the same metadata.
  if (strcmp(lv_label_get_text(obj), text) != 0) lv_label_set_text(obj, text);
}

static void processLine(const char *line, bool fromWifi = false)
{
  cJSON *root = cJSON_Parse(line);
  if (!root) return;
  const char *type = stringValue(root, "type", "");
  const auto *version = cJSON_GetObjectItemCaseSensitive(root, "version");
  if (!cJSON_IsNumber(version) || version->valuedouble != 1) { cJSON_Delete(root); return; }
  if (electricDemoReceive(root)) { cJSON_Delete(root); return; }
  if (!fromWifi && networkHandleUsb(root)) { cJSON_Delete(root); return; }
  int powerCommand = powerReceive(root);
  if (powerCommand)
  {
    hello(fromWifi); powerTakeChanged();
    cJSON_Delete(root); return;
  }
  if (widgetReceive(root, fromWifi))
  {
    if (!widgetMediaActive() && menuOpen) showMenu(false);
    cJSON_Delete(root); return;
  }
  if (mediaViewReceiveText(root, fromWifi) || iconReceive(root, fromWifi)) { cJSON_Delete(root); return; }
  if (strcmp(type, "hello") == 0) hello(fromWifi);
  if (strcmp(type, "brightness") == 0)
  {
    const auto *value = cJSON_GetObjectItemCaseSensitive(root, "value");
    if (cJSON_IsNumber(value) && value->valuedouble == value->valueint && value->valueint >= 1 && value->valueint <= 100)
    {
      if (displayBrightness != value->valueint)
      {
        displayBrightness = value->valueint;
        displaySettings.putUChar("brightness", displayBrightness);
      }
      powerSetBrightness(displayBrightness);
      hello(fromWifi);
    }
  }
  if (strcmp(type, "state") == 0)
  {
    const auto *ack = cJSON_GetObjectItemCaseSensitive(root, "mixerRequest");
    if (selectionPending && (!cJSON_IsNumber(ack) || ack->valuedouble != selectionRequest)) { lastState = millis(); cJSON_Delete(root); return; }
    selectionPending = false;
    const char *id = stringValue(root, "mixerId", "master");
    bool validId = !strcmp(id, "master") || (strlen(id) == 20 && !strncmp(id, "app:", 4));
    if (validId && strcmp(id, "master")) for (int i = 4; i < 20; i++) if (!isxdigit((unsigned char)id[i])) validId = false;
    if (!validId) { cJSON_Delete(root); return; }
    strlcpy(mixerTarget, id, sizeof(mixerTarget));
    mediaViewState(id, stringValue(root, "title", ""), stringValue(root, "artist", ""), stringValue(root, "playback", "Closed"),
                   stringValue(root, "metadataKey", ""));
    iconSetTarget(mixerTarget);
    const auto *available = cJSON_GetObjectItemCaseSensitive(root, "mixerAvailable");
    mixerAvailable = available ? cJSON_IsTrue(available) : true;
    setChangedText(channelLabel, stringValue(root, "mixerName", "Общая громкость"));
    const auto *volume = cJSON_GetObjectItemCaseSensitive(root, "volume");
    currentVolume = cJSON_IsNumber(volume) ? constrain(volume->valueint, 0, 100) : -1;
    muted = cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(root, "muted"));
    auto rgb=[&](const char *key,uint32_t fallback){
      auto *field=cJSON_GetObjectItemCaseSensitive(root,key);
      return cJSON_IsNumber(field)&&field->valuedouble==field->valueint&&field->valueint>=0&&field->valueint<=0xFFFFFF ? (uint32_t)field->valueint : fallback;
    };
    mediaViewColors(rgb("volumeColor",0x3B82F6),rgb("muteColor",0xE87987));
    mediaViewVolume(mixerTarget, currentVolume, muted);
    if (currentVolume >= 0) lv_label_set_text_fmt(volumeLabel, "%d%%", currentVolume);
    else lv_label_set_text(volumeLabel, "--");
    const char *playback = stringValue(root, "playback", "Closed");
    setPlaybackGlyph(!strcmp(playback, "Playing"));
    bool closed = strcmp(playback, "Closed") == 0;
    const char *title = stringValue(root, "title", "");
    setChangedText(titleLabel, closed ? "Нет активного плеера" : (title[0] ? title : "Без названия"));
    setChangedText(artistLabel, closed ? "Запустите музыку на компьютере" : stringValue(root, "artist", ""));
    const auto *index = cJSON_GetObjectItemCaseSensitive(root, "mixerIndex");
    const auto *count = cJSON_GetObjectItemCaseSensitive(root, "mixerCount");
    if (!mixerAvailable) lv_label_set_text(statusLabel, "Приложение закрыто");
    else if (muted) lv_label_set_text(statusLabel, "Канал без звука");
    else if (cJSON_IsNumber(index) && cJSON_IsNumber(count)) lv_label_set_text_fmt(statusLabel, "%d / %d · Свайп", index->valueint, count->valueint);
    else lv_label_set_text(statusLabel, "Микшер приложений");
    const auto *position = cJSON_GetObjectItemCaseSensitive(root, "position");
    const auto *duration = cJSON_GetObjectItemCaseSensitive(root, "duration");
    double ratio = cJSON_IsNumber(position) && cJSON_IsNumber(duration) && duration->valuedouble > 0
      ? position->valuedouble / duration->valuedouble : 0;
    lv_bar_set_value(progressBar, (int)(constrain(ratio, 0.0, 1.0) * 1000), LV_ANIM_OFF);
    hideReadouts();
    lastState = millis(); hasState = online = true;
    stateFromWifi = fromWifi;
  }
  if (strcmp(type, "ping") == 0)
  {
    char response[350]; snprintf(response, sizeof(response), "{\"type\":\"pong\",\"version\":1,\"firmware\":\"MediaKnob-0.19.29\",\"online\":%s,\"volume\":%d,\"uptime\":%lu,\"mixerId\":\"%s\",\"iconHash\":\"%s\"}", online ? "true" : "false", currentVolume, (unsigned long)millis(), mixerTarget, iconCurrentHash());
    if (fromWifi) networkSend(response); else Serial.println(response);
  }
  cJSON_Delete(root);
}

static void readSerial()
{
  // Bound work per loop so malformed host input cannot starve display/touch.
  for (int budget = 0; budget < 1024 && Serial.available(); budget++)
  {
    const char c = Serial.read();
    if (c == '\n')
    {
      incoming[incomingSize] = 0;
      if (!dropLine && incomingSize > 0) processLine(incoming);
      incomingSize = 0; dropLine = false;
    }
    else if (!dropLine)
    {
      if (incomingSize == sizeof(incoming) - 1) { incomingSize = 0; dropLine = true; }
      else incoming[incomingSize++] = c;
    }
  }
}

// TLS records and certificate buffers share PSRAM with the UI caches.
// Keep small crypto allocations internal and reserve internal RAM for Wi-Fi/DMA.
static void *cryptoCalloc(size_t count,size_t bytes)
{
  if(count && bytes>SIZE_MAX/count)return nullptr;
  if(count*bytes>=512)return heap_caps_calloc(count,bytes,MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT);
  return heap_caps_calloc_prefer(count,bytes,2,MALLOC_CAP_INTERNAL|MALLOC_CAP_8BIT,MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT);
}
void setup()
{
  lcd_bl_pwm_bsp_init(0);
  mbedtls_platform_set_calloc_free(cryptoCalloc,heap_caps_free);
  // A full widget profile can contain thousands of JSON nodes.
  cJSON_Hooks jsonHooks = {
    [](size_t bytes) { return heap_caps_malloc_prefer(bytes, 2, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT); },
    heap_caps_free
  };
  cJSON_InitHooks(&jsonHooks);
  // Hardware USB is bursty: a Unicode metadata frame can be much larger than
  // the Arduino default 256-byte queue even though the nominal baud is 115200.
  if (Serial.setRxBufferSize(8192) < 8192) abort();
  Serial.begin(115200);
  Serial.setTxTimeoutMs(5);
  Touch_Init();
  displaySettings.begin("display", false);
  displayBrightness = constrain(displaySettings.getUChar("brightness", 78), 1, 100);
  powerBegin(displayBrightness);
  lcd_lvgl_Init();
  powerShowWakeFrame();
  createUi();
  networkBegin();
  widgetBegin();
  knob_config_t config = { .gpio_encoder_a = 8, .gpio_encoder_b = 7 };
  knob = iot_knob_create(&config);
  assert(knob);
  powerEncoderReady();
  hello();
  electricDemoBegin();
}

void loop()
{
  if(electricDemoActive()){
    readSerial();networkLoop();widgetLoop();
    lcd_poll_drag_touch();
    int demoDelta=iot_knob_take_delta(knob);if(demoDelta&&!powerKnobInput())demoDelta=0;
    if(demoDelta)powerHaptic(HapticCue::Ring);electricDemoLoop(demoDelta);
    powerLoop(networkApActive()||networkOtaActive());lv_timer_handler();
    if(powerTakeChanged()){hello();hello(true);}delay(honeycombAnimating()?1:5);return;
  }
  electricDemoLoop(0);
  if (menuOpen && (uint32_t)(millis() - menuLastUsed) > 6000) showMenu(false);
  readSerial();
  networkLoop();
  // Communications may switch screens synchronously. Leave encoder pulses
  // queued for the new route rather than commanding the now-hidden device.
  if(electricDemoActive()){powerLoop(networkApActive()||networkOtaActive());lv_timer_handler();delay(5);return;}
  widgetLoop();
  if (hasState && (uint32_t)(millis() - lastState) > 5000 && online)
  {
    online = false;
    selectionPending = false;
    lv_label_set_text(statusLabel, "Нет связи с ПК");
    lv_label_set_text(titleLabel, "Ожидание приложения");
    lv_label_set_text(artistLabel, "Подключитесь по USB или Wi-Fi");
    lv_label_set_text(volumeLabel, "--");
    mediaViewVolume(mixerTarget, 0, false);
    lv_bar_set_value(progressBar, 0, LV_ANIM_OFF);
    hideReadouts();
  }
  if (!online && (uint32_t)(millis() - lastHello) >= 2000) hello();
  // GPIO interrupts accumulate pulses independently of display/network work.
  // Drain once, preserving the existing two volume points per detent.
  int combined = iot_knob_take_delta(knob) * 2;
  bool hadKnob = combined != 0;
  if (hadKnob && !powerKnobInput()) combined = 0;
  if (combined != 0 && widgetRotationEnabled()) powerHaptic(HapticCue::Ring);
  if (selectionPending && (uint32_t)(millis() - selectionStarted) > 3000) selectionPending = false;
  if (combined != 0 && widgetRotate(combined)) combined = 0;
  if (online && mixerAvailable && !selectionPending && combined != 0)
  {
    char command[120]; snprintf(command, sizeof(command), "{\"type\":\"mixer_volume_delta\",\"target\":\"%s\",\"delta\":%d}", mixerTarget, constrain(combined, -100, 100));
    if (stateFromWifi) networkSend(command); else Serial.println(command);
  }
  static uint32_t lastNetworkUi = 0;
  if ((uint32_t)(millis() - lastNetworkUi) > 1000)
  {
    lastNetworkUi = millis();
    if (!online && networkApActive() && widgetMediaActive())
    {
      // Setup credentials remain available only when provisioning, never in mixer mode.
      lv_obj_clear_flag(statusLabel, LV_OBJ_FLAG_HIDDEN);
      lv_obj_clear_flag(titleLabel, LV_OBJ_FLAG_HIDDEN);
      lv_obj_clear_flag(artistLabel, LV_OBJ_FLAG_HIDDEN);
      lv_obj_align(statusLabel, LV_ALIGN_TOP_MID, 0, 80);
      lv_obj_align(titleLabel, LV_ALIGN_TOP_MID, 0, 150);
      lv_obj_align(artistLabel, LV_ALIGN_TOP_MID, 0, 190);
      setChangedText(statusLabel, "Настройка Wi-Fi");
      setChangedText(titleLabel, networkApName().c_str());
      setChangedText(artistLabel, ("Пароль: " + networkApPassword()).c_str());
    }
  }
  powerLoop(networkApActive() || networkOtaActive());
  mediaViewLoop();
  lv_timer_handler();
  if (powerTakeChanged()) { hello(); hello(true); }
  delay(5);
}

void companionReceiveNetworkLine(const char *line) { processLine(line, true); }

void companionUiDiagnostics(cJSON *root)
{
  electricDemoDiagnostics(root);
  widgetDiagnostics(root);
  mediaViewDiagnostics(root);
  powerDiagnostics(root);
  cJSON_AddNumberToObject(root, "displayRotation", lcd_rotation_degrees());
  const auto displayStats = lcd_render_stats();
  cJSON_AddNumberToObject(root, "displayFrameCount", displayStats.framePublishCount);
  cJSON_AddNumberToObject(root, "bootFrameReadyUs", displayStats.bootFrameReadyUs);
  cJSON_AddNumberToObject(root, "bootPanelOnUs", displayStats.bootPanelOnUs);
  cJSON_AddNumberToObject(root, "displayDmaTransfers", displayStats.dmaTransfers);
  cJSON_AddNumberToObject(root, "displayFlushErrors", displayStats.flushErrors);
  cJSON_AddNumberToObject(root, "displayLastFlushCount", displayStats.lastFlushCount);
  cJSON_AddNumberToObject(root, "displayLastFrameUs", displayStats.lastFrameUs);
  cJSON_AddNumberToObject(root, "displayLastPublishUs", displayStats.lastPublishUs);
  cJSON_AddNumberToObject(root, "displayMaxPublishUs", displayStats.maxPublishUs);
  cJSON_AddNumberToObject(root, "knobCount", knob ? iot_knob_get_count_value(knob) : 0);
  cJSON_AddNumberToObject(root, "resetReason", esp_reset_reason());
  cJSON_AddNumberToObject(root, "uptime", millis());
  cJSON_AddNumberToObject(root, "freeHeap", ESP.getFreeHeap());
  cJSON_AddNumberToObject(root, "freePsram", ESP.getFreePsram());
  cJSON_AddNumberToObject(root, "minFreeHeap", ESP.getMinFreeHeap());
  cJSON_AddNumberToObject(root, "loopStackFree", uxTaskGetStackHighWaterMark(nullptr));
  cJSON_AddNumberToObject(root, "arcRotation", ((lv_arc_t *)volumeArc)->rotation);
  cJSON_AddNumberToObject(root, "arcStart", lv_arc_get_bg_angle_start(volumeArc));
  cJSON_AddNumberToObject(root, "arcEnd", lv_arc_get_bg_angle_end(volumeArc));
  cJSON_AddNumberToObject(root, "arcMode", lv_arc_get_mode(volumeArc));
  cJSON_AddNumberToObject(root, "arcValue", lv_arc_get_value(volumeArc));
  cJSON_AddNumberToObject(root, "arcIndicatorStart", lv_arc_get_angle_start(volumeArc));
  cJSON_AddNumberToObject(root, "arcIndicatorEnd", lv_arc_get_angle_end(volumeArc));
  cJSON_AddNumberToObject(root, "brightness", displayBrightness);
  cJSON_AddBoolToObject(root, "transportMenuVisible", menuOpen);
  lv_area_t clickArea;
  lv_obj_get_click_area(transportButtons[0], &clickArea);
  cJSON_AddNumberToObject(root, "mediaButtonSize", lv_obj_get_width(transportButtons[0]));
  cJSON_AddNumberToObject(root, "mediaButtonHitSize", lv_area_get_width(&clickArea));
  cJSON_AddNumberToObject(root, "arcColor", lv_color_to32(lv_obj_get_style_arc_color(volumeArc, LV_PART_INDICATOR)) & 0xffffff);
}
