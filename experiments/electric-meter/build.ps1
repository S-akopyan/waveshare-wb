param([string]$ToolRoot)
$ErrorActionPreference='Stop'
$repoRoot=Split-Path (Split-Path $PSScriptRoot -Parent) -Parent
if(!$ToolRoot){$ToolRoot=$repoRoot}
$cli=Join-Path $ToolRoot '.tools/arduino-cli/arduino-cli.exe'
$config=Join-Path $ToolRoot '.tools/arduino-cli/arduino-cli.yaml'
$libraries=Join-Path $ToolRoot '.tools/firmware/vendor/ESP32-S3-Knob-Touch-LCD-1.8-Demo/Arduino/libraries'
if(!(Test-Path $cli)){throw 'Pass -ToolRoot with the existing local Arduino toolchain checkout.'}
& $cli compile --config-file $config --fqbn 'esp32:esp32:esp32s3:USBMode=hwcdc,CDCOnBoot=cdc,FlashSize=16M,PartitionScheme=app3M_fat9M_16MB,PSRAM=opi,DebugLevel=none' --libraries $libraries --jobs 4 --output-dir (Join-Path $repoRoot 'artifacts/firmware') (Join-Path $repoRoot 'firmware/MediaKnob')
if($LASTEXITCODE){throw 'Electric meter demo build failed'}
