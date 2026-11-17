/*
 * SPDX-FileCopyrightText: 2016-2024 Espressif Systems (Shanghai) CO LTD
 * SPDX-License-Identifier: Apache-2.0
 * Modified by planevina 2025-01-20
 * Capture the switch's two independent directional pulses, not quadrature.
 */
#include <stdlib.h>
#include <limits.h>
#include "driver/gpio.h"
#include "esp_attr.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "soc/soc_caps.h"
#include "bidi_switch_knob.h"
#define KNOB_PULSE_ATTR IRAM_ATTR
#include "knob_pulse_policy.h"
#include "knob_direction_policy.h"

typedef struct Knob {
    uint8_t pins[2]; // A/right, B/left: preserve the vendor mapping.
    knob_pulse_policy_t pulse[2];
    knob_direction_policy_t direction;
    bool enabled;
    int32_t pending, count;
    uint32_t callbackPending[KNOB_EVENT_MAX];
    knob_event_t event;
    knob_cb_t cb[KNOB_EVENT_MAX];
    void *usr_data[KNOB_EVENT_MAX];
    struct Knob *next;
} knob_dev_t;
typedef struct { knob_dev_t *knob; uint8_t channel; } gpio_owner_t;

static portMUX_TYPE s_mux = portMUX_INITIALIZER_UNLOCKED;
// ISR arguments are pin numbers, never freed pointers. Clearing this registry
// under the ISR lock also protects against handlers already running on a core.
static gpio_owner_t s_owners[SOC_GPIO_PIN_COUNT];
static knob_dev_t *s_head;
static SemaphoreHandle_t s_lifecycle;
static esp_timer_handle_t s_timer;
static bool s_running, s_dispatching;
static TaskHandle_t s_callback_task;

static bool lifecycle_lock(void)
{
    portENTER_CRITICAL(&s_mux);
    SemaphoreHandle_t mutex = s_lifecycle;
    portEXIT_CRITICAL(&s_mux);
    if (!mutex) {
        SemaphoreHandle_t candidate = xSemaphoreCreateRecursiveMutex();
        if (!candidate) return false;
        portENTER_CRITICAL(&s_mux);
        if (!s_lifecycle) { s_lifecycle = candidate; candidate = NULL; }
        mutex = s_lifecycle;
        portEXIT_CRITICAL(&s_mux);
        if (candidate) vSemaphoreDelete(candidate);
    }
    return xSemaphoreTakeRecursive(mutex, portMAX_DELAY) == pdTRUE;
}
static void lifecycle_unlock(void) { xSemaphoreGiveRecursive(s_lifecycle); }
static bool in_callback(void)
{ return s_dispatching && s_callback_task == xTaskGetCurrentTaskHandle(); }
static bool contains(knob_dev_t *knob)
{ for (knob_dev_t *p = s_head; p; p = p->next) if (p == knob) return true; return false; }

static void IRAM_ATTR knob_edge_isr(void *arg)
{
    unsigned pin = (unsigned)(uintptr_t)arg;
    bool high = gpio_get_level((gpio_num_t)pin) != 0;
    uint32_t now = (uint32_t)esp_timer_get_time();
    portENTER_CRITICAL_ISR(&s_mux);
    knob_dev_t *knob = s_owners[pin].knob;
    unsigned channel = s_owners[pin].channel;
    if (knob && knob->enabled && knobPulseEdge(&knob->pulse[channel], high, now) &&
        knobDirectionAccept(&knob->direction, channel == 0 ? 1 : -1, now)) {
        knob_event_t event = channel == 0 ? KNOB_RIGHT : KNOB_LEFT;
        if (channel == 0) {
            if (knob->pending < INT32_MAX) knob->pending++;
            if (knob->count < INT32_MAX) knob->count++;
        } else {
            if (knob->pending > INT32_MIN) knob->pending--;
            if (knob->count > INT32_MIN) knob->count--;
        }
        knob->event = event;
        if (knob->cb[event] && knob->callbackPending[event] < UINT32_MAX) knob->callbackPending[event]++;
    }
    portEXIT_CRITICAL_ISR(&s_mux);
}

static void timer_dispatch(void *arg)
{
    (void)arg;
    if (!lifecycle_lock()) return;
    s_callback_task = xTaskGetCurrentTaskHandle(); s_dispatching = true;
    // Callbacks execute only on the timer task. Bound work and retain backlog.
    for (knob_dev_t *knob = s_head; s_running && knob; knob = knob->next) {
        for (unsigned event = 0; event < KNOB_EVENT_MAX; event++) {
            for (int budget = 0; budget < 64; budget++) {
                portENTER_CRITICAL(&s_mux);
                knob_cb_t callback = knob->cb[event];
                void *user = knob->usr_data[event];
                bool invoke = knob->enabled && callback && knob->callbackPending[event];
                if (invoke) { knob->callbackPending[event]--; knob->event = (knob_event_t)event; }
                portEXIT_CRITICAL(&s_mux);
                if (!invoke) break;
                callback(knob, user);
            }
        }
    }
    s_dispatching = false; lifecycle_unlock();
}
static void disable_knob(knob_dev_t *knob)
{
    gpio_intr_disable((gpio_num_t)knob->pins[0]);
    gpio_intr_disable((gpio_num_t)knob->pins[1]);
    portENTER_CRITICAL(&s_mux);
    knob->enabled = false; knob->pending = 0; knob->event = KNOB_NONE;
    knob->callbackPending[0] = knob->callbackPending[1] = 0;
    portEXIT_CRITICAL(&s_mux);
}
static esp_err_t enable_knob(knob_dev_t *knob)
{
    portENTER_CRITICAL(&s_mux);
    for (unsigned channel = 0; channel < 2; channel++)
        knobPulseReset(&knob->pulse[channel], gpio_get_level((gpio_num_t)knob->pins[channel]) != 0);
    knob->direction.accepted = false;
    knob->enabled = true;
    portEXIT_CRITICAL(&s_mux);
    esp_err_t err = gpio_intr_enable((gpio_num_t)knob->pins[0]);
    if (err == ESP_OK) err = gpio_intr_enable((gpio_num_t)knob->pins[1]);
    if (err != ESP_OK) disable_knob(knob);
    return err;
}

knob_handle_t iot_knob_create(const knob_config_t *config)
{
    if (!config || config->gpio_encoder_a == config->gpio_encoder_b ||
        !GPIO_IS_VALID_GPIO(config->gpio_encoder_a) || !GPIO_IS_VALID_GPIO(config->gpio_encoder_b)) return NULL;
    if (!lifecycle_lock()) return NULL;
    if (in_callback() || s_owners[config->gpio_encoder_a].knob || s_owners[config->gpio_encoder_b].knob)
    { lifecycle_unlock(); return NULL; }
    knob_dev_t *knob = calloc(1, sizeof(*knob));
    if (!knob) { lifecycle_unlock(); return NULL; }
    knob->pins[0] = config->gpio_encoder_a; knob->pins[1] = config->gpio_encoder_b; knob->event = KNOB_NONE;
    bool initialized[2] = {false, false}, registered[2] = {false, false}, startedHere = false;
    // No IRAM flag: flash-cache-off intervals may postpone capture, but no
    // flash-resident GPIO helpers can be called from an IRAM-only interrupt.
    esp_err_t err = gpio_install_isr_service(0);
    if (err != ESP_OK && err != ESP_ERR_INVALID_STATE) goto fail;
    for (unsigned channel = 0; channel < 2; channel++) {
        err = knob_gpio_init(knob->pins[channel]); if (err != ESP_OK) goto fail;
        initialized[channel] = true;
        err = gpio_set_intr_type((gpio_num_t)knob->pins[channel], GPIO_INTR_ANYEDGE); if (err != ESP_OK) goto fail;
        portENTER_CRITICAL(&s_mux);
        s_owners[knob->pins[channel]] = (gpio_owner_t){knob, channel};
        portEXIT_CRITICAL(&s_mux);
        err = gpio_isr_handler_add((gpio_num_t)knob->pins[channel], knob_edge_isr, (void *)(uintptr_t)knob->pins[channel]);
        if (err != ESP_OK) goto fail;
        registered[channel] = true;
        gpio_intr_disable((gpio_num_t)knob->pins[channel]);
    }
    if (!s_timer) {
        esp_timer_create_args_t args = {.callback = timer_dispatch, .name = "knob-events", .dispatch_method = ESP_TIMER_TASK};
        err = esp_timer_create(&args, &s_timer); if (err != ESP_OK) goto fail;
    }
    if (!s_running) {
        err = esp_timer_start_periodic(s_timer, 3000); if (err != ESP_OK) goto fail;
        s_running = true; startedHere = true;
        for (knob_dev_t *p = s_head; p; p = p->next) { err = enable_knob(p); if (err != ESP_OK) goto fail; }
    }
    err = enable_knob(knob); if (err != ESP_OK) goto fail;
    knob->next = s_head; s_head = knob;
    lifecycle_unlock(); return knob;
fail:
    for (unsigned channel = 0; channel < 2; channel++) {
        if (initialized[channel]) gpio_intr_disable((gpio_num_t)knob->pins[channel]);
        if (registered[channel]) gpio_isr_handler_remove((gpio_num_t)knob->pins[channel]);
        portENTER_CRITICAL(&s_mux);
        if (s_owners[knob->pins[channel]].knob == knob) s_owners[knob->pins[channel]].knob = NULL;
        portEXIT_CRITICAL(&s_mux);
        if (initialized[channel]) knob_gpio_deinit(knob->pins[channel]);
    }
    free(knob);
    if (startedHere) {
        for (knob_dev_t *p = s_head; p; p = p->next) disable_knob(p);
        esp_timer_stop(s_timer); s_running = false;
    }
    if (!s_head && s_timer) { esp_timer_delete(s_timer); s_timer = NULL; }
    lifecycle_unlock(); return NULL;
}

esp_err_t iot_knob_delete(knob_handle_t handle)
{
    if (!handle || !lifecycle_lock()) return ESP_ERR_INVALID_ARG;
    knob_dev_t *knob = handle;
    if (in_callback()) { lifecycle_unlock(); return ESP_ERR_INVALID_STATE; }
    if (!contains(knob)) { lifecycle_unlock(); return ESP_ERR_INVALID_ARG; }
    disable_knob(knob);
    for (unsigned channel = 0; channel < 2; channel++) {
        gpio_isr_handler_remove((gpio_num_t)knob->pins[channel]);
        portENTER_CRITICAL(&s_mux); s_owners[knob->pins[channel]].knob = NULL; portEXIT_CRITICAL(&s_mux);
        knob_gpio_deinit(knob->pins[channel]);
    }
    knob_dev_t **entry = &s_head;
    while (*entry != knob) entry = &(*entry)->next;
    *entry = knob->next; free(knob);
    if (!s_head && s_timer) {
        if (s_running) esp_timer_stop(s_timer);
        esp_timer_delete(s_timer); s_timer = NULL; s_running = false;
    }
    lifecycle_unlock(); return ESP_OK;
}
esp_err_t iot_knob_register_cb(knob_handle_t handle, knob_event_t event, knob_cb_t cb, void *user)
{
    if (!handle || event < 0 || event >= KNOB_EVENT_MAX || !lifecycle_lock()) return ESP_ERR_INVALID_ARG;
    knob_dev_t *knob = handle;
    if (!contains(knob)) { lifecycle_unlock(); return ESP_ERR_INVALID_ARG; }
    portENTER_CRITICAL(&s_mux);
    knob->cb[event] = cb; knob->usr_data[event] = user; knob->callbackPending[event] = 0;
    portEXIT_CRITICAL(&s_mux);
    lifecycle_unlock(); return ESP_OK;
}
esp_err_t iot_knob_unregister_cb(knob_handle_t handle, knob_event_t event)
{ return iot_knob_register_cb(handle, event, NULL, NULL); }
int32_t iot_knob_take_delta(knob_handle_t handle)
{
    if (!handle || !lifecycle_lock()) return 0;
    knob_dev_t *knob = handle; int32_t delta = 0;
    if (contains(knob)) { portENTER_CRITICAL(&s_mux); delta = knob->pending; knob->pending = 0; portEXIT_CRITICAL(&s_mux); }
    lifecycle_unlock(); return delta;
}
knob_event_t iot_knob_get_event(knob_handle_t handle)
{
    if (!handle || !lifecycle_lock()) return KNOB_NONE;
    knob_dev_t *knob = handle; knob_event_t event = KNOB_NONE;
    if (contains(knob)) { portENTER_CRITICAL(&s_mux); event = knob->event; portEXIT_CRITICAL(&s_mux); }
    lifecycle_unlock(); return event;
}
int iot_knob_get_count_value(knob_handle_t handle)
{
    if (!handle || !lifecycle_lock()) return 0;
    knob_dev_t *knob = handle; int count = 0;
    if (contains(knob)) { portENTER_CRITICAL(&s_mux); count = knob->count; portEXIT_CRITICAL(&s_mux); }
    lifecycle_unlock(); return count;
}
esp_err_t iot_knob_clear_count_value(knob_handle_t handle)
{
    if (!handle || !lifecycle_lock()) return ESP_ERR_INVALID_ARG;
    knob_dev_t *knob = handle;
    if (!contains(knob)) { lifecycle_unlock(); return ESP_ERR_INVALID_ARG; }
    portENTER_CRITICAL(&s_mux); knob->count = 0; portEXIT_CRITICAL(&s_mux);
    lifecycle_unlock(); return ESP_OK;
}
esp_err_t iot_knob_stop(void)
{
    if (!lifecycle_lock()) return ESP_ERR_NO_MEM;
    if (in_callback() || !s_timer || !s_running) { lifecycle_unlock(); return ESP_ERR_INVALID_STATE; }
    for (knob_dev_t *p = s_head; p; p = p->next) disable_knob(p);
    esp_err_t err = esp_timer_stop(s_timer); s_running = false;
    lifecycle_unlock(); return err;
}
esp_err_t iot_knob_resume(void)
{
    if (!lifecycle_lock()) return ESP_ERR_NO_MEM;
    if (in_callback() || !s_timer || s_running) { lifecycle_unlock(); return ESP_ERR_INVALID_STATE; }
    esp_err_t err = esp_timer_start_periodic(s_timer, 3000);
    if (err == ESP_OK) {
        s_running = true;
        for (knob_dev_t *p = s_head; p; p = p->next) { err = enable_knob(p); if (err != ESP_OK) break; }
        if (err != ESP_OK) {
            for (knob_dev_t *p = s_head; p; p = p->next) disable_knob(p);
            esp_timer_stop(s_timer); s_running = false;
        }
    }
    lifecycle_unlock(); return err;
}
esp_err_t knob_gpio_init(uint32_t pin)
{
    if (!GPIO_IS_VALID_GPIO(pin)) return ESP_ERR_INVALID_ARG;
    gpio_config_t config = {.pin_bit_mask = 1ULL << pin, .mode = GPIO_MODE_INPUT,
        .intr_type = GPIO_INTR_DISABLE, .pull_up_en = GPIO_PULLUP_ENABLE, .pull_down_en = GPIO_PULLDOWN_DISABLE};
    return gpio_config(&config);
}
esp_err_t knob_gpio_deinit(uint32_t pin) { return gpio_reset_pin((gpio_num_t)pin); }
uint8_t knob_gpio_get_key_level(void *pin) { return (uint8_t)gpio_get_level((gpio_num_t)(uintptr_t)pin); }
