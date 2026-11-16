#include "icon_bsp.h"
#include "network_bsp.h"
#include <Arduino.h>
#include <mbedtls/base64.h>
#include <mbedtls/sha256.h>
#include <esp_heap_caps.h>

static const size_t MaxBytes = 320 * 320 * 2;
static uint8_t *incoming, *pixels;
static size_t expectedBytes = 48 * 48 * 2;
static int receivingSize = 48;
static lv_img_dsc_t descriptor;
static lv_obj_t *image;
static char target[21] = "master", expectedHash[17] = "", currentHash[17] = "";
static size_t received = 0;
static bool receiving = false;
static char expectedTransfer[33] = "";
struct IconCard { char target[21]; char hash[17]; uint8_t *data; size_t bytes; int size; uint32_t used; };
static IconCard cards[12] = {};
static uint32_t useCounter = 0;

static void positionImage(int size)
{
  lv_img_set_zoom(image, 256);
  lv_obj_set_style_pad_all(image, 0, 0);
  lv_obj_set_style_border_width(image, 0, 0);
  lv_obj_set_align(image, LV_ALIGN_TOP_LEFT);
  lv_obj_set_size(image, size, size);
  lv_img_set_pivot(image, size / 2, size / 2);
  lv_obj_set_pos(image, (360 - size) / 2, (360 - size) / 2);
  if (size != 320) lv_img_set_zoom(image, 320 * 256 / size);
  lv_obj_update_layout(image);
}

static void showPixels(int size, size_t bytes)
{
  lv_img_cache_invalidate_src(&descriptor);
  descriptor.header.w = descriptor.header.h = size; descriptor.data_size = bytes;
  lv_img_set_src(image, &descriptor); positionImage(size);
  lv_obj_clear_flag(image, LV_OBJ_FLAG_HIDDEN); lv_obj_invalidate(image);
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
  if (slot->bytes < expectedBytes)
  {
    auto *storage = (uint8_t *)heap_caps_realloc(slot->data, expectedBytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!storage) return;
    slot->data = storage;
  }
  memcpy(slot->data, pixels, expectedBytes); slot->bytes = expectedBytes; slot->size = receivingSize;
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
  if (!incoming || !pixels) abort();
  descriptor.header.cf = LV_IMG_CF_TRUE_COLOR;
  descriptor.header.w = descriptor.header.h = 48;
  descriptor.data_size = expectedBytes; descriptor.data = pixels;
  image = lv_img_create(parent); lv_img_set_src(image, &descriptor);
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
      memcpy(pixels, card.data, card.bytes); strlcpy(currentHash, card.hash, sizeof(currentHash));
      card.used = ++useCounter; showPixels(card.size, card.bytes); return;
    }
  }
  lv_obj_add_flag(image, LV_OBJ_FLAG_HIDDEN);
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
    const auto *bytes = cJSON_GetObjectItemCaseSensitive(message, "bytes");
    const auto *width = cJSON_GetObjectItemCaseSensitive(message, "width");
    const auto *height = cJSON_GetObjectItemCaseSensitive(message, "height");
    int size = cJSON_IsNumber(width) ? width->valueint : 48;
    if ((size != 48 && size != 96 && size != 320) || (width && width->valuedouble != size) || (height && (!cJSON_IsNumber(height) || height->valuedouble != size))) return true;
    if (!cJSON_IsNumber(bytes) || bytes->valuedouble != size * size * 2) return true;
    if (!strcmp(hash, currentHash)) { receiving = false; acknowledge(fromWifi, transfer); return true; }
    expectedBytes = size * size * 2; receivingSize = size;
    strlcpy(expectedHash, hash, sizeof(expectedHash)); received = 0; receiving = true;
    strlcpy(expectedTransfer, transfer, sizeof(expectedTransfer));
  }
  else if (receiving && !strcmp(hash, expectedHash) && !strcmp(transfer, expectedTransfer))
  {
    if (!strcmp(type, "icon_chunk"))
    {
      const auto *offset = cJSON_GetObjectItemCaseSensitive(message, "offset");
      const char *data = text(message, "data"); size_t length = strlen(data), decoded = 0;
      if (!cJSON_IsNumber(offset) || offset->valuedouble != received || length == 0 || length > 1024 || received >= expectedBytes) { receiving = false; return true; }
      int result = mbedtls_base64_decode(incoming + received, expectedBytes - received, &decoded, (const unsigned char *)data, length);
      if (result != 0 || decoded == 0 || decoded > 768) { receiving = false; return true; }
      received += decoded;
    }
    else
    {
      receiving = false;
      if (received != expectedBytes) return true;
      unsigned char digest[32]; mbedtls_sha256(incoming, expectedBytes, digest, 0);
      char actual[17]; for (int i = 0; i < 8; i++) snprintf(actual + i * 2, 3, "%02x", digest[i]);
      if (strcmp(actual, expectedHash)) return true;
      memcpy(pixels, incoming, expectedBytes); strlcpy(currentHash, actual, sizeof(currentHash));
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
}
