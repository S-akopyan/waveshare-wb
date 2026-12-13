# Прошивка MediaKnob

Эта инструкция относится к Waveshare ESP32-S3-Knob-Touch-LCD-1.8. Прошивается основной ESP32-S3. Второй ESP32 остаётся со своей прошивкой.

## Подготовка

Нужны Windows x64, PowerShell 7, Git, доступ в интернет и кабель USB с передачей данных. Закройте Companion и мониторы порта на время USB-прошивки.

Из корня клонированного репозитория выполните

```powershell
./firmware/setup.ps1
./firmware/build.ps1
```

Первый скрипт скачивает Arduino CLI 1.3.1, ESP32 core 3.2.0, официальное демо Waveshare с LVGL 8.4.0 и PubSubClient 2.8. Он размещает инструменты в `.tools`, рядом с исходниками. Загрузка SDK может занять несколько минут. Повторный запуск использует установленные зависимости.

Скрипт сборки создаёт файлы в `artifacts/firmware`. Для этой платы используются 16 МБ flash, OPI PSRAM, USB Hardware CDC/JTAG и схема разделов `app3M_fat9M_16MB`. Раздел приложения занимает 3 МиБ. Настройки LVGL находятся в `firmware/config/lv_conf.h`.

## Найти порт

1. Подключите устройство к ПК кабелем с данными и включите его.
2. Откройте «Диспетчер устройств → Порты (COM и LPT)».
3. Сравните список до и после подключения. Запишите появившийся порт.

На этой модели ориентация штекера USB-C переключает соединение между ESP32-S3 и UART второго ESP32. Если нужный порт не появился, переверните штекер на стороне ручки. Если плата не отвечает, удерживайте кнопку BOOT основного ESP32-S3 при включении, затем отпустите её и проверьте порты ещё раз.

Во всех командах ниже замените `COM7` на свой порт. Определить модель чипа можно через `chip_id` после выбора esptool в следующем шаге.

## Сохранить заводскую прошивку

Полный образ позволяет вернуть исходное состояние устройства. Он может содержать пароли и настройки сети, храните его у себя.

```powershell
$esptool = Get-ChildItem .tools/arduino-data/packages/esp32/tools/esptool_py -Recurse -Filter esptool.exe |
    Sort-Object LastWriteTime -Descending | Select-Object -First 1 -ExpandProperty FullName
if (!$esptool) { throw 'Сначала выполните firmware/setup.ps1' }
& $esptool --chip esp32s3 --port COM7 chip_id
New-Item -ItemType Directory -Force artifacts/backups | Out-Null
& $esptool --chip esp32s3 --port COM7 --baud 921600 read_flash 0 0x1000000 artifacts/backups/my-device.bin
if ($LASTEXITCODE) { throw 'Не удалось прочитать flash' }
(Get-Item artifacts/backups/my-device.bin).Length
Get-FileHash artifacts/backups/my-device.bin -Algorithm SHA256
```

Ожидаемый размер — **16 777 216 байт**. Сохраните файл и хеш. Если чтение на 921600 прерывается, повторите его на 115200. Бэкап должен быть прочитан именно с вашей платы.

## Записать прошивку

```powershell
./firmware/build.ps1 -Upload -Port COM7 -BackupPath artifacts/backups/my-device.bin
```

Скрипт повторно собирает проект, проверяет наличие и размер бэкапа и запускает загрузку через Arduino CLI. При первой записи меняется таблица разделов. После записи выключите и включите устройство, затем переходите к [первой настройке](../docs/getting-started.md).

## Обновить по Wi-Fi

После первого сопряжения откройте «Настройки» в приложении ПК и выберите обновление OTA. Передайте **`MediaKnob.ino.bin`** из `artifacts/firmware`. Файлы `merged`, `bootloader` и `partitions` нужны для других способов записи.

Устройство записывает приложение в неактивный слот и после успешной проверки перезагружается. Сохраняются настройки Wi-Fi, сопряжение и карточки. Если новая версия запускается с ошибкой, восстановление выполняется по USB. Автоматический откат при логической ошибке в приложении пока отсутствует.

## Вернуть свой бэкап

Войдите в режим загрузки кнопкой BOOT, выберите фактический порт и выполните

```powershell
& $esptool --chip esp32s3 --port COM7 --baud 460800 write_flash 0 artifacts/backups/my-device.bin
```

Команда заменяет всё содержимое flash ESP32-S3, включая настройки и карточки. Используйте сохранённый образ этой платы. После завершения отключите и включите питание.

[Wi-Fi и OTA](../docs/wifi.md) · [Решение проблем](../docs/troubleshooting.md) · [Внутреннее устройство прошивки](../docs/firmware-internals.md)
