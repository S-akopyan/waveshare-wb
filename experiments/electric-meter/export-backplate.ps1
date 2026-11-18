param([switch]$VerifyOnly,[string]$Source='dark-electric-face.png',[string]$Symbol='electric_backplate')
$ErrorActionPreference='Stop'
function ConvertTo-Rgb565([int]$Red,[int]$Green,[int]$Blue) {
    # System.Drawing channels are bytes. Widen before shifting or PowerShell
    # truncates the red/green bits at byte width before the OR result widens.
    return (($Red -shr 3) -shl 11) -bor (($Green -shr 2) -shl 5) -bor ($Blue -shr 3)
}
foreach($sample in @(@(255,0,0,0xF800),@(0,255,0,0x07E0),@(0,0,255,0x001F),@(255,255,255,0xFFFF),@(235,228,209,0xEF3A))) {
    if((ConvertTo-Rgb565 $sample[0] $sample[1] $sample[2]) -ne $sample[3]) { throw 'RGB565 color regression' }
}
Write-Output 'PASS: RGB565 primary colors, white and warm enamel retain all channel bits'
if($VerifyOnly){return}
Add-Type -AssemblyName System.Drawing
$repoRoot=Split-Path (Split-Path $PSScriptRoot -Parent) -Parent
$inputImage=[System.Drawing.Image]::FromFile((Join-Path $PSScriptRoot $Source))
$bitmap=[System.Drawing.Bitmap]::new(360,360)
$graphics=[System.Drawing.Graphics]::FromImage($bitmap)
try {
    $graphics.InterpolationMode=[System.Drawing.Drawing2D.InterpolationMode]::HighQualityBicubic
    $graphics.DrawImage($inputImage,0,0,360,360)
    $output=[System.Text.StringBuilder]::new(1400000)
    [void]$output.AppendLine("// Generated from experiments/electric-meter/$Source; RGB565 byte-swapped for LVGL.")
    [void]$output.AppendLine('#include "lvgl.h"')
    [void]$output.AppendLine("static const uint8_t $($Symbol)_map[] = {")
    for($y=0;$y -lt 360;$y++) {
        for($x=0;$x -lt 360;$x++) {
            $pixel=$bitmap.GetPixel($x,$y)
            $rgb565=ConvertTo-Rgb565 $pixel.R $pixel.G $pixel.B
            [void]$output.Append(('0x{0:X2},0x{1:X2},' -f ($rgb565 -shr 8),($rgb565 -band 255)))
        }
        [void]$output.AppendLine()
    }
    [void]$output.AppendLine('};')
    [void]$output.AppendLine("const lv_img_dsc_t $Symbol = {.header = {.cf=LV_IMG_CF_TRUE_COLOR, .always_zero=0, .reserved=0, .w=360, .h=360}, .data_size=sizeof($($Symbol)_map), .data=$($Symbol)_map};")
    $outputPath=Join-Path $repoRoot "experiments/electric-meter/firmware-widget/$Symbol.c"
    $outputText=$output.ToString()
    if(!(Test-Path -LiteralPath $outputPath) -or [System.IO.File]::ReadAllText($outputPath) -cne $outputText){
        [System.IO.File]::WriteAllText($outputPath,$outputText,[System.Text.UTF8Encoding]::new($false))
    }
} finally { $graphics.Dispose();$bitmap.Dispose();$inputImage.Dispose() }
