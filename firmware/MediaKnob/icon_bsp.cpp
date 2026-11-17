#include "icon_bsp.h"
#include "network_bsp.h"
#include "icon_rle565.h"
#include "icon_resample565.h"
#include "media_view.h"
#include <Arduino.h>
#include <mbedtls/base64.h>
#include <mbedtls/sha256.h>
#include <esp_heap_caps.h>

static const size_t MaxBytes = 320 * 320 * 2;
static uint8_t *incoming, *pixels;
static const size_t MaxRenderedBytes = 264 * 264 * 2;
static uint8_t *renderedSprite;
static size_t expectedBytes = 48 * 48 * 2;
static size_t expectedWireBytes = 48 * 48 * 2;
static bool receivingRle = false;
static size_t lastWireBytes = 0;
static bool lastRle = false;
static int receivingSize = 48;
static lv_img_dsc_t descriptor;
static lv_obj_t *image;
static lv_obj_t *outgoingImage;
static uint8_t *outgoingPixels;
static lv_img_dsc_t outgoingDescriptor;
static char displayedTarget[21];
static char target[21] = "master", expectedHash[17] = "", currentHash[17] = "";
static size_t received = 0;
static bool receiving = false;
static char expectedTransfer[33] = "";
struct IconCard { char target[21]; char hash[17]; uint8_t *data; size_t bytes; int size; uint32_t used; };
static IconCard cards[12] = {};
static uint32_t useCounter = 0;

static void positionImageObject(lv_obj_t *object, int size, const char *id)
{
  auto layout = mediaIconLayout(!strcmp(id, "master"));
  lv_img_set_zoom(object, 256);
  lv_obj_set_style_pad_all(object, 0, 0);
  lv_obj_set_style_border_width(object, 0, 0);
  lv_obj_set_align(object, LV_ALIGN_TOP_LEFT);
  lv_obj_set_size(object, size, size);
  lv_img_set_pivot(object, 0, 0);
  lv_obj_set_pos(object, layout.x - 32, layout.y - 32);
  lv_obj_update_layout(object);
}
static void positionImage(int size) { positionImageObject(image, size, target); }
static void captureCurrent()
{
  if (!displayedTarget[0] || !strcmp(displayedTarget, target) || !mediaViewCapture()) return;
  memcpy(outgoingPixels, descriptor.data, descriptor.data_size);
  lv_img_cache_invalidate_src(&outgoingDescriptor);
  outgoingDescriptor = descriptor; outgoingDescriptor.data = outgoingPixels;
  lv_img_set_src(outgoingImage, &outgoingDescriptor);
  positionImageObject(outgoingImage, descriptor.header.w, displayedTarget);
  lv_obj_clear_flag(outgoingImage, LV_OBJ_FLAG_HIDDEN);
}

static void showNativeSprite(int size, size_t bytes)
{
  lv_img_cache_invalidate_src(&descriptor);
  descriptor.header.w = descriptor.header.h = size;
  descriptor.data_size = bytes; descriptor.data = renderedSprite;
  lv_img_set_src(image, &descriptor); positionImage(size);
  lv_obj_clear_flag(image, LV_OBJ_FLAG_HIDDEN); lv_obj_invalidate(image);
  strlcpy(displayedTarget, target, sizeof(displayedTarget)); mediaViewCommit(target);
}

static void showPixels(int size, size_t bytes)
{
  const auto layout = mediaIconLayout(!strcmp(target, "master"));
  lv_img_cache_invalidate_src(&descriptor);
  if (!iconResample565(pixels, bytes, size, renderedSprite, MaxRenderedBytes, layout.size)) return;
  iconClip565Circle(renderedSprite, layout.size, layout.x, layout.y);
  showNativeSprite(layout.size, layout.size * layout.size * 2);
}

static void cachePixels()
{
  IconCard *slot = &cards[0];
  for (auto &card : cards)
  {
    if (!strcmp(card.target, target)) { slot = &card; break; }
    if (!card.data) { slot = &card; break; }
    if (card.used < slot->used) slot = &card;
  }
  if (slot->bytes < descriptor.data_size)
  {
    auto *storage = (uint8_t *)heap_caps_realloc(slot->data, descriptor.data_size, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!storage) return;
    slot->data = storage;
  }
  memcpy(slot->data, renderedSprite, descriptor.data_size); slot->bytes = descriptor.data_size; slot->size = descriptor.header.w;
  strlcpy(slot->target, target, sizeof(slot->target)); strlcpy(slot->hash, currentHash, sizeof(slot->hash));
  slot->used = ++useCounter;
}

static const char *text(cJSON *root, const char *name)
{
  const auto *value = cJSON_GetObjectItemCaseSensitive(root, name);
  return cJSON_IsString(value) && value->valuestring ? value->valuestring : "";
}

void iconInit(lv_obj_t *parent)
{
  incoming = (uint8_t *)heap_caps_malloc(MaxBytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  pixels = (uint8_t *)heap_caps_calloc(MaxBytes, 1, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  outgoingPixels = (uint8_t *)heap_caps_malloc(MaxBytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  renderedSprite = (uint8_t *)heap_caps_calloc(MaxRenderedBytes, 1, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  if (!incoming || !pixels || !outgoingPixels || !renderedSprite) abort();
  descriptor.header.cf = LV_IMG_CF_TRUE_COLOR;
  descriptor.header.w = descriptor.header.h = 48;
  descriptor.data_size = expectedBytes; descriptor.data = renderedSprite;
  lv_obj_t *holders[2];
  for (int i = 0; i < 2; i++)
  {
    auto *holder = lv_obj_create(i ? mediaViewContent(true) : parent);
    lv_obj_remove_style_all(holder); lv_obj_set_size(holder, 296, 296); lv_obj_set_pos(holder, 32, 32);
    // Sprites already contain the safe-circle crop; avoid per-frame LVGL masks.
    lv_obj_clear_flag(holder, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_OVERFLOW_VISIBLE);
    holders[i] = holder;
  }
  image = lv_img_create(holders[0]); lv_img_set_src(image, &descriptor);
  outgoingImage = lv_img_create(holders[1]);
  lv_img_set_antialias(outgoingImage, true);
  lv_obj_clear_flag(image, LV_OBJ_FLAG_CLICKABLE); lv_obj_clear_flag(outgoingImage, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_add_flag(outgoingImage, LV_OBJ_FLAG_HIDDEN);
  positionImage(48);
  lv_img_set_antialias(image, true);
  lv_obj_add_flag(image, LV_OBJ_FLAG_HIDDEN);
}

void iconSetTarget(const char *selected)
{
  if (strcmp(target, selected) == 0) return;
  strlcpy(target, selected, sizeof(target));
  receiving = false; currentHash[0] = 0;
  expectedTransfer[0] = 0;
  for (auto &card : cards)
  {
    if (card.data && !strcmp(card.target, target))
    {
      captureCurrent();
      memcpy(renderedSprite, card.data, card.bytes); strlcpy(currentHash, card.hash, sizeof(currentHash));
      card.used = ++useCounter; showNativeSprite(card.size, card.bytes); return;
    }
  }
  // Keep the last verified card while its replacement arrives over Wi-Fi.
}

static void acknowledge(bool wifi, const char *transfer)
{
  char reply[220];
  if (transfer[0]) snprintf(reply, sizeof(reply), "{\"type\":\"icon_ack\",\"target\":\"%s\",\"value\":\"%s\",\"transfer\":\"%s\"}", target, currentHash, transfer);
  else snprintf(reply, sizeof(reply), "{\"type\":\"icon_ack\",\"target\":\"%s\",\"value\":\"%s\"}", target, currentHash);
  if (wifi) networkSend(reply); else Serial.println(reply);
}

bool iconReceive(cJSON *message, bool fromWifi)
{
  const char *type = text(message, "type");
  if (strcmp(type, "icon_begin") && strcmp(type, "icon_chunk") && strcmp(type, "icon_end")) return false;
  if (strcmp(text(message, "target"), target)) return true;
  const char *hash = text(message, "value");
  const char *transfer = text(message, "transfer");
  if (transfer[0])
  {
    if (strlen(transfer) != 32) return true;
    for (int i = 0; i < 32; i++) if (!isxdigit((unsigned char)transfer[i])) return true;
  }
  if (strlen(hash) != 16) return true;
  for (int i = 0; i < 16; i++) if (!isxdigit((unsigned char)hash[i])) return true;
  if (!strcmp(type, "icon_begin"))
  {
    // A new begin supersedes any incomplete transfer, including invalid begins.
    receiving = false;
    const auto *bytes = cJSON_GetObjectItemCaseSensitive(message, "bytes");
    const auto *width = cJSON_GetObjectItemCaseSensitive(message, "width");
    const auto *height = cJSON_GetObjectItemCaseSensitive(message, "height");
    int size = cJSON_IsNumber(width) ? width->valueint : 48;
    if ((size != 48 && size != 96 && size != 320) || (width && width->valuedouble != size) || (height && (!cJSON_IsNumber(height) || height->valuedouble != size))) return true;
    if (!cJSON_IsNumber(bytes) || bytes->valuedouble != size * size * 2) return true;
    const auto *encodingField = cJSON_GetObjectItemCaseSensitive(message, "encoding");
    const char *encoding = text(message, "encoding");
    bool rle = !strcmp(encoding, "rle565");
    if (encodingField && (!cJSON_IsString(encodingField) || (!rle && strcmp(encoding, "raw")))) return true;
    size_t wireBytes = size * size * 2;
    if (rle)
    {
      const auto *encodedBytes = cJSON_GetObjectItemCaseSensitive(message, "encodedBytes");
      if (!cJSON_IsNumber(encodedBytes) || encodedBytes->valuedouble <= 0 || encodedBytes->valuedouble > wireBytes) return true;
      size_t encodedSize = (size_t)encodedBytes->valuedouble;
      if (encodedBytes->valuedouble != encodedSize || encodedSize % 4) return true;
      wireBytes = encodedSize;
    }
    if (!strcmp(hash, currentHash)) { receiving = false; acknowledge(fromWifi, transfer); return true; }
    expectedBytes = size * size * 2; receivingSize = size;
    expectedWireBytes = wireBytes; receivingRle = rle;
    strlcpy(expectedHash, hash, sizeof(expectedHash)); received = 0; receiving = true;
    strlcpy(expectedTransfer, transfer, sizeof(expectedTransfer));
  }
  else if (receiving && !strcmp(hash, expectedHash) && !strcmp(transfer, expectedTransfer))
  {
    if (!strcmp(type, "icon_chunk"))
    {
      const auto *offset = cJSON_GetObjectItemCaseSensitive(message, "offset");
      const char *data = text(message, "data"); size_t length = strlen(data), decoded = 0;
      if (!cJSON_IsNumber(offset) || offset->valuedouble != received || length == 0 || length > 1024 || received >= expectedWireBytes) { receiving = false; return true; }
      int result = mbedtls_base64_decode(incoming + received, expectedWireBytes - received, &decoded, (const unsigned char *)data, length);
      if (result != 0 || decoded == 0 || decoded > 768) { receiving = false; return true; }
      received += decoded;
    }
    else
    {
      receiving = false;
      if (received != expectedWireBytes) return true;
      uint8_t *scratch = nullptr;
      const uint8_t *raw = incoming;
      if (receivingRle)
      {
        scratch = (uint8_t *)heap_caps_malloc(expectedBytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        if (!scratch) return true;
        if (!iconDecodeRle565(incoming, expectedWireBytes, scratch, expectedBytes)) { heap_caps_free(scratch); return true; }
        raw = scratch;
      }
      unsigned char digest[32]; mbedtls_sha256(raw, expectedBytes, digest, 0);
      char actual[17]; for (int i = 0; i < 8; i++) snprintf(actual + i * 2, 3, "%02x", digest[i]);
      if (strcmp(actual, expectedHash)) { if (scratch) heap_caps_free(scratch); return true; }
      captureCurrent();
      memcpy(pixels, raw, expectedBytes); strlcpy(currentHash, actual, sizeof(currentHash));
      if (scratch) heap_caps_free(scratch);
      lastWireBytes = expectedWireBytes; lastRle = receivingRle;
      showPixels(receivingSize, expectedBytes); cachePixels();
      acknowledge(fromWifi, expectedTransfer);
    }
  }
  return true;
}

const char *iconCurrentHash() { return currentHash; }

void iconDiagnostics(cJSON *root)
{
  lv_obj_update_layout(image);
  lv_area_t area; lv_obj_get_coords(image, &area);
  cJSON_AddNumberToObject(root, "iconX", area.x1); cJSON_AddNumberToObject(root, "iconY", area.y1);
  cJSON_AddNumberToObject(root, "iconWidth", lv_obj_get_width(image)); cJSON_AddNumberToObject(root, "iconHeight", lv_obj_get_height(image));
  cJSON_AddNumberToObject(root, "iconZoom", lv_img_get_zoom(image));
  cJSON_AddStringToObject(root, "iconTarget", target); cJSON_AddStringToObject(root, "iconHash", currentHash);
  int count = 0; for (auto &card : cards) if (card.data) count++;
  cJSON_AddNumberToObject(root, "iconCacheCount", count);
  cJSON_AddBoolToObject(root, "iconReceiving", receiving);
  cJSON_AddNumberToObject(root, "iconBytesReceived", received);
  cJSON_AddStringToObject(root, "iconEncoding", lastRle ? "rle565" : "raw");
  cJSON_AddNumberToObject(root, "iconLastWireBytes", lastWireBytes);
}
