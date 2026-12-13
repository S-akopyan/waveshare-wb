param([switch]$Install)
$ErrorActionPreference = 'Stop'
Push-Location $PSScriptRoot
try {
    $npm = Join-Path $PSScriptRoot '.tools/npm/package/bin/npm-cli.js'
    $dotnet = Join-Path $PSScriptRoot '.tools/dotnet/dotnet.exe'
    if (!(Test-Path -LiteralPath $dotnet)) { $dotnet = (Get-Command dotnet -ErrorAction Stop).Source }
    $npmCommand = if (Test-Path -LiteralPath $npm) { 'node' } else { (Get-Command npm.cmd -ErrorAction Stop).Source }
    $npmPrefix = @()
    if (Test-Path -LiteralPath $npm) { $npmPrefix += $npm }
    Push-Location src/Waveshare.DesktopUI
    try {
        if ($Install -or !(Test-Path node_modules)) { & $npmCommand @npmPrefix ci; if ($LASTEXITCODE) { throw 'npm ci failed' } }
        & $npmCommand @npmPrefix run build
        if ($LASTEXITCODE) { throw 'UI build failed' }
    } finally { Pop-Location }
    & $dotnet publish src/Waveshare.Companion -c Release -r win-x64 --self-contained true -p:PublishSingleFile=true -p:IncludeNativeLibrariesForSelfExtract=true -o artifacts/companion --nologo
    if ($LASTEXITCODE) { throw 'Desktop publish failed' }
} finally { Pop-Location }
