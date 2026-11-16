param([switch]$Install)
$ErrorActionPreference = 'Stop'
Push-Location $PSScriptRoot
try {
    $npm = Join-Path $PSScriptRoot '.tools/npm/package/bin/npm-cli.js'
    Push-Location src/Waveshare.DesktopUI
    try {
        if ($Install -or !(Test-Path node_modules)) { & node $npm ci; if ($LASTEXITCODE) { throw 'npm ci failed' } }
        & node $npm run build
        if ($LASTEXITCODE) { throw 'UI build failed' }
    } finally { Pop-Location }
    & ./.tools/dotnet/dotnet.exe publish src/Waveshare.Companion -c Release -r win-x64 --self-contained true -p:PublishSingleFile=true -p:IncludeNativeLibrariesForSelfExtract=true -o artifacts/companion --nologo
    if ($LASTEXITCODE) { throw 'Desktop publish failed' }
} finally { Pop-Location }
