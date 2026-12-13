# Сборка из исходников

Основная среда разработки — Windows x64. Команды выполняются в PowerShell 7 из корня репозитория. Путь может быть любым, в том числе с пробелами.

## Инструменты

- [Git](https://git-scm.com/downloads/win).
- [PowerShell 7](https://github.com/PowerShell/PowerShell/releases).
- [.NET SDK 10](https://dotnet.microsoft.com/download/dotnet/10.0).
- [Node.js](https://nodejs.org/en/download) 22.12 или новее с npm. Для этой сборки подходит Node 24 LTS.
- [WebView2 Runtime](https://developer.microsoft.com/microsoft-edge/webview2/) для запуска приложения.

Проверьте, что команды `git --version`, `dotnet --version`, `node --version` и `npm.cmd --version` доступны в новом терминале.

```powershell
git clone https://github.com/S-akopyan/waveshare-wb.git
Set-Location waveshare-wb
```

## Приложение Windows

```powershell
./build-desktop.ps1 -Install
```

Скрипт устанавливает веб-зависимости из lock-файла, собирает интерфейс и публикует автономное x64-приложение в `artifacts/companion`. При повторной сборке можно опустить `-Install`. Скрипт поддерживает системные `dotnet` и `npm.cmd`, а также локальные инструменты в `.tools`.

Внутри `companion` должны быть `Waveshare.Companion.exe` и папка `ui`. Не переносите только EXE, веб-интерфейс загружается из `ui`.

Для разработки с перезапуском приложения сначала соберите веб-интерфейс, затем запустите

```powershell
dotnet run --project src/Waveshare.Companion
```

Веб-интерфейс можно открыть отдельно через `npm.cmd run dev` в `src/Waveshare.DesktopUI`. Связь с Windows, устройством и сохранение настроек доступны во встроенном WebView2, поэтому отдельный браузер подходит для работы над вёрсткой.

## Прошивка

```powershell
./firmware/setup.ps1
./firmware/build.ps1
```

Зависимости размещаются в `.tools`. Версии ESP32 core и LVGL проверяются скриптом подготовки. Готовые файлы появляются в `artifacts/firmware`.

При последующих запусках достаточно `firmware/build.ps1`. USB-запись и возврат заводской прошивки описаны в [руководстве по прошивке](../firmware/README.md).

## Проверки

```powershell
dotnet run --project tests/Waveshare.Checks -c Release
dotnet run --project tests/AliceCatalog.Checks -c Release
node --test firmware/tests/*.test.cjs
```

Тест вращения дисплея читает исходники LVGL из `.tools`, поэтому сначала выполните `firmware/setup.ps1`. Если инструменты находятся в другом клоне, перед тестом задайте `$env:WAVESHARE_TOOL_ROOT` равным пути к нему.

Для браузерных тестов нужен установленный Google Chrome. В `src/Waveshare.DesktopUI` выполните

```powershell
npm.cmd ci
npm.cmd run build
npm.cmd test
```

Playwright сам запускает preview на `127.0.0.1:4173`. Этот порт должен быть свободен. Тесты интерфейса используют фиктивный обмен с приложением и не меняют устройства в доме.

Аппаратные утилиты лежат в `tools`. Они могут переключать карточки, отправлять команды и прошивать устройство. Запускайте их после чтения соответствующего `Program.cs` и только на своих тестовых каналах.
