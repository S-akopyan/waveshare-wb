# Источники

Аппаратные драйверы `lcd_bsp.*`, `lcd_config.h`, `lcd_bl_pwm_bsp.*`, `cst816.*`, `esp_lcd_sh8601.*`, `bidi_switch_knob.*` взяты из официального демо Waveshare:

https://files.waveshare.com/wiki/ESP32-S3-Knob-Touch-LCD-1.8/ESP32-S3-Knob-Touch-LCD-1.8-Demo.zip

В `lcd_bsp.c` отключены демонстрационные widgets и отдельная задача LVGL: обработка интерфейса выполняется в Arduino loop. Заголовки авторского права Espressif и Apache-2.0 сохранены в исходных файлах, где они присутствуют. Прочие аппаратные файлы поставляются Waveshare без явного заголовка лицензии в демо; это не означает, что на них распространяется лицензия нашего приложения.

LVGL 8.4.0 — MIT, подключается из официального демо при сборке; текст лицензии находится в поставке библиотеки.

Шрифт `media_font_18.c` сгенерирован из Noto Sans Regular (notofonts/noto-fonts), размер 18 px, диапазоны Latin и Cyrillic, lv_font_conv 1.5.3. Лицензия SIL OFL 1.1: `licenses/Noto-OFL.txt`.
