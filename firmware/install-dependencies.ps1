param()
$ErrorActionPreference = 'Stop'
$repoRoot = Split-Path $PSScriptRoot -Parent
& "$repoRoot/.tools/arduino-cli/arduino-cli.exe" lib install 'PubSubClient@2.8' --config-file "$repoRoot/.tools/arduino-cli/arduino-cli.yaml"
if ($LASTEXITCODE -ne 0) { throw 'PubSubClient installation failed' }
