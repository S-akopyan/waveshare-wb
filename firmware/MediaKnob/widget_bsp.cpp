#include "widget_bsp.h"
#include "widget_mqtt.h"
#include "widget_codec.h"
#include "widget_pending.h"
#include "power_bsp.h"
#include "network_bsp.h"
#include <Preferences.h>
#include <mbedtls/base64.h>
#include <mbedtls/sha256.h>
#include <math.h>

LV_FONT_DECLARE(media_font_18);
static const size_t ProfileLimit = 12288;
static Preferences store;
static WidgetProfile profile;
static char profileHash[17] = "";
static char *profileJson;
static uint32_t generation = 1;
static bool available[48], brokerConnected, profilePersisted, codecVerified;
static double values[48];
static WidgetPendingTarget pendingTargets[48];
static int activeCard = -1, groupCard = -1, selection;
static int entries[49], entryCount;
static bool launcherOpen;
static lv_obj_t *overlay, *content, *heading, *caption, *readout, *hint, *symbol, *leafArc;
static constexpr int SymbolSize = 200, GlyphScale = 2;
static lv_point_t scaledPoints[2][16];
static int glyphStrokeSlot, glyphOffsetX, glyphOffsetY;
static char *transferBytes;
static size_t transferSize, transferred;
static char transferHash[17], transferId[33];
static bool transferWifi;
static uint32_t transferAt;
static const char *defaultJson = R"JSON({"v":1,"room":"Комната","start":"media","cards":[{"id":"media","parent":"","kind":"media","name":"Мультимедиа","icon":"music","device":"","control":"","min":0,"max":100,"step":1,"unit":"%"},{"id":"lighting","parent":"","kind":"group","name":"Освещение","icon":"light","device":"","control":"","min":0,"max":100,"step":1,"unit":"%"},{"id":"climate","parent":"","kind":"group","name":"Климат","icon":"thermometer","device":"","control":"","min":0,"max":100,"step":1,"unit":""}],"broker":{"host":"","port":1883,"username":"","password":""}})JSON";

static const cJSON *field(const cJSON *root, const char *key)
{ return cJSON_GetObjectItemCaseSensitive(root, key); }
static const char *text(const cJSON *root, const char *key)
{ const auto *item = field(root, key); return cJSON_IsString(item) && item->valuestring ? item->valuestring : nullptr; }
static const char *optionalText(const cJSON *root, const char *key, const char *fallback)
{ return field(root, key) ? text(root, key) : fallback; }
static bool utf8(const char *s, size_t low, size_t high, bool binding = false, bool controls = false, bool host = false)
{
  if (!s) return false;
  size_t length = strlen(s);
  if (length < low || length > high) return false;
  size_t utf16Length = 0;
  const auto *p = (const unsigned char *)s;
  for (size_t i = 0; i < length;)
  {
    uint32_t cp = p[i++]; int more = 0; uint32_t minimum = 0;
    if (cp >= 0x80)
    {
      if (cp >= 0xc2 && cp <= 0xdf) { more = 1; cp &= 31; minimum = 0x80; }
      else if (cp >= 0xe0 && cp <= 0xef) { more = 2; cp &= 15; minimum = 0x800; }
      else if (cp >= 0xf0 && cp <= 0xf4) { more = 3; cp &= 7; minimum = 0x10000; }
      else return false;
      while (more--)
      { if (i >= length || (p[i] & 0xc0) != 0x80) return false; cp = (cp << 6) | (p[i++] & 63); }
      if (cp < minimum || cp > 0x10ffff || (cp >= 0xd800 && cp <= 0xdfff)) return false;
    }
    if (!controls && (cp < 32 || (cp >= 127 && cp <= 159))) return false;
    if (host)
    {
      utf16Length += cp > 0xffff ? 2 : 1;
      if (utf16Length > 253 || cp == 0xa0 || cp == 0x1680 || (cp >= 0x2000 && cp <= 0x200a) ||
          cp == 0x2028 || cp == 0x2029 || cp == 0x202f || cp == 0x205f || cp == 0x3000) return false;
    }
    if (binding && (cp == '/' || cp == '+' || cp == '#')) return false;
  }
  return true;
}
static bool identifier(const char *s, bool empty = false)
{
  if (!s || strlen(s) > 24 || (!empty && !s[0])) return false;
  for (; *s; s++) if (!( (*s >= 'a' && *s <= 'z') || (*s >= 'A' && *s <= 'Z') ||
                          (*s >= '0' && *s <= '9') || *s == '_' || *s == '-')) return false;
  return true;
}
static int findCard(const WidgetProfile &p, const char *id)
{ for (int i = 0; i < p.count; i++) if (!strcmp(p.cards[i].id, id)) return i; return -1; }
static bool number(const cJSON *root, const char *key, double fallback, double &result)
{
  const auto *item = field(root, key);
  if (!item) { result = fallback; return true; }
  if (!cJSON_IsNumber(item) || !isfinite(item->valuedouble)) return false;
  result = item->valuedouble; return true;
}
static bool uniqueProperties(const cJSON *node)
{
  if (cJSON_IsObject(node))
    for (auto *a = node->child; a; a = a->next)
      for (auto *b = a->next; b; b = b->next)
        if (a->string && b->string && !strcmp(a->string, b->string)) return false;
  for (auto *child = node->child; child; child = child->next) if (!uniqueProperties(child)) return false;
  return true;
}
static bool validate(const char *json, size_t size, WidgetProfile &out)
{
  // Require the full envelope, no embedded NUL or trailing JSON values.
  if (!size || size > ProfileLimit || memchr(json, 0, size) || !utf8(json, 1, ProfileLimit, false, true)) return false;
  // Bound cJSON recursion before parsing and reject NUL escapes, which cannot
  // be represented faithfully by its string API or the MQTT C-string API.
  bool quoted = false; int nesting = 0;
  for (size_t i = 0; i < size; i++)
  {
    if (quoted && json[i] == '\\')
    {
      if (i + 5 < size && json[i + 1] == 'u' && !memcmp(json + i + 2, "0000", 4)) return false;
      i++; continue;
    }
    if (json[i] == '"') quoted = !quoted;
    if (!quoted && (json[i] == '{' || json[i] == '[') && ++nesting > 16) return false;
    if (!quoted && (json[i] == '}' || json[i] == ']')) nesting--;
  }
  const char *end = nullptr;
  cJSON *root = cJSON_ParseWithLengthOpts(json, size + 1, &end, true);
  if (!root) return false;
  bool ok = [&]() {
    if (!cJSON_IsObject(root)) return false;
    if (!uniqueProperties(root)) return false;
    const auto *v = field(root, "v");
    if (!cJSON_IsNumber(v) || v->valuedouble != 1) return false;
    const char *room = text(root, "room"), *start = text(root, "start");
    if (!utf8(room, 1, 48) || !identifier(start)) return false;
    strlcpy(out.room, room, sizeof(out.room)); strlcpy(out.start, start, sizeof(out.start));
    const auto *cards = field(root, "cards"), *broker = field(root, "broker");
    if (!cJSON_IsArray(cards) || cJSON_GetArraySize(cards) < 1 || cJSON_GetArraySize(cards) > 48 ||
        !cJSON_IsObject(broker)) return false;
    out.count = cJSON_GetArraySize(cards);
    for (int i = 0; i < out.count; i++)
    {
      const auto *item = cJSON_GetArrayItem(cards, i);
      if (!cJSON_IsObject(item)) return false;
      const char *id = text(item, "id"), *parent = optionalText(item, "parent", ""), *name = optionalText(item, "name", "Мультимедиа"),
                 *kind = optionalText(item, "kind", "media"), *icon = optionalText(item, "icon", "music"), *device = optionalText(item, "device", ""),
                 *control = optionalText(item, "control", ""), *unit = optionalText(item, "unit", "%");
      if (!identifier(id) || !identifier(parent, true) || !utf8(name, 1, 48) || !kind ||
          !identifier(icon) || !utf8(device, 0, 96, true) || !utf8(control, 0, 96, true) ||
          !utf8(unit, 0, 48) || (!!device[0] != !!control[0])) return false;
      for (int j = 0; j < i; j++) if (!strcmp(out.cards[j].id, id)) return false;
      auto &card = out.cards[i];
      if (!strcmp(kind, "group")) card.kind = WidgetKind::Group;
      else if (!strcmp(kind, "media")) card.kind = WidgetKind::Media;
      else if (!strcmp(kind, "light")) card.kind = WidgetKind::Light;
      else if (!strcmp(kind, "climate")) card.kind = WidgetKind::Climate;
      else if (!strcmp(kind, "scenario")) card.kind = WidgetKind::Scenario;
      else return false;
      strlcpy(card.id, id, sizeof(card.id)); strlcpy(card.parent, parent, sizeof(card.parent));
      strlcpy(card.name, name, sizeof(card.name)); strlcpy(card.icon, icon, sizeof(card.icon));
      strlcpy(card.device, device, sizeof(card.device)); strlcpy(card.control, control, sizeof(card.control));
      strlcpy(card.unit, unit, sizeof(card.unit));
      if (!number(item, "min", 0, card.minimum) || !number(item, "max", 100, card.maximum) ||
          !number(item, "step", 1, card.step) || card.minimum >= card.maximum || card.step <= 0 ||
          !isfinite(card.maximum - card.minimum) || card.step > card.maximum - card.minimum) return false;
    }
    if (findCard(out, start) < 0) return false;
    for (int i = 0; i < out.count; i++)
    {
      int current = i, depth = 1;
      while (out.cards[current].parent[0])
      {
        current = findCard(out, out.cards[current].parent);
        if (current < 0 || out.cards[current].kind != WidgetKind::Group || ++depth > 6) return false;
      }
    }
    const char *host = text(broker, "host"), *user = optionalText(broker, "username", ""), *password = optionalText(broker, "password", "");
    if (!utf8(host, 0, 1012, false, false, true) || !utf8(user, 0, 128) || !utf8(password, 0, 128, false, true)) return false;
    // Only a host name or address, never a URL/path. IPv6 is allowed.
    for (const char *p = host; *p; p++) if (*p == '/' || *p == '\\' || *p == ' ' || *p == '#' || *p == '+' || *p == '?' || *p == '@') return false;
    double port;
    if (!number(broker, "port", 1883, port) || port < 1 || port > 65535 || floor(port) != port) return false;
    out.port = port; strlcpy(out.host, host, sizeof(out.host)); strlcpy(out.username, user, sizeof(out.username));
    strlcpy(out.password, password, sizeof(out.password));
    return true;
  }();
  cJSON_Delete(root); return ok;
}
static void hashBytes(const char *bytes, size_t length, char output[17])
{
  unsigned char digest[32]; mbedtls_sha256((const unsigned char *)bytes, length, digest, 0);
  for (int i = 0; i < 8; i++) snprintf(output + i * 2, 3, "%02x", digest[i]);
}
// A single NVS entry replacement retains the previous blob if nvs_set_blob
// fails. Header: magic, uint32 little-endian raw length, SHA prefix, LZ data.
static bool persistProfile(const char *json, size_t length, const char *hash, bool &tooLarge)
{
  const size_t cap = 4096, header = 24;
  auto *packed = (uint8_t *)malloc(cap); if (!packed) return false;
  size_t encoded = WidgetCodec::encode((const uint8_t *)json, length, packed + header, cap - header);
  tooLarge = encoded == 0;
  bool saved = false;
  if (encoded)
  {
    memcpy(packed, "WPL1", 4);
    for (int i = 0; i < 4; i++) packed[4 + i] = (length >> (i * 8)) & 255;
    memcpy(packed + 8, hash, 16);
    saved = store.putBytes("profile", packed, header + encoded) == header + encoded;
  }
  memset(packed, 0, cap); free(packed); return saved;
}
static char *restoreProfile(size_t &rawLength)
{
  size_t size = store.getBytesLength("profile");
  if (size < 25 || size > 4096) return nullptr;
  auto *packed = (uint8_t *)malloc(size); if (!packed) return nullptr;
  char *json = nullptr;
  if (store.getBytes("profile", packed, size) == size && !memcmp(packed, "WPL1", 4))
  {
    uint32_t length = 0; for (int i = 0; i < 4; i++) length |= (uint32_t)packed[4 + i] << (i * 8);
    if (length > 0 && length <= ProfileLimit)
    {
      json = (char *)calloc(length + 1, 1);
      if (json)
      {
        char actual[17];
        bool decoded = WidgetCodec::decode(packed + 24, size - 24, (uint8_t *)json, length);
        hashBytes(json, length, actual);
        if (!decoded || memcmp(actual, packed + 8, 16)) { memset(json, 0, length); free(json); json = nullptr; }
        else rawLength = length;
      }
    }
  }
  memset(packed, 0, size); free(packed); return json;
}
static void buildEntries()
{
  entryCount = 0;
  if (groupCard >= 0) entries[entryCount++] = -1;
  const char *parent = groupCard < 0 ? "" : profile.cards[groupCard].id;
  for (int i = 0; i < profile.count; i++)
    if (!strcmp(profile.cards[i].parent, parent)) entries[entryCount++] = i;
  selection = 0;
}
template <size_t Count>
static void stroke(lv_obj_t *parent, const lv_point_t (&points)[Count])
{
  static_assert(Count <= 16, "glyph point buffer capacity");
  const int slot = glyphStrokeSlot++; if (slot >= 2) abort();
  for (size_t i = 0; i < Count; i++) scaledPoints[slot][i] = { (lv_coord_t)(points[i].x * GlyphScale + glyphOffsetX), (lv_coord_t)(points[i].y * GlyphScale + glyphOffsetY) };
  auto *line = lv_line_create(parent); lv_line_set_points(line, scaledPoints[slot], Count);
  lv_obj_set_style_line_color(line, lv_color_hex(0xFAFAFA), 0);
  lv_obj_set_style_line_width(line, 6, 0); lv_obj_set_style_line_rounded(line, true, 0);
  lv_obj_clear_flag(line, LV_OBJ_FLAG_CLICKABLE);
}
static WidgetKind visualKind(const WidgetCard &card)
{
  if (!strcmp(card.icon, "light") || !strcmp(card.icon, "sun")) return WidgetKind::Light;
  if (!strcmp(card.icon, "thermometer") || !strcmp(card.icon, "fan")) return WidgetKind::Climate;
  if (!strcmp(card.icon, "music") || !strcmp(card.icon, "speaker")) return WidgetKind::Media;
  if (!strcmp(card.icon, "scene")) return WidgetKind::Scenario;
  return card.kind;
}
static lv_color_t cardColor(WidgetKind kind)
{
  const uint32_t color = kind == WidgetKind::Light ? 0xD97706 : kind == WidgetKind::Climate ? 0x0891B2
    : kind == WidgetKind::Scenario ? 0xDB2777 : kind == WidgetKind::Group ? 0x7C3AED : 0x2563EB;
  return lv_color_hex(color);
}
static void drawSymbol(WidgetKind kind, bool back = false)
{
  lv_obj_clean(symbol);
  glyphStrokeSlot = 0;
  int minX = 4, minY = 16, maxX = 76, maxY = 70;
  if (back) { minX = 24; minY = 16; maxX = 48; maxY = 64; }
  else if (kind == WidgetKind::Light) { minX = 18; minY = 12; maxX = 62; maxY = 66; }
  else if (kind == WidgetKind::Climate) { minX = 26; minY = 14; maxX = 54; maxY = 78; }
  else if (kind == WidgetKind::Scenario) { minX = 18; minY = 6; maxX = 64; maxY = 76; }
  else if (kind == WidgetKind::Media) { minX = 8; minY = 12; maxX = 62; maxY = 70; }
  glyphOffsetX = (SymbolSize - (maxX - minX) * GlyphScale) / 2 - minX * GlyphScale;
  glyphOffsetY = (SymbolSize - (maxY - minY) * GlyphScale) / 2 - minY * GlyphScale;
  const auto color = back ? lv_color_hex(0x3F3F46) : cardColor(kind);
  lv_obj_set_style_bg_color(symbol, color, 0);
  lv_obj_set_style_bg_grad_color(symbol, lv_color_darken(color, LV_OPA_30), 0);
  static const lv_point_t folder[] = {{4,16},{26,16},{36,26},{76,26},{76,70},{4,70},{4,16}};
  static const lv_point_t bulb[] = {{30,56},{18,40},{18,24},{30,12},{50,12},{62,24},{62,40},{50,56},{30,56},{30,66},{50,66}};
  static const lv_point_t climate[] = {{34,52},{34,14},{46,14},{46,52},{54,60},{54,70},{46,78},{34,78},{26,70},{26,60},{34,52}};
  static const lv_point_t scene[] = {{44,6},{18,44},{38,44},{32,76},{64,34},{44,34},{44,6}};
  static const lv_point_t music[] = {{24,62},{24,20},{62,12},{62,54},{54,62},{44,62},{44,54},{54,46},{62,46}};
  static const lv_point_t musicFoot[] = {{24,54},{14,54},{8,62},{8,70},{18,70},{24,62}};
  static const lv_point_t arrow[] = {{48,16},{24,40},{48,64}};
  if (back) stroke(symbol, arrow);
  else if (kind == WidgetKind::Group) stroke(symbol, folder);
  else if (kind == WidgetKind::Light) stroke(symbol, bulb);
  else if (kind == WidgetKind::Climate) stroke(symbol, climate);
  else if (kind == WidgetKind::Scenario) stroke(symbol, scene);
  else { stroke(symbol, music); stroke(symbol, musicFoot); }
}
static void renderContent()
{
  const bool visible = launcherOpen || !widgetMediaActive();
  if (!visible) { lv_obj_add_flag(overlay, LV_OBJ_FLAG_HIDDEN); return; }
  lv_obj_clear_flag(overlay, LV_OBJ_FLAG_HIDDEN);
  lv_obj_move_foreground(overlay);
  lv_obj_add_flag(hint, LV_OBJ_FLAG_HIDDEN);
  lv_label_set_text(hint, "");
  lv_label_set_text(heading, launcherOpen ? (groupCard < 0 ? profile.room : profile.cards[groupCard].name) : profile.room);
  int cardIndex = launcherOpen ? (entryCount ? entries[selection] : -2) : activeCard;
  if (cardIndex < 0)
  {
    lv_label_set_text(caption, cardIndex == -1 ? "Назад" : "Пока пусто");
    lv_label_set_text(readout, "");
    drawSymbol(WidgetKind::Group, cardIndex == -1);
    lv_obj_add_flag(leafArc, LV_OBJ_FLAG_HIDDEN); return;
  }
  const auto &card = profile.cards[cardIndex];
  const auto styleKind = visualKind(card);
  lv_label_set_text(caption, card.name); drawSymbol(styleKind);
  if (launcherOpen)
  {
    lv_label_set_text_fmt(readout, "%d / %d", selection + 1, entryCount);
    lv_obj_add_flag(leafArc, LV_OBJ_FLAG_HIDDEN);
  }
  else
  {
    bool ready = brokerConnected && available[cardIndex];
    if (!ready) lv_label_set_text(readout, "Недоступно");
    else if (card.kind == WidgetKind::Scenario) lv_label_set_text(readout, "Запустить");
    else
    {
      // LV_SPRINTF_USE_FLOAT is disabled. Passing a double to LVGL's formatter
      // would leave it unconsumed before %s and dereference an invalid pointer.
      char valueText[96]; snprintf(valueText, sizeof(valueText), "%.1f %s", values[cardIndex], card.unit);
      lv_label_set_text(readout, valueText);
    }
    if (card.kind == WidgetKind::Scenario || !ready) lv_obj_add_flag(leafArc, LV_OBJ_FLAG_HIDDEN);
    else
    {
      lv_obj_clear_flag(leafArc, LV_OBJ_FLAG_HIDDEN);
      lv_obj_set_style_arc_color(leafArc, cardColor(styleKind), LV_PART_INDICATOR);
      lv_arc_set_value(leafArc, (int)(constrain((values[cardIndex] - card.minimum) / (card.maximum - card.minimum), 0.0, 1.0) * 100));
    }
  }
}
// Keep the viewport fixed over the circular display: translating its square
// background exposes corners. Fade primitives without a compositing layer.
static bool transitionActive, transitionVisible, transitionCrossfade, transitionVertical;
static uint32_t transitionCount;
static int transitionDirection = 1, transitionProgress = 255;
static void transitionFrame(void *, int32_t value)
{
  transitionProgress = value;
  int offset = transitionDirection * 56 * (255 - value) / 255;
  lv_obj_set_pos(overlay, 0, 0);
  lv_obj_set_pos(content, transitionVertical ? 0 : offset, transitionVertical ? offset : 0);
  lv_obj_set_style_bg_opa(overlay, transitionCrossfade ? value : LV_OPA_COVER, 0);
  lv_obj_t *labels[] = {heading, caption, readout, hint};
  for (auto *item : labels) lv_obj_set_style_text_opa(item, value, 0);
  for (uint32_t i = 0; i < lv_obj_get_child_cnt(symbol); i++)
    lv_obj_set_style_line_opa(lv_obj_get_child(symbol, i), value, 0);
  lv_obj_set_style_bg_opa(symbol, value, 0);
  lv_obj_set_style_border_opa(symbol, LV_OPA_20 * value / 255, 0);
  lv_obj_set_style_arc_opa(leafArc, value, LV_PART_MAIN);
  lv_obj_set_style_arc_opa(leafArc, value, LV_PART_INDICATOR);
}
static void finishTransition()
{
  lv_anim_del(overlay, transitionFrame); transitionActive = false;
  transitionFrame(overlay, 255);
  if (transitionVisible) lv_obj_clear_flag(overlay, LV_OBJ_FLAG_HIDDEN);
  else lv_obj_add_flag(overlay, LV_OBJ_FLAG_HIDDEN);
}
static void transitionReady(lv_anim_t *) { finishTransition(); }
static void render(bool animate = false, int direction = 1, bool vertical = false)
{
  // Settle the previous destination before deciding whether the next gesture
  // crosses the media boundary. Animation targets are persistent objects.
  if (animate && transitionActive) finishTransition();
  bool wasVisible = !lv_obj_has_flag(overlay, LV_OBJ_FLAG_HIDDEN);
  renderContent();
  bool visible = launcherOpen || !widgetMediaActive();
  if (!animate)
  {
    if (transitionActive)
    { lv_obj_clear_flag(overlay, LV_OBJ_FLAG_HIDDEN); transitionFrame(overlay, transitionProgress); }
    else transitionFrame(overlay, 255);
    return;
  }
  lv_anim_del(overlay, transitionFrame); transitionActive = false; transitionVisible = visible;
  if (powerDisplaySleeping() || networkOtaActive() || (!visible && !wasVisible))
  { finishTransition(); return; }
  transitionCrossfade = visible != wasVisible;
  transitionDirection = direction; transitionVertical = vertical;
  lv_obj_clear_flag(overlay, LV_OBJ_FLAG_HIDDEN); transitionActive = true; transitionCount++;
  lv_anim_t animation; lv_anim_init(&animation); lv_anim_set_var(&animation, overlay);
  lv_anim_set_exec_cb(&animation, transitionFrame); lv_anim_set_ready_cb(&animation, transitionReady);
  lv_anim_set_values(&animation, visible ? 0 : 255, visible ? 255 : 0);
  lv_anim_set_time(&animation, 280); lv_anim_set_path_cb(&animation, lv_anim_path_ease_in_out);
  lv_anim_start(&animation);
}
static void navigateStart()
{
  launcherOpen = false; groupCard = -1; selection = 0; activeCard = -1;
  int start = findCard(profile, profile.start);
  // A group startup has a sensible media/root return target if available.
  for (int i = 0; i < profile.count; i++) if (profile.cards[i].kind != WidgetKind::Group) { activeCard = i; break; }
  if (start >= 0 && profile.cards[start].kind == WidgetKind::Group)
  { groupCard = start; launcherOpen = true; buildEntries(); }
  else activeCard = start;
}
static void applyProfile(const WidgetProfile &next, char *json, const char *hash)
{
  lv_anim_del(overlay, transitionFrame); transitionActive = false; transitionFrame(overlay, 255);
  profile = next;
  if (profileJson) { memset(profileJson, 0, strlen(profileJson)); free(profileJson); }
  profileJson = json; strlcpy(profileHash, hash, sizeof(profileHash));
  generation++; memset(available, 0, sizeof(available));
  memset(pendingTargets, 0, sizeof(pendingTargets)); brokerConnected = false;
  navigateStart(); widgetMqttConfigure(profile, generation); render();
}
static lv_obj_t *makeLabel(int y, int width)
{
  auto *object = lv_label_create(content);
  lv_obj_set_width(object, width); lv_obj_set_style_text_align(object, LV_TEXT_ALIGN_CENTER, 0);
  lv_obj_set_style_text_font(object, &media_font_18, 0); lv_label_set_long_mode(object, LV_LABEL_LONG_DOT);
  lv_obj_align(object, LV_ALIGN_TOP_MID, 0, y); lv_obj_clear_flag(object, LV_OBJ_FLAG_CLICKABLE); return object;
}
void widgetBegin()
{
  overlay = lv_obj_create(lv_scr_act()); lv_obj_remove_style_all(overlay);
  lv_obj_set_size(overlay, 360, 360); lv_obj_set_pos(overlay, 0, 0);
  lv_obj_set_style_bg_color(overlay, lv_color_hex(0x09090B), 0); lv_obj_set_style_bg_opa(overlay, LV_OPA_COVER, 0);
  lv_obj_clear_flag(overlay, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_OVERFLOW_VISIBLE);
  content = lv_obj_create(overlay); lv_obj_remove_style_all(content);
  lv_obj_set_size(content, 360, 360); lv_obj_set_pos(content, 0, 0);
  lv_obj_clear_flag(content, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
  leafArc = lv_arc_create(content); lv_obj_set_size(leafArc, 342, 342); lv_obj_center(leafArc);
  lv_arc_set_rotation(leafArc, 0); lv_arc_set_bg_angles(leafArc, 130, 50); lv_arc_set_range(leafArc, 0, 100);
  lv_obj_remove_style(leafArc, nullptr, LV_PART_KNOB); lv_obj_clear_flag(leafArc, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_set_style_arc_width(leafArc, 8, LV_PART_MAIN); lv_obj_set_style_arc_width(leafArc, 8, LV_PART_INDICATOR);
  lv_obj_set_style_arc_color(leafArc, lv_color_hex(0x27272A), LV_PART_MAIN);
  lv_obj_set_style_arc_color(leafArc, lv_color_hex(0x3B82F6), LV_PART_INDICATOR);
  heading = makeLabel(30, 200); caption = makeLabel(278, 264); readout = makeLabel(310, 230); hint = makeLabel(338, 200);
  lv_obj_set_style_text_color(heading, lv_color_hex(0xA1A1AA), 0); lv_obj_set_style_text_color(hint, lv_color_hex(0xA1A1AA), 0);
  symbol = lv_obj_create(content); lv_obj_remove_style_all(symbol); lv_obj_set_size(symbol, SymbolSize, SymbolSize);
  lv_obj_set_pos(symbol, (360 - SymbolSize) / 2, 64);
  lv_obj_set_style_radius(symbol, LV_RADIUS_CIRCLE, 0);
  lv_obj_set_style_bg_opa(symbol, LV_OPA_COVER, 0);
  lv_obj_set_style_bg_grad_dir(symbol, LV_GRAD_DIR_VER, 0);
  lv_obj_set_style_border_color(symbol, lv_color_hex(0xFAFAFA), 0);
  lv_obj_set_style_border_opa(symbol, LV_OPA_20, 0);
  lv_obj_set_style_border_width(symbol, 1, 0);
  lv_obj_set_style_pad_all(symbol, 0, 0);
  lv_obj_clear_flag(symbol, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
  codecVerified = WidgetCodec::selfTest();
  if (!codecVerified) abort();
  widgetMqttBegin(); store.begin("widgets", false);
  size_t length = 0;
  char *json = restoreProfile(length);
  auto *loaded = (WidgetProfile *)calloc(1, sizeof(WidgetProfile)); if (!loaded) abort();
  bool restored = json != nullptr;
  if (!restored || !validate(json, length, *loaded))
  {
    restored = false;
    if (json) { memset(json, 0, length); free(json); }
    json = strdup(defaultJson); if (!json) abort(); length = strlen(json);
    if (!validate(json, length, *loaded)) abort();
  }
  char hash[17]; hashBytes(json, length, hash);
  bool tooLarge = false; profilePersisted = restored || persistProfile(json, length, hash, tooLarge);
  applyProfile(*loaded, json, hash);
  memset(loaded, 0, sizeof(*loaded)); free(loaded);
}
bool widgetMediaActive()
{ return !launcherOpen && activeCard >= 0 && profile.cards[activeCard].kind == WidgetKind::Media; }
static void openLauncher()
{
  launcherOpen = true; groupCard = activeCard < 0 || !profile.cards[activeCard].parent[0] ? -1 : findCard(profile, profile.cards[activeCard].parent);
  buildEntries();
  for (int i = 0; i < entryCount; i++) if (entries[i] == activeCard) selection = i;
}
static void back()
{
  if (groupCard < 0) launcherOpen = activeCard < 0;
  else { groupCard = profile.cards[groupCard].parent[0] ? findCard(profile, profile.cards[groupCard].parent) : -1; buildEntries(); }
}
static int siblingCard(int current, int direction)
{
  if (current < 0 || current >= profile.count) return current;
  const char *parent = profile.cards[current].parent;
  for (int distance = 1; distance <= profile.count; distance++)
  {
    int candidate = ((current + direction * distance) % profile.count + profile.count) % profile.count;
    if (profile.cards[candidate].kind != WidgetKind::Group && !strcmp(profile.cards[candidate].parent, parent)) return candidate;
  }
  return current;
}
bool widgetSwipe(TouchPolicy::Swipe direction)
{
  if (launcherOpen)
  {
    if (direction == TouchPolicy::Swipe::Down) { back(); render(true, widgetMediaActive() ? 1 : -1, true); return true; }
    else if (entryCount && (direction == TouchPolicy::Swipe::Left || direction == TouchPolicy::Swipe::Right))
      selection = (selection + (direction == TouchPolicy::Swipe::Left ? 1 : entryCount - 1)) % entryCount;
    render(true, direction == TouchPolicy::Swipe::Right ? -1 : 1); return true;
  }
  if (direction == TouchPolicy::Swipe::Down) { openLauncher(); render(true, -1, true); return true; }
  if (widgetMediaActive()) return false;
  if (direction == TouchPolicy::Swipe::Left || direction == TouchPolicy::Swipe::Right)
  {
    activeCard = siblingCard(activeCard, direction == TouchPolicy::Swipe::Left ? 1 : -1);
    render(true, direction == TouchPolicy::Swipe::Left ? 1 : -1);
  }
  return true;
}
static bool queueTarget(int index, double target)
{
  if (!widgetMqttCommand(index, target, generation)) return false;
  if (profile.cards[index].kind != WidgetKind::Scenario)
    widgetPendingAccept(pendingTargets[index], target, millis());
  return true;
}
static double commandBase(int index)
{ return widgetPendingBase(pendingTargets[index], values[index], millis()); }
static bool adjustTarget(int index, double steps)
{
  const auto &card = profile.cards[index];
  return queueTarget(index, constrain(commandBase(index) + steps * card.step, card.minimum, card.maximum));
}
static bool activateTarget(int index)
{
  const auto &card = profile.cards[index];
  double next = card.kind == WidgetKind::Scenario ? 1 : commandBase(index) > card.minimum ? card.minimum : card.maximum;
  return queueTarget(index, next);
}
bool widgetTap()
{
  if (launcherOpen)
  {
    if (!entryCount) return true;
    int selected = entries[selection];
    if (selected < 0) back();
    else if (profile.cards[selected].kind == WidgetKind::Group) { groupCard = selected; buildEntries(); }
    else { activeCard = selected; launcherOpen = false; }
    render(true, selected < 0 ? -1 : 1, true); return true;
  }
  if (widgetMediaActive()) return false;
  if (activeCard < 0 || !brokerConnected || !available[activeCard]) return true;
  const auto &card = profile.cards[activeCard];
  if (card.kind == WidgetKind::Light)
    activateTarget(activeCard);
  else if (card.kind == WidgetKind::Scenario) activateTarget(activeCard);
  return true;
}
bool widgetRotate(int delta)
{
  if (launcherOpen)
  {
    int steps = delta / 2;
    if (entryCount) selection = ((selection + steps) % entryCount + entryCount) % entryCount;
    render(true, steps < 0 ? -1 : 1); return true;
  }
  if (widgetMediaActive()) return false;
  if (activeCard < 0 || !brokerConnected || !available[activeCard]) return true;
  const auto &card = profile.cards[activeCard];
  if (card.kind == WidgetKind::Light || card.kind == WidgetKind::Climate)
  {
    adjustTarget(activeCard, delta / 2.0);
  }
  return true;
}
static void discardTransfer()
{
  if (transferBytes) { memset(transferBytes, 0, transferSize + 1); free(transferBytes); transferBytes = nullptr; }
  transferred = transferSize = 0;
}
static bool hex(const char *value, int size)
{
  if (!value || strlen(value) != size) return false;
  for (int i = 0; i < size; i++) if (!isxdigit((unsigned char)value[i])) return false;
  return true;
}
static void reply(bool wifi, const char *type, const char *hash, const char *transfer, const char *reason = nullptr)
{
  cJSON *root = cJSON_CreateObject(); cJSON_AddStringToObject(root, "type", type); cJSON_AddNumberToObject(root, "version", 1);
  cJSON_AddStringToObject(root, "value", hash ? hash : ""); cJSON_AddStringToObject(root, "transfer", transfer ? transfer : "");
  if (reason) cJSON_AddStringToObject(root, "reason", reason);
  char *json = cJSON_PrintUnformatted(root);
  if (json) { if (wifi) networkSend(json); else Serial.println(json); cJSON_free(json); }
  cJSON_Delete(root);
}
bool widgetReceive(cJSON *message, bool wifi)
{
  const char *type = text(message, "type");
  if (type && (!strcmp(type, "widget_open") || !strcmp(type, "widget_delta") || !strcmp(type, "widget_activate")))
  {
    const char *id = text(message, "card"); int index = id ? findCard(profile, id) : -1;
    const char *result = "invalid";
    if (index >= 0 && !strcmp(type, "widget_open"))
    {
      if (profile.cards[index].kind == WidgetKind::Group)
      { groupCard = index; launcherOpen = true; buildEntries(); }
      else { activeCard = index; launcherOpen = false; }
      render(true, widgetMediaActive() ? 1 : -1, true); result = "opened";
    }
    else if (index >= 0 && index == activeCard && !launcherOpen && !widgetMediaActive())
    {
      const auto &card = profile.cards[index];
      if (!brokerConnected || !available[index]) result = "unavailable";
      else if (!strcmp(type, "widget_delta") && (card.kind == WidgetKind::Light || card.kind == WidgetKind::Climate))
      {
        const auto *delta = field(message, "delta");
        if (cJSON_IsNumber(delta) && isfinite(delta->valuedouble) && floor(delta->valuedouble) == delta->valuedouble &&
            delta->valuedouble != 0 && delta->valuedouble >= -100 && delta->valuedouble <= 100)
        {
          result = adjustTarget(index, delta->valuedouble) ? "queued" : "unavailable";
        }
      }
      else if (!strcmp(type, "widget_activate") && (card.kind == WidgetKind::Light || card.kind == WidgetKind::Scenario))
      {
        result = activateTarget(index) ? "queued" : "unavailable";
      }
    }
    reply(wifi, "widget_ack", id ? id : "", "", result); return true;
  }
  if (!type || (strcmp(type, "profile_begin") && strcmp(type, "profile_chunk") && strcmp(type, "profile_end"))) return false;
  const char *hash = text(message, "value"), *transfer = text(message, "transfer");
  if (!hex(hash, 16) || !hex(transfer, 32)) return true;
  if (!strcmp(type, "profile_begin"))
  {
    const auto *bytes = field(message, "bytes");
    if (!cJSON_IsNumber(bytes) || bytes->valuedouble < 1 || bytes->valuedouble > ProfileLimit || floor(bytes->valuedouble) != bytes->valuedouble)
    { reply(wifi, "profile_error", hash, transfer, "Invalid profile size"); return true; }
    discardTransfer(); transferSize = bytes->valueint;
    transferBytes = (char *)calloc(transferSize + 1, 1);
    if (!transferBytes) { transferSize = 0; reply(wifi, "profile_error", hash, transfer, "Profile memory unavailable"); return true; }
    strlcpy(transferHash, hash, sizeof(transferHash)); strlcpy(transferId, transfer, sizeof(transferId));
    transferWifi = wifi; transferAt = millis(); return true;
  }
  if (!transferBytes || wifi != transferWifi || strcmp(hash, transferHash) || strcmp(transfer, transferId))
  { reply(wifi, "profile_error", hash, transfer, "No matching profile transfer"); return true; }
  transferAt = millis();
  const char *error = nullptr;
  if (!strcmp(type, "profile_chunk"))
  {
    const auto *offset = field(message, "offset"); const char *data = text(message, "data"); size_t decoded = 0;
    if (!cJSON_IsNumber(offset) || offset->valuedouble != transferred || !data || strlen(data) < 1 || strlen(data) > 1024 || transferred >= transferSize)
      error = "Invalid profile chunk";
    else if (mbedtls_base64_decode((unsigned char *)transferBytes + transferred, transferSize - transferred,
                                   &decoded, (const unsigned char *)data, strlen(data)) || !decoded || decoded > 768)
      error = "Invalid profile chunk encoding";
    else transferred += decoded;
    if (error) { reply(wifi, "profile_error", hash, transfer, error); discardTransfer(); }
    return true;
  }
  char actual[17]; hashBytes(transferBytes, transferred, actual);
  if (transferred != transferSize || strcasecmp(actual, transferHash)) error = "Incomplete profile or hash mismatch";
  auto *candidate = error ? nullptr : (WidgetProfile *)calloc(1, sizeof(WidgetProfile));
  if (!error && !candidate) error = "Profile memory unavailable";
  if (!error && !validate(transferBytes, transferSize, *candidate)) error = "Invalid profile";
  const bool unchanged = !strcmp(actual, profileHash);
  // NVS replaces one blob atomically. Do not mutate runtime until commit succeeds.
  bool tooLarge = false;
  if (!error && (!unchanged || !profilePersisted) && !persistProfile(transferBytes, transferSize, actual, tooLarge))
    error = tooLarge ? "Profile storage too large; shorten names or remove cards" : "Profile persistence failed";
  if (!error) profilePersisted = true;
  if (!error && !unchanged)
  {
    char *saved = transferBytes; transferBytes = nullptr;
    applyProfile(*candidate, saved, actual);
  }
  if (candidate) { memset(candidate, 0, sizeof(*candidate)); free(candidate); }
  reply(wifi, error ? "profile_error" : "profile_ack", hash, transfer, error);
  discardTransfer(); return true;
}
void widgetLoop()
{
  if (transitionActive && (powerDisplaySleeping() || networkOtaActive())) finishTransition();
  if (transferBytes && (uint32_t)(millis() - transferAt) > 15000)
  { reply(transferWifi, "profile_error", transferHash, transferId, "Profile transfer timed out"); discardTransfer(); }
  for (int i = 0; i < profile.count; i++) widgetPendingBase(pendingTargets[i], values[i], millis());
  WidgetMqttEvent event; bool changed = false;
  for (int budget = 0; budget < 16 && widgetMqttPoll(event); budget++)
  {
    if (event.generation != generation) continue;
    if (event.index < 0)
    {
      brokerConnected = event.available;
      if (!event.available)
      { memset(available, 0, sizeof(available)); memset(pendingTargets, 0, sizeof(pendingTargets)); }
    }
    else if (event.index < profile.count)
    {
      available[event.index] = event.available; values[event.index] = event.value;
      if (event.available) widgetPendingConfirm(pendingTargets[event.index], event.value, profile.cards[event.index].step);
      else pendingTargets[event.index].active = false;
    }
    changed = true;
  }
  if (changed) render();
}
void widgetDiagnostics(cJSON *root)
{
  cJSON_AddStringToObject(root, "profileHash", profileHash); cJSON_AddStringToObject(root, "profileRoom", profile.room);
  cJSON_AddStringToObject(root, "profileStart", profile.start);
  cJSON_AddStringToObject(root, "currentCard", launcherOpen && groupCard >= 0 ? profile.cards[groupCard].id : activeCard < 0 ? "" : profile.cards[activeCard].id);
  cJSON_AddStringToObject(root, "launcherGroup", groupCard < 0 ? "" : profile.cards[groupCard].id);
  cJSON_AddStringToObject(root, "selectedCard", launcherOpen && entryCount && entries[selection] >= 0 ? profile.cards[entries[selection]].id : "");
  lv_mem_monitor_t memory; lv_mem_monitor(&memory);
  cJSON_AddNumberToObject(root, "lvglFree", memory.free_size);
  cJSON_AddNumberToObject(root, "lvglFragmentation", memory.frag_pct);
  cJSON_AddBoolToObject(root, "transitionActive", transitionActive);
  cJSON_AddNumberToObject(root, "transitionCount", transitionCount);
  cJSON_AddStringToObject(root, "transitionAxis", transitionVertical ? "vertical" : "horizontal");
  cJSON_AddBoolToObject(root, "transitionCrossfade", transitionCrossfade);
  cJSON_AddBoolToObject(root, "profileCodecVerified", codecVerified);
  cJSON_AddBoolToObject(root, "launcherOpen", launcherOpen); cJSON_AddBoolToObject(root, "brokerConnected", brokerConnected);
  if (activeCard >= 0 && brokerConnected && available[activeCard]) cJSON_AddNumberToObject(root, "currentValue", values[activeCard]);
}
char *widgetSafeProfile()
{
  if (!profileJson) return nullptr;
  cJSON *root = cJSON_Parse(profileJson); if (!root) return nullptr;
  auto *broker = cJSON_GetObjectItemCaseSensitive(root, "broker");
  if (broker) cJSON_DeleteItemFromObjectCaseSensitive(broker, "password");
  char *json = cJSON_PrintUnformatted(root); cJSON_Delete(root); return json;
}
