# Заметки по реализации прошивки

Здесь сохранена история устройства прошивки по версиям. Отдельные ранние разделы описывают прежние ограничения и расположение элементов. Для новой установки используйте [актуальную инструкцию](../firmware/README.md), для настроек — [руководство](getting-started.md). Текущие лимиты профиля описаны в [карточках и привязках](widgets.md).

Прошивка для Waveshare ESP32-S3-Knob-Touch-LCD-1.8, основной ESP32-S3. Второй ESP32 не изменяется.

## Управление

- Свайп влево/вправо: следующий/предыдущий аудиоканал, включая общую громкость.
- Кольцо вправо/влево: изменение громкости выбранного приложения на ±2 процентных пункта за событие энкодера.
- Короткое касание центра экрана: воспроизведение/пауза.
- Длительное касание центра: включение/выключение звука выбранного канала.
- Нижние кнопки: предыдущий трек, воспроизведение/пауза, следующий трек.
- Бирюзовая дуга: громкость; оранжевая: звук выключен. Это элемент интерфейса, не индикатор захвата Windows.
- Название и исполнитель поддерживают латиницу и кириллицу. Обложки на устройство пока не передаются.
- Значки приложений 320×320 передаются с ПК из ресурсов Windows, проверяются по SHA256 и отображаются 1:1 в позиции (20,20); буферы в PSRAM. Совместимость с форматами 48×48 и 96×96 сохранена.

В текущей версии поворот по часовой стрелке прибавляет громкость, против — убавляет. Дуга синяя, положение 270° (запрошенный затем отменённый поворот на 180° не применён). Изображение не масштабируется на устройстве; прозрачные поля исходного значка обрезает приложение ПК. В PSRAM хранятся 12 последних карточек; TCP читается блоками, передачи различаются по уникальному token.

В рабочем микшере 0.4.0 оставлены только большой значок, замкнутая дуга громкости и кнопки ⏮ / ▶⏸ / ⏭. Названия, счётчик каналов, проценты, прогресс трека и IP скрыты. Текст с данными подключения появляется только в отдельном режиме настройки точки доступа.

USB или Wi-Fi подключаются к приложению ПК; без него прошивка показывает ожидание. При потере `state` на 5 секунд управление отключается до восстановления обмена; события вращения не накапливаются. [Настройка Wi-Fi, точки доступа и OTA](../docs/wifi.md).

## Сборка

Из корня репозитория:

```powershell
./firmware/build.ps1
```

Артефакты: `artifacts/firmware`. Параметры сборки зафиксированы в скрипте: ESP32 core 3.2.0, 16 MB Flash, OPI PSRAM, USB Hardware CDC/JTAG, CDC On Boot. LVGL 8.4.0 из официального демо Waveshare, конфигурация `firmware/config/lv_conf.h`.

Необходимые локальные зависимости находятся в `.tools` и исключены из Git. На новом компьютере:

1. Установить Arduino CLI в `.tools/arduino-cli` и создать конфигурацию `.tools/arduino-cli/arduino-cli.yaml` с `directories.data = C:/Waveshare/.tools/arduino-data`.
2. Установить `esp32:esp32@3.2.0`, используя индекс `https://espressif.github.io/arduino-esp32/package_esp32_index.json`.
3. Скачать [официальное демо](https://files.waveshare.com/wiki/ESP32-S3-Knob-Touch-LCD-1.8/ESP32-S3-Knob-Touch-LCD-1.8-Demo.zip) и распаковать в `.tools/firmware/vendor`. Ожидаемый путь LVGL указан в `build.ps1`.

Готовый шрифт включён в исходники, повторная генерация для обычной сборки не нужна.

## Резервная копия и запись

Перед записью нужно прочитать flash фактической платы. Локальный esptool находится в `.tools/arduino-data/packages/esp32/tools/esptool_py/4.9.dev3/esptool.exe`.

```powershell
# Приложение/монитор должны освободить COM3.
& .tools/arduino-data/packages/esp32/tools/esptool_py/4.9.dev3/esptool.exe --chip esp32s3 --port COM3 --baud 921600 read_flash 0 0x1000000 artifacts/backups/device-before.bin
Get-FileHash artifacts/backups/device-before.bin -Algorithm SHA256
./firmware/build.ps1 -Upload -Port COM3 -BackupPath artifacts/backups/device-before.bin
```

Бэкап должен иметь размер ровно 16 777 216 байт и относиться к этой плате. Скрипт проверяет наличие и размер; соответствие конкретной плате подтверждается перед его запуском. Данные flash могут содержать настройки сети: резервные копии не следует публиковать.

Для восстановления исходной flash из собственного бэкапа используется `esptool --chip esp32s3 --port COM3 write_flash 0 <backup.bin>`; эта операция заменит всё содержимое flash основного чипа.

## Проверка и соединение с ПК

```powershell
.tools/dotnet/dotnet.exe run --project tools/Waveshare.DeviceProbe -c Release -- COM3
artifacts/companion/Waveshare.Companion.exe --connect COM3
```

Проверка устройства проверяет hello, приём состояния, восстановление после слишком длинного JSON, несовместимую версию, границы громкости и отсутствие heartbeat. Она отправляет тестовые данные только на экран и не меняет громкость Windows. После проверки порт освобождается.

Приложение Windows и DeviceProbe нельзя держать на одном COM-порту одновременно. При переподключении номер COM может измениться; нужно выбрать фактический порт. Особенность этой платы: поворот штекера Type-C переключает канал между ESP32-S3 USB и вторым ESP32 UART.

Контракт: [docs/protocol.md](../docs/protocol.md). Дополнительный ответ прошивки на `{"type":"ping","version":1}` содержит `firmware`, `online`, `volume` и `uptime` для диагностики.

## Widget platform dependencies (0.9)

Run `./firmware/install-dependencies.ps1` once after the existing ESP32/Waveshare toolchain setup. It installs **PubSubClient 2.8.0** from the official Arduino library registry using the repository-local Arduino CLI configuration. `build.ps1` discovers it in the configured Arduino user library directory. The MQTT client runs exclusively in a FreeRTOS worker with bounded command/event queues; LVGL runs only in the main loop. It uses ordinary local-network MQTT (no TLS); use a trusted LAN broker. No broker credentials belong in this repository.

Profiles use the 12288-byte wire envelope. Persistence uses one atomic NVS blob containing a versioned lossless LZ stream, original byte length and SHA-256 prefix, with a 4096-byte persisted cap to leave space for prior/new blobs, Wi-Fi settings and NVS garbage collection in the 20KB NVS partition. Highly incompressible profiles can return `profile_error` (`Profile persistence failed`) even below the wire bound; the existing profile remains active. No partition layout or filesystem is formatted. The same acknowledged hash does not reset navigation. `/profile` requires the pairing bearer token and omits the broker password.

Run codec regression checks with `node firmware/tests/widget-codec.test.cjs`. This host harness executes the actual header algorithm bodies after erasing C++ scalar types; native C++ self-tests also run at boot and are reported as `profileCodecVerified` in `/info`. It covers random/repeated input up to 12288 bytes, truncated streams, bad backreferences/overruns, output-capacity rejection, and a 48-card profile with a 128-byte UTF8 password.

Authenticated connection test helpers (all require `version:1`): `widget_open` with `card` navigates an existing card; `widget_delta` with active `card` and integer `delta` (-100..100, nonzero) queues that many configured parameter steps; `widget_activate` with active `card` toggles a light or triggers a scenario. `widget_ack.reason` is `opened`, `queued`, `unavailable` or `invalid`. Queued commands do not change displayed values until an MQTT state arrives. No arbitrary topics can be supplied. `/info` also exposes `launcherGroup` and `selectedCard`; `currentCard` reports the group while viewing a subgroup, otherwise the active leaf. Applying a new profile navigates its startup card; reboot restores startup rather than transient navigation.

Pending parameter targets accumulate rapid ring/`widget_delta` input independently of displayed broker-confirmed values. Matching state, disconnect, profile replacement, or a 3-second timeout clears pending intent. Light toggles also use pending intent. Run `node firmware/tests/widget-pending.test.cjs` for source-derived regression coverage of rapid steps/toggles, intermediate echoes, queue rejection, limits, timeout and timer wrap.

Run `node firmware/tests/widget-render.test.cjs` to guard against unsupported floating-point varargs in LVGL (`LV_SPRINTF_USE_FLOAT=0`) and manually mismatched vector point counts. Direct numeric readouts use bounded libc `snprintf` before passing a string to LVGL. `/info` includes `resetReason`, `uptime`, `freeHeap`, `freePsram`, `minFreeHeap`, `loopStackFree`, `lvglFree` and `lvglFragmentation` for recovery diagnostics.

On a direct light/climate/scenario page, left/right swipes cycle through non-group siblings with the same parent in profile order, wrapping at either end. Media pages retain mixer app selection on left/right. Launcher navigation is unchanged. Run `node firmware/tests/widget-navigation.test.cjs` for sibling filtering/wrap and media passthrough regression coverage.

## Display power and haptics (0.10.0)

The display idles off after **30 seconds** by default. The validated `device_settings` command requires `version:1`, `sleepSeconds` (0,15,30,60,120,300; 0 disables timeout), and `hapticsEnabled` (boolean, default true). These two settings persist together as a versioned NVS blob in the existing `display` namespace alongside brightness. Invalid settings preserve the last values; the current settings are returned in `hello`. `wake` resets the idle timer and wakes the display. `haptic_test` requests a short double click and respects the enabled switch and hardware availability. All use the existing authenticated connection (or local USB).

Every hello and `/info` includes `sleepSeconds`, `hapticsEnabled`, `hapticsAvailable`, `displaySleeping`. `/info` adds actual `displayPwm`, `lastInput`, `hapticEffectCount`, last effect time, and DRV2605 status/mode/library/feedback/control3 readback. Current interface effects use the LRA library (6) with resonance tracking. Physical motor output still needs observation on hardware. Driver setup uses the existing legacy I2C0 on SDA11/SCL12 and 0x5A. Failed haptic transactions disable the device quietly. Ring effects have a minimum 80 ms gap, other effects a 60 ms gap, with bounded bus transaction timeouts and no waiting for playback.

On battery power, at the configured display timeout (30 seconds by default), the backlight goes off, the panel sleeps and Wi-Fi enters modem sleep. MQTT and OTA remain reachable at this stage. After five minutes of inactivity on battery power, the controller enters deep sleep with Wi-Fi off. Touch on GPIO9 or a pulse on either encoder contact (GPIO7 or GPIO8) wakes it and starts a fresh network connection. The waking contact or ring burst is consumed, and this boot skips the startup vibration. On external power, the display turns off after 30 seconds without input and Wi-Fi stays fully active. Connecting USB during display standby wakes the display at the next supply sample. A panel already in deep sleep wakes on touch or rotation. AP provisioning and OTA inhibit sleep. Disabling the battery display timeout also disables deep sleep. The authenticated `/info` response includes `wifiPowerSave`, `wakeSource` and the idle duration before the last deep sleep in `lastDeepIdleMs`.

Widget navigation uses a bounded 280ms slide with ease-in-out and primitive opacity, with no full-screen compositing buffers. The viewport always stays at (0,0); only its contents move up to 56px along the gesture axis. At the media boundary, background opacity fades instead of moving a square screen layer. Sibling navigation keeps the viewport opaque. Down opens from above; Down closing back to media exits downward. LVGL's refresh target is 16ms (actual frame rate depends on rendering and bus load). Animation targets are persistent objects; rapid navigation cancels its predecessor. MQTT redraws never start navigation animations. Sleep/OTA finish an active transition. `/info` exposes `transitionActive`, `transitionCount`, `transitionAxis` and `transitionCrossfade` for verification.

### Multimedia composition and complete frames (0.10.8)

`media_view` owns a fixed viewport and two prepared 360x360 RGB565 card frames in PSRAM. Each contains the icon, metadata and volume arc. LVGL snapshots rebuild only when source, text, volume or mute state actually changes; bitmap frames slide over 280ms without rerendering vector arcs on every animation step. The outgoing frame remains immutable; media controls stay fixed. Source changes keep the last verified card until the replacement is ready. Sleep, OTA, new navigation or leaving multimedia settles the previous animation. Snapshot failure falls back to a stationary live scene with diagnostics.

Application icons display at 264px at (48,48); master displays at 176px at (92,48), with title at y238 and muted artist at y264. Both lines have fixed height and ellipsis. Raw transport hashes remain based on the original 320px RGB565 image. Firmware resamples and applies the inner-circle crop once, then caches prepared native sprites. Windows first fits all visible logo pixels inside a safe circle, preserving square logo corners with extra padding; only background remains outside the crop. Package manifest artwork is preferred over generic executable icons, with a padded blue audio badge as fallback. `/info` exposes mediaSnapshotCount/Us/Errors and source/metadata diagnostics. The desktop preview draws its ring above art and animates it with the source.

The LCD path copies all rotated LVGL rectangles into a 259200-byte PSRAM framebuffer and publishes their dirty union only after the final part. A dedicated existing internal DMA bounce buffer is never rewritten before transfer completion. Publication runs top-to-bottom without rendering gaps, with bounded waits and error propagation. The board leaves LCD_TE unconnected: assembled bursts reduce strip tearing but cannot guarantee hardware scan synchronization. `/info` exposes display frame counts, DMA errors and render/publication timings. The 180-degree rotation continues to use the existing partial rendering buffer.

### Rotation and directional debounce (0.10.3)

The complete UI uses LVGL 8 `sw_rotate=1`, `LV_DISP_ROT_180`. It reverses the existing partial DMA buffer in place and maps the dirty rectangle. The touch BSP clamps native CST816 coordinates to 0..359; LVGL performs the 180° pointer transform exactly once. Rotation itself needs no additional full-screen framebuffer; the renderer staging and card snapshot allocations are described separately above. Native panel MADCTL remains 0x00: the [SH8601 datasheet, section 5.2.28](https://dl.espressif.com/AE/esp-iot-solution/SH8601A0_DataSheet_Preliminary_V0.0_UCS__191107_1_.pdf) reserves the row-mirror bit, so generic 0xC0 rotation is unsuitable. `/info` exposes `displayRotation=180`.

Both directional contacts now share an acceptance guard: 6ms between same-direction steps, 12ms before a reversal. This removes chatter crossing the two independently filtered channels while retaining short 150µs pulse capture. Rendering and animation duration do not gate rotation. Tests cover 1000 steps at 125 detents/s, repeated contact bounce, opposite chatter, deliberate reversals and timer wrap. Physical ring behavior still requires manual verification.

### Lossless icon transfer (0.10.3)

`icon_begin` retains `bytes` and `value` as the decoded RGB565 size and hash. Optional `encoding:"rle565"` adds `encodedBytes`; each 4-byte record is a U16LE count followed by the original two raw pixel bytes (only the count changes byte order). Offset/chunk framing counts encoded bytes. Compression is used only when smaller; absent encoding or `"raw"` preserves legacy transfers. PC firmware gating accepts 0.10.3 and newer.

The decoder checks count, alignment, input length and exact decoded size. A compressed transfer decodes into temporary PSRAM and verifies the original hash before modifying visible pixels or the cache. Allocation/decode/hash failure leaves the last valid image intact. Transfer tokens and immediate cache-hit ACKs are unchanged. `/info` adds `iconEncoding` and `iconLastWireBytes`. The Windows sender avoids per-eight-chunk timer sleeps on Wi-Fi and prepares identical native 320px pixels with LockBits; USB pacing is unchanged.

GPIO1 samples the supply divider. For a power-only cable, collect stable `batteryMillivolts` readings from `/info` with the same unit unplugged and plugged in. Send the two readings as form fields `cellMv` and `cableMv` in an authenticated POST to `/power/calibration`. The firmware saves this calibration in NVS and requires a separation of at least 300 mV. Hysteresis and two consecutive readings filter short voltage dips. This estimates the power source. Cell voltage, cable drop and load can cause the ranges to overlap. Charge current is not measured.

Run `node firmware/tests/power-policy.test.cjs` for timeout/disable/inhibit behavior, held touch, wake-contact and wake-burst consumption, cross-input protection and timer wrap. The harness also guards touch polling before filtering, suppressed asleep flushes and reuse of the legacy I2C bus.
