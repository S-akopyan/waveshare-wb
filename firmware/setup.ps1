param()
$ErrorActionPreference = 'Stop'
$repoRoot = Split-Path $PSScriptRoot -Parent
$toolRoot = Join-Path $repoRoot '.tools'
$cliFolder = Join-Path $toolRoot 'arduino-cli'
$cli = Join-Path $cliFolder 'arduino-cli.exe'
$config = Join-Path $cliFolder 'arduino-cli.yaml'
$dataFolder = Join-Path $toolRoot 'arduino-data'
$userFolder = Join-Path $toolRoot 'arduino-user'
$vendor = Join-Path $toolRoot 'firmware/vendor'
$libraries = Join-Path $vendor 'ESP32-S3-Knob-Touch-LCD-1.8-Demo/Arduino/libraries'
$indexUrl = 'https://espressif.github.io/arduino-esp32/package_esp32_index.json'
New-Item -ItemType Directory -Force -Path $cliFolder, $dataFolder, $userFolder, $vendor | Out-Null

if (!(Test-Path -LiteralPath $cli)) {
    $archive = Join-Path $cliFolder 'arduino-cli.zip'
    $url = 'https://github.com/arduino/arduino-cli/releases/download/v1.3.1/arduino-cli_1.3.1_Windows_64bit.zip'
    Write-Host 'Downloading Arduino CLI 1.3.1...'
    Invoke-WebRequest $url -OutFile $archive
    Expand-Archive -LiteralPath $archive -DestinationPath $cliFolder -Force
}
if (!(Test-Path -LiteralPath $config)) {
    $dataPath = $dataFolder.Replace('\', '/')
    $userPath = $userFolder.Replace('\', '/')
    $yaml = "board_manager:`n  additional_urls:`n    - $indexUrl`ndirectories:`n  data: $dataPath`n  user: $userPath`n"
    [IO.File]::WriteAllText($config, $yaml, [Text.UTF8Encoding]::new($false))
}

Write-Host 'Installing ESP32 core 3.2.0...'
$installed = & $cli core list --format json --config-file $config 2>$null | ConvertFrom-Json
if ($LASTEXITCODE -ne 0 -or !($installed.platforms | Where-Object { $_.id -eq 'esp32:esp32' -and $_.installed_version -eq '3.2.0' })) {
    & $cli core update-index --additional-urls $indexUrl --config-file $config
    if ($LASTEXITCODE) { throw 'Arduino indexes are unavailable. Check access to downloads.arduino.cc and retry setup.ps1.' }
    & $cli core install 'esp32:esp32@3.2.0' --additional-urls $indexUrl --config-file $config
    if ($LASTEXITCODE) { throw 'Could not install ESP32 core 3.2.0.' }
}

if (!(Test-Path -LiteralPath (Join-Path $libraries 'lvgl/library.properties'))) {
    $demo = Join-Path $vendor 'waveshare-demo.zip'
    Write-Host 'Downloading the Waveshare demo (LVGL and board libraries)...'
    Invoke-WebRequest 'https://files.waveshare.com/wiki/ESP32-S3-Knob-Touch-LCD-1.8/ESP32-S3-Knob-Touch-LCD-1.8-Demo.zip' -OutFile $demo
    Expand-Archive -LiteralPath $demo -DestinationPath $vendor -Force
}
$properties = Join-Path $libraries 'lvgl/library.properties'
if (!(Test-Path -LiteralPath $properties) -or !(Select-String -LiteralPath $properties -Pattern '^version=8\.4\.0\s*$' -Quiet)) {
    throw 'Expected LVGL 8.4.0 in the official demo. Check the archive layout and firmware/README.md.'
}
Copy-Item -LiteralPath (Join-Path $PSScriptRoot 'config/lv_conf.h') -Destination (Join-Path $libraries 'lv_conf.h') -Force
& (Join-Path $PSScriptRoot 'install-dependencies.ps1')
Write-Host 'Ready. Build with ./firmware/build.ps1'
