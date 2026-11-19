#include "media_view.h"
#include "power_bsp.h"
#include "network_bsp.h"
#include "widget_bsp.h"
#include <Arduino.h>
#include <string.h>
#include <esp_heap_caps.h>
#include <esp_timer.h>
#include <mbedtls/base64.h>
#include <ctype.h>

LV_FONT_DECLARE(media_font_18);
static lv_obj_t *viewport, *content, *outgoing, *titleLabel[2], *artistLabel[2];
static lv_obj_t *currentArc, *oldArc;
static char volumeId[21];
static int pendingVolume;
static bool pendingMuted;
static char displayed[21], pendingId[21], pendingTitle[640], pendingArtist[640];
static bool active, captured, transitionPending;
static const size_t SnapshotBytes = 360 * 360 * 2;
static uint8_t *currentFrame, *oldFrame;
static lv_img_dsc_t currentFrameDescriptor, oldFrameDescriptor;
static lv_obj_t *currentCardImage, *oldCardImage;
static bool snapshotsAvailable, snapshotDirty = true, snapshotReady;
static uint32_t snapshotCount, snapshotUs, snapshotErrors;
static int swipeDirection = 1, animationDirection = 1;
static uint32_t swipeAt, animationCount;
static constexpr uint16_t mediaRowWidth[] = {260, 252};
static constexpr uint16_t mediaRowHeight = 24;
static constexpr int mediaRowY[] = {238, 264};
static char currentMetadataKey[17];
static struct TextRow {
  lv_obj_t *image;
  lv_img_dsc_t descriptor;
  uint8_t *pixels;
  char transfer[33];
  size_t received;
  unsigned colors;
  bool ready;
} textRows[2];
static bool token(const char *value, size_t length)
{
  if (!value || strlen(value) != length) return false;
  for (size_t i = 0; i < length; i++) if (!isxdigit((unsigned char)value[i])) return false;
  return true;
}
static void setMetadataKey(const char *key)
{
  if (!token(key,16)) key = "";
  if (!strcmp(currentMetadataKey,key)) return;
  strlcpy(currentMetadataKey,key,sizeof(currentMetadataKey));
  for (auto &row : textRows) {
    lv_obj_add_flag(row.image,LV_OBJ_FLAG_HIDDEN);
    lv_img_cache_invalidate_src(&row.descriptor);
    lv_img_set_src(row.image,nullptr);
    free(row.pixels);
    row.pixels = nullptr; row.received = 0; row.transfer[0] = 0; row.colors = 0; row.ready = false;
    row.descriptor.data = nullptr;
  }
  snapshotDirty = true;
}

static void copyText(char *destination, size_t capacity, const char *source)
{
  size_t length = min(strlen(source), capacity - 1);
  while (length && ((unsigned char)source[length] & 0xc0) == 0x80) length--;
  memcpy(destination, source, length); destination[length] = 0;
  for (size_t i = 0; i < length; i++) if ((unsigned char)destination[i] < 32) destination[i] = ' ';
}
static void textVisibility(int slot, bool visible)
{
  auto flag = visible ? lv_obj_clear_flag : lv_obj_add_flag;
  flag(titleLabel[slot], LV_OBJ_FLAG_HIDDEN); flag(artistLabel[slot], LV_OBJ_FLAG_HIDDEN);
  if (slot == 0) for (int i = 0; i < 2; i++) {
    auto &row = textRows[i];
    if (visible && row.ready) {
      lv_obj_clear_flag(row.image,LV_OBJ_FLAG_HIDDEN);
      lv_obj_add_flag(i ? artistLabel[0] : titleLabel[0],LV_OBJ_FLAG_HIDDEN);
    } else lv_obj_add_flag(row.image,LV_OBJ_FLAG_HIDDEN);
  }
}
static void frame(void *, int32_t progress)
{
  // Snapshot contains arc, icon and metadata; only native RGB565 blits move.
  lv_obj_set_x(oldCardImage, -animationDirection * 360 * progress / 255);
  lv_obj_set_x(currentCardImage, animationDirection * 360 * (255 - progress) / 255);
}
static void finish()
{
  lv_anim_del(currentCardImage, frame); active = false; captured = false; transitionPending = false;
  lv_obj_set_pos(content, 0, 0); lv_obj_set_pos(outgoing, 0, 0);
  lv_obj_set_pos(currentCardImage, 0, 0); lv_obj_set_pos(oldCardImage, 0, 0);
  lv_obj_add_flag(outgoing, LV_OBJ_FLAG_HIDDEN); lv_obj_add_flag(oldCardImage, LV_OBJ_FLAG_HIDDEN);
}
static void completed(lv_anim_t *) { finish(); }
static bool ensureCurrentSnapshot()
{
  if (!snapshotsAvailable) return false;
  if (!snapshotDirty && snapshotReady) return true;
  const uint32_t started = (uint32_t)esp_timer_get_time();
  // Images are siblings of the scene, so snapshots never recursively include
  // a previous card. Scene coordinates stay native even during animation.
  lv_obj_set_pos(content, 0, 0); lv_obj_clear_flag(content, LV_OBJ_FLAG_HIDDEN);
  lv_obj_update_layout(content);
  lv_img_cache_invalidate_src(&currentFrameDescriptor);
  const lv_res_t result = lv_snapshot_take_to_buf(content, LV_IMG_CF_TRUE_COLOR,
                                                 &currentFrameDescriptor, currentFrame, SnapshotBytes);
  snapshotUs = (uint32_t)esp_timer_get_time() - started;
  if (result != LV_RES_OK || currentFrameDescriptor.header.w != 360 || currentFrameDescriptor.header.h != 360) {
    snapshotErrors++; snapshotsAvailable = false; snapshotReady = false;
    finish(); lv_obj_add_flag(currentCardImage, LV_OBJ_FLAG_HIDDEN);
    // A failed snapshot falls back to the stationary live scene safely.
    lv_obj_clear_flag(content, LV_OBJ_FLAG_HIDDEN);
    return false;
  }
  snapshotCount++; snapshotDirty = false; snapshotReady = true;
  lv_img_set_src(currentCardImage, &currentFrameDescriptor);
  lv_obj_add_flag(content, LV_OBJ_FLAG_HIDDEN);
  lv_obj_clear_flag(currentCardImage, LV_OBJ_FLAG_HIDDEN); lv_obj_invalidate(currentCardImage);
  return true;
}
static void showMetadata()
{
  bool master = !strcmp(displayed, "master");
  auto *title = textRows[0].ready ? textRows[0].image : titleLabel[0];
  if (lv_obj_has_flag(title, LV_OBJ_FLAG_HIDDEN) == master) snapshotDirty = true;
  textVisibility(0, master);
  if (!master) return;
  if (strcmp(lv_label_get_text(titleLabel[0]), pendingTitle)) { lv_label_set_text(titleLabel[0], pendingTitle); snapshotDirty = true; }
  if (strcmp(lv_label_get_text(artistLabel[0]), pendingArtist)) { lv_label_set_text(artistLabel[0], pendingArtist); snapshotDirty = true; }
}
void mediaViewBegin(lv_obj_t *parent)
{
  viewport = lv_obj_create(parent); lv_obj_remove_style_all(viewport);
  lv_obj_set_size(viewport, 360, 360); lv_obj_set_pos(viewport, 0, 0);
  lv_obj_set_style_bg_color(viewport, lv_color_hex(0x09090B), 0);
  lv_obj_set_style_bg_opa(viewport, LV_OPA_COVER, 0);
  lv_obj_clear_flag(viewport, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_OVERFLOW_VISIBLE);
  outgoing = lv_obj_create(viewport); content = lv_obj_create(viewport);
  lv_obj_t *layers[] = {content, outgoing};
  for (int i = 0; i < 2; i++)
  {
    lv_obj_remove_style_all(layers[i]); lv_obj_set_size(layers[i], 360, 360); lv_obj_set_pos(layers[i], 0, 0);
    lv_obj_clear_flag(layers[i], LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_style_bg_color(layers[i], lv_color_hex(0x09090B), 0);
    lv_obj_set_style_bg_opa(layers[i], LV_OPA_COVER, 0);
    titleLabel[i] = lv_label_create(layers[i]); artistLabel[i] = lv_label_create(layers[i]);
    lv_obj_t *labels[] = {titleLabel[i], artistLabel[i]};
    for (int j = 0; j < 2; j++)
    {
      lv_obj_set_size(labels[j], mediaRowWidth[j], mediaRowHeight);
      lv_obj_align(labels[j], LV_ALIGN_TOP_MID, 0, mediaRowY[j]);
      lv_label_set_long_mode(labels[j], LV_LABEL_LONG_DOT);
      lv_obj_set_style_text_align(labels[j], LV_TEXT_ALIGN_CENTER, 0);
      lv_obj_set_style_text_font(labels[j], &media_font_18, 0);
      lv_obj_set_style_text_color(labels[j], lv_color_hex(j ? 0xA1A1AA : 0xFAFAFA), 0);
      lv_label_set_text(labels[j], ""); lv_obj_clear_flag(labels[j], LV_OBJ_FLAG_CLICKABLE);
    }
    if (i == 0) for (int j = 0; j < 2; j++) {
      textRows[j].image = lv_img_create(content);
      lv_obj_remove_style_all(textRows[j].image);
      lv_obj_clear_flag(textRows[j].image,LV_OBJ_FLAG_CLICKABLE);
    }
    textVisibility(i, false);
  }
  lv_obj_add_flag(outgoing, LV_OBJ_FLAG_HIDDEN);
  currentCardImage = lv_img_create(viewport); oldCardImage = lv_img_create(viewport);
  lv_obj_clear_flag(currentCardImage, LV_OBJ_FLAG_CLICKABLE); lv_obj_clear_flag(oldCardImage, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_add_flag(currentCardImage, LV_OBJ_FLAG_HIDDEN); lv_obj_add_flag(oldCardImage, LV_OBJ_FLAG_HIDDEN);
  lv_img_set_zoom(currentCardImage, 256); lv_img_set_zoom(oldCardImage, 256);
  currentFrame = (uint8_t *)heap_caps_malloc(SnapshotBytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  oldFrame = (uint8_t *)heap_caps_malloc(SnapshotBytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  snapshotsAvailable = currentFrame && oldFrame;
  if (!snapshotsAvailable) {
    if (currentFrame) heap_caps_free(currentFrame);
    if (oldFrame) heap_caps_free(oldFrame);
    currentFrame = oldFrame = nullptr; snapshotErrors++;
  }
}
lv_obj_t *mediaViewContent(bool old) { return old ? outgoing : content; }
bool mediaViewOpeningArc(int &value,lv_color_t &color)
{
  if(!currentArc||lv_obj_has_flag(currentArc,LV_OBJ_FLAG_HIDDEN))return false;
  value=lv_arc_get_value(currentArc);
  color=lv_obj_get_style_arc_color(currentArc,LV_PART_INDICATOR);
  return true;
}
void mediaViewAttachArc(lv_obj_t *arc)
{
  currentArc = arc; oldArc = lv_arc_create(outgoing);
  lv_obj_set_size(oldArc, 342, 342); lv_obj_center(oldArc);
  lv_arc_set_rotation(oldArc, 0); lv_arc_set_bg_angles(oldArc, 130, 50); lv_arc_set_range(oldArc, 0, 100);
  lv_arc_set_mode(oldArc, LV_ARC_MODE_NORMAL); lv_obj_remove_style(oldArc, nullptr, LV_PART_KNOB);
  lv_obj_clear_flag(oldArc, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_set_style_arc_width(oldArc, 8, LV_PART_MAIN); lv_obj_set_style_arc_width(oldArc, 8, LV_PART_INDICATOR);
  lv_obj_set_style_arc_color(oldArc, lv_color_hex(0x27272A), LV_PART_MAIN);
  lv_obj_set_style_arc_color(oldArc, lv_color_hex(0x3B82F6), LV_PART_INDICATOR);
}
static uint32_t activeVolumeColor=0x3B82F6, mutedVolumeColor=0xE87987;
void mediaViewColors(uint32_t active,uint32_t muted){activeVolumeColor=active;mutedVolumeColor=muted;}
void mediaViewVolume(const char *id, int value, bool muted)
{
  widgetMediaMuted(muted);
  strlcpy(volumeId, id, sizeof(volumeId)); pendingVolume = max(0, value); pendingMuted = muted;
  if (!strcmp(displayed, volumeId) && currentArc)
  {
    if (lv_arc_get_value(currentArc) != pendingVolume) { lv_arc_set_value(currentArc, pendingVolume); snapshotDirty = true; }
    const auto *card=widgetMediaCard();
    const auto color = lv_color_hex(muted ? (card && card->customOffColor ? card->offColor : mutedVolumeColor) : (card && card->customColor ? card->color : activeVolumeColor));
    if (lv_color_to32(lv_obj_get_style_arc_color(currentArc, LV_PART_INDICATOR)) != lv_color_to32(color)) {
      lv_obj_set_style_arc_color(currentArc, color, LV_PART_INDICATOR); snapshotDirty = true;
    }
  }
}
void mediaViewState(const char *id, const char *title, const char *artist, const char *playback, const char *metadataKey)
{
  strlcpy(pendingId, id, sizeof(pendingId));
  bool closed = !strcmp(playback, "Closed");
  setMetadataKey(closed ? "" : metadataKey);
  copyText(pendingTitle, sizeof(pendingTitle), closed ? "Ничего не играет" : (title[0] ? title : "Без названия"));
  copyText(pendingArtist, sizeof(pendingArtist), closed ? "" : artist);
  // Heartbeats refresh text in place; selecting a new source waits for its icon.
  if (!strcmp(displayed, pendingId)) showMetadata();
}
bool mediaViewReceiveText(cJSON *message, bool wifi)
{
  auto item = [message](const char *key) { return cJSON_GetObjectItemCaseSensitive(message,key); };
  const auto *type = cJSON_GetStringValue(item("type"));
  if (!type || strcmp(type,"media_text")) return false;
  const auto *key = cJSON_GetStringValue(item("key"));
  const auto *transfer = cJSON_GetStringValue(item("transfer"));
  const auto *data = cJSON_GetStringValue(item("data"));
  const auto *rowIndex = item("row");
  const auto *offset = item("offset");
  if (!key || !*currentMetadataKey || strcmp(key,currentMetadataKey) || !token(transfer,32) || !data ||
      !cJSON_IsNumber(rowIndex) || rowIndex->valuedouble != rowIndex->valueint || rowIndex->valueint < 0 || rowIndex->valueint > 1 ||
      !cJSON_IsNumber(offset) || offset->valuedouble != offset->valueint || offset->valueint < 0) return true;
  const int index = rowIndex->valueint;
  auto &row = textRows[index];
  auto acknowledge = [wifi,transfer]() {
    char reply[100];
    snprintf(reply,sizeof(reply),"{\"type\":\"media_text_ack\",\"version\":1,\"transfer\":\"%s\"}",transfer);
    if (wifi) networkSend(reply); else Serial.println(reply);
  };
  if (row.ready) {
    if (offset->valueint == 0) acknowledge();
    return true;
  }
  const size_t bytes = mediaRowWidth[index] * mediaRowHeight * 2;
  const size_t encoded = strlen(data);
  if (!encoded || encoded > 1024 || offset->valueint >= (int)bytes) return true;
  if (offset->valueint == 0) {
    if (!row.pixels) row.pixels = (uint8_t *)heap_caps_malloc(bytes,MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    strlcpy(row.transfer,transfer,sizeof(row.transfer)); row.received = 0;
  }
  if (!row.pixels || strcmp(row.transfer,transfer) || (size_t)offset->valueint != row.received) return true;
  size_t decoded = 0;
  const size_t capacity = min((size_t)768,bytes-row.received);
  if (mbedtls_base64_decode(row.pixels+row.received,capacity,&decoded,(const unsigned char *)data,encoded) || !decoded) return true;
  row.received += decoded;
  if (row.received != bytes) return true;
  for (size_t i = 0; i < bytes; i += 2) {
    const uint16_t pixel = (row.pixels[i] << 8) | row.pixels[i+1];
    const int r = ((pixel >> 11) & 31) * 255 / 31, g = ((pixel >> 5) & 63) * 255 / 63, b = (pixel & 31) * 255 / 31;
    if (max(max(r,g),b)-min(min(r,g),b) > 24) row.colors++;
  }
  row.descriptor.header.cf = LV_IMG_CF_TRUE_COLOR;
  row.descriptor.header.w = mediaRowWidth[index]; row.descriptor.header.h = mediaRowHeight;
  row.descriptor.data_size = bytes; row.descriptor.data = row.pixels;
  lv_img_set_src(row.image,&row.descriptor);
  lv_obj_align(row.image,LV_ALIGN_TOP_MID,0,mediaRowY[index]);
  row.ready = true;
  snapshotDirty = true;
  if (!strcmp(displayed,pendingId)) showMetadata();
  acknowledge();
  return true;
}
void mediaViewSwipe(int direction) { swipeDirection = direction < 0 ? -1 : 1; swipeAt = millis(); }
bool mediaViewCapture()
{
  finish();
  captured = displayed[0] && widgetMediaActive() && !powerDisplaySleeping() && !networkOtaActive();
  if (!captured || !ensureCurrentSnapshot()) { captured = false; return false; }
  memcpy(oldFrame, currentFrame, SnapshotBytes);
  lv_img_cache_invalidate_src(&oldFrameDescriptor);
  oldFrameDescriptor = currentFrameDescriptor; oldFrameDescriptor.data = oldFrame;
  lv_img_set_src(oldCardImage, &oldFrameDescriptor);
  lv_label_set_text(titleLabel[1], lv_label_get_text(titleLabel[0]));
  lv_label_set_text(artistLabel[1], lv_label_get_text(artistLabel[0]));
  textVisibility(1, !strcmp(displayed, "master"));
  lv_arc_set_value(oldArc, lv_arc_get_value(currentArc));
  lv_obj_set_style_arc_color(oldArc, lv_obj_get_style_arc_color(currentArc, LV_PART_INDICATOR), LV_PART_INDICATOR);
  return true;
}
void mediaViewCommit(const char *id)
{
  bool changed = strcmp(displayed, id) != 0;
  strlcpy(displayed, id, sizeof(displayed));
  snapshotDirty = true;
  if (!strcmp(volumeId, id)) mediaViewVolume(id, pendingVolume, pendingMuted);
  if (!strcmp(pendingId, id)) showMetadata(); else textVisibility(0, false);
  if (!changed || !captured) { finish(); return; }
  animationDirection = (uint32_t)(millis() - swipeAt) < 3000 ? swipeDirection : 1;
  // Wait for mediaViewLoop: the caller still applies the new source's volume
  // after commit, and the snapshot must contain that complete state.
  transitionPending = true; active = true;
}
// The master source can use the configured card artwork. App sources keep their Windows icon.
static void refreshMasterArt()
{
  static lv_obj_t *badge;
  static lv_point_t points[8][20];
  static const WidgetGlyph *last;
  static uint32_t lastGeneration, lastTint;
  const auto *card=widgetMediaCard();
  const bool custom=card && (card->customArt.glyph.count || !strncmp(card->icon,"i-",2) ||
    (pendingMuted && (card->offIcon[0] || card->offArt.glyph.count)));
  const auto *glyph=custom && !strcmp(displayed,"master") ? widgetCardGlyph(*card) : nullptr;
  const uint32_t tint=pendingMuted ? (card->customOffColor ? card->offColor : mutedVolumeColor) : (card->customColor ? card->color : activeVolumeColor);
  if(glyph==last && (!glyph || (lastGeneration==widgetOverviewGeneration() && lastTint==tint)))return;
  last=glyph;lastGeneration=widgetOverviewGeneration();lastTint=tint;snapshotDirty=true;
  if(!glyph){if(badge)lv_obj_add_flag(badge,LV_OBJ_FLAG_HIDDEN);return;}
  if(!badge){
    badge=lv_obj_create(content);lv_obj_remove_style_all(badge);
    lv_obj_set_pos(badge,92,48);lv_obj_set_size(badge,176,176);
    lv_obj_clear_flag(badge,LV_OBJ_FLAG_CLICKABLE|LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_style_bg_opa(badge,LV_OPA_COVER,0);
  }
  // Opaque square covers the complete underlying Windows sprite.
  lv_obj_set_style_bg_color(badge,lv_color_hex(0x09090B),0);
  lv_obj_clean(badge);lv_obj_clear_flag(badge,LV_OBJ_FLAG_HIDDEN);
  for(int i=0;i<glyph->count;i++){
    const auto &stroke=glyph->strokes[i];
    for(int j=0;j<stroke.count;j++){
      points[i][j]={(lv_coord_t)(88+3*stroke.points[2*j]-3*(glyph->minX+glyph->maxX)/2),
                    (lv_coord_t)(88+3*stroke.points[2*j+1]-3*(glyph->minY+glyph->maxY)/2)};
    }
    auto *line=lv_line_create(badge);lv_line_set_points(line,points[i],stroke.count);
    lv_obj_set_style_line_width(line,8,0);lv_obj_set_style_line_color(line,lv_color_hex(tint),0);
    lv_obj_set_style_line_rounded(line,true,0);lv_obj_clear_flag(line,LV_OBJ_FLAG_CLICKABLE);
  }
}
void mediaViewLoop()
{
  if (!widgetMediaActive() || powerDisplaySleeping() || networkOtaActive()) {
    if (active) finish();
    return;
  }
  refreshMasterArt();
  if (!ensureCurrentSnapshot()) return;
  if (!transitionPending) return;
  transitionPending = false; animationCount++;
  lv_obj_clear_flag(oldCardImage, LV_OBJ_FLAG_HIDDEN);
  frame(nullptr, 0);
  lv_anim_t animation; lv_anim_init(&animation); lv_anim_set_var(&animation, currentCardImage);
  lv_anim_set_exec_cb(&animation, frame); lv_anim_set_ready_cb(&animation, completed);
  lv_anim_set_values(&animation, 0, 255); lv_anim_set_time(&animation, 280);
  lv_anim_set_path_cb(&animation, lv_anim_path_ease_in_out); lv_anim_start(&animation);
}
void mediaViewDiagnostics(cJSON *root)
{
  cJSON_AddNumberToObject(root, "mediaSnapshotCount", snapshotCount);
  cJSON_AddNumberToObject(root, "mediaSnapshotUs", snapshotUs);
  cJSON_AddNumberToObject(root, "mediaSnapshotErrors", snapshotErrors);
  cJSON_AddBoolToObject(root, "mediaTransitionActive", active);
  cJSON_AddNumberToObject(root, "mediaTransitionCount", animationCount);
  cJSON_AddStringToObject(root, "mediaDisplayedTarget", displayed);
  cJSON_AddBoolToObject(root, "masterMetadataVisible", !strcmp(displayed, "master"));
  cJSON_AddStringToObject(root, "masterTitle", lv_label_get_text(titleLabel[0]));
  cJSON_AddStringToObject(root, "masterArtist", lv_label_get_text(artistLabel[0]));
  cJSON_AddNumberToObject(root,"mediaTextRows",textRows[0].ready + textRows[1].ready);
  cJSON_AddNumberToObject(root,"mediaTextBytes",(textRows[0].pixels ? mediaRowWidth[0]*mediaRowHeight*2 : 0) +
                         (textRows[1].pixels ? mediaRowWidth[1]*mediaRowHeight*2 : 0));
  cJSON_AddNumberToObject(root,"mediaTitleColorPixels",textRows[0].colors);
  cJSON_AddNumberToObject(root,"mediaArtistColorPixels",textRows[1].colors);
}
