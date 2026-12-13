# Сторонние компоненты

PolyForm Noncommercial применяется к авторскому коду MediaKnob. Файлы с собственными уведомлениями об авторских правах и внешние зависимости используются на условиях их правообладателей. Сохраняйте эти уведомления при распространении изменённых исходников и сборок.

## Включены в исходники

| Компонент | Где используется | Лицензия и источник |
| --- | --- | --- |
| Espressif SH8601 driver | `firmware/MediaKnob/esp_lcd_sh8601.c`, `.h` | [Apache-2.0](LICENSES/Apache-2.0.txt), Espressif Systems, 2023 |
| Espressif knob driver | `firmware/MediaKnob/bidi_switch_knob.c`, `.h`, с изменениями | [Apache-2.0](LICENSES/Apache-2.0.txt), Espressif Systems, 2016–2024 |
| Noto Sans | Сгенерированные шрифты `*_font_*.c` | [SIL Open Font License 1.1](LICENSES/OFL-1.1.txt), Copyright 2015–2021 Google LLC, [Noto Fonts](https://github.com/notofonts/noto-fonts) |

Остальной код инициализации платы основан на [демо Waveshare для этой модели](https://www.waveshare.com/wiki/ESP32-S3-Knob-Touch-LCD-1.8). Сохранены имеющиеся исходные уведомления. Сам архив производителя скачивается отдельно при подготовке сборки.

## Устанавливаются при сборке

| Компонент | Назначение | Лицензия |
| --- | --- | --- |
| [Arduino-ESP32](https://github.com/espressif/arduino-esp32) 3.2.0 | Среда прошивки | LGPL-2.1, отдельные компоненты имеют свои лицензии |
| [ESP-IDF](https://github.com/espressif/esp-idf) | В составе Arduino-ESP32 | Apache-2.0 и лицензии компонентов SDK |
| [LVGL](https://github.com/lvgl/lvgl) 8.4.0 | Экран ручки | MIT |
| [PubSubClient](https://github.com/knolleary/pubsubclient) 2.8 | MQTT | MIT |
| [.NET](https://github.com/dotnet/runtime) | Приложение Windows | MIT и уведомления дистрибутива |
| [NAudio](https://github.com/naudio/NAudio) | Микшер Windows | MIT |
| [WebView2](https://www.nuget.org/packages/Microsoft.Web.WebView2) | Встроенный веб-интерфейс | Условия Microsoft в пакете и Runtime |
| [React](https://github.com/facebook/react), [Radix UI](https://github.com/radix-ui/primitives), [shadcn/ui](https://github.com/shadcn-ui/ui) | Интерфейс приложения | MIT |
| [Lucide](https://github.com/lucide-icons/lucide) | Значки | ISC, отдельные значки Feather — MIT |

Точные версии веб-зависимостей закреплены в `src/Waveshare.DesktopUI/package-lock.json`. Полный состав .NET-зависимостей задают файлы `.csproj`. Перед распространением готовой сборки нужно сохранить лицензионные тексты из используемых пакетов и выполнить условия их распространения, включая требования LGPL.

Значки приложений Windows извлекаются на компьютере пользователя. Они принадлежат правообладателям соответствующих приложений.
