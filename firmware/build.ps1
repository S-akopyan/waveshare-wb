param([switch]$Upload, [string]$Port, [string]$BackupPath)
$ErrorActionPreference = 'Stop'
$repoRoot = Split-Path $PSScriptRoot -Parent
$cli = Join-Path $repoRoot '.tools/arduino-cli/arduino-cli.exe'
$config = Join-Path $repoRoot '.tools/arduino-cli/arduino-cli.yaml'
$libraries = Join-Path $repoRoot '.tools/firmware/vendor/ESP32-S3-Knob-Touch-LCD-1.8-Demo/Arduino/libraries'
if (!(Test-Path $cli) -or !(Test-Path "$libraries/lvgl/library.properties")) {
    throw 'Run ./firmware/setup.ps1 first; see firmware/README.md.'
}
$sourceConfig = "$PSScriptRoot/config/lv_conf.h"
$targetConfig = "$libraries/lv_conf.h"
if (!(Test-Path -LiteralPath $targetConfig) -or (Get-FileHash $sourceConfig).Hash -ne (Get-FileHash $targetConfig).Hash) {
    Copy-Item -LiteralPath $sourceConfig -Destination $targetConfig -Force
}
$fqbn = 'esp32:esp32:esp32s3:USBMode=hwcdc,CDCOnBoot=cdc,FlashSize=16M,PartitionScheme=app3M_fat9M_16MB,PSRAM=opi,DebugLevel=none'
$outputDir = Join-Path $repoRoot 'artifacts/firmware'
& $cli compile --config-file $config --fqbn $fqbn --libraries $libraries --jobs 4 --output-dir $outputDir "$PSScriptRoot/MediaKnob"
if ($LASTEXITCODE -ne 0) { throw "Firmware build failed: $LASTEXITCODE" }
if ($Upload) {
    if (!$Port) { throw 'Pass -Port with the actual USB port of your ESP32-S3.' }
    if (!$BackupPath -or !(Test-Path -LiteralPath $BackupPath) -or (Get-Item -LiteralPath $BackupPath).Length -ne 16777216) {
        throw 'A verified 16 MiB backup of this device is required. Pass -BackupPath before writing.'
    }
    & $cli upload --config-file $config --fqbn $fqbn --port $Port --input-dir $outputDir
    if ($LASTEXITCODE -ne 0) { throw "Firmware upload failed: $LASTEXITCODE" }
}
