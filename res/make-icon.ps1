# make-icon.ps1 - generate res/app.ico (PNG-in-ICO, 32x32, alpha) for folder-size-tagger
# usage: powershell -NoProfile -ExecutionPolicy Bypass -File res\make-icon.ps1
# keep this file pure ASCII + CRLF
Add-Type -AssemblyName System.Drawing

$dir = Split-Path -Parent $MyInvocation.MyCommand.Path
$out = Join-Path $dir 'app.ico'
$tmpPng = Join-Path $env:TEMP 'fst-icon.png'

$bmp = New-Object System.Drawing.Bitmap -ArgumentList @(32, 32)
$g = [System.Drawing.Graphics]::FromImage($bmp)
$g.SmoothingMode = [System.Drawing.Drawing2D.SmoothingMode]::AntiAlias
$g.TextRenderingHint = [System.Drawing.Text.TextRenderingHint]::AntiAlias
$g.Clear([System.Drawing.Color]::Transparent)

# dark blue round background
$bg = New-Object System.Drawing.SolidBrush -ArgumentList @([System.Drawing.Color]::FromArgb(255, 28, 100, 190))
$g.FillEllipse($bg, 1, 1, 30, 30)

# folder: tab + body (amber), with a lighter front face
$tab = New-Object System.Drawing.SolidBrush -ArgumentList @([System.Drawing.Color]::FromArgb(255, 214, 138, 20))
$g.FillRectangle($tab, 6, 9, 9, 4)
$body = New-Object System.Drawing.SolidBrush -ArgumentList @([System.Drawing.Color]::FromArgb(255, 245, 166, 35))
$g.FillRectangle($body, 6, 12, 20, 12)

# size label: white rounded tag with "G"
$white = New-Object System.Drawing.SolidBrush -ArgumentList @([System.Drawing.Color]::White)
$g.FillRectangle($white, 16, 18, 12, 10)
$dark = New-Object System.Drawing.SolidBrush -ArgumentList @([System.Drawing.Color]::FromArgb(255, 28, 100, 190))
$font = New-Object System.Drawing.Font -ArgumentList @('Segoe UI', 7, [System.Drawing.FontStyle]::Bold, [System.Drawing.GraphicsUnit]::Point)
$g.DrawString('G', $font, $dark, 19, 17)
$g.Dispose()

$bmp.Save($tmpPng, [System.Drawing.Imaging.ImageFormat]::Png)
$bmp.Dispose()

$png = [System.IO.File]::ReadAllBytes($tmpPng)
Remove-Item -LiteralPath $tmpPng -ErrorAction SilentlyContinue

# ICO container: 6-byte header + 16-byte directory entry + PNG data
$header = [byte[]](0, 0, 1, 0, 1, 0)
$d = New-Object byte[] -ArgumentList @(16)
$d[0] = 32            # width
$d[1] = 32            # height
$d[4] = 0; $d[5] = 1  # planes
$d[6] = 0; $d[7] = 32 # bit depth
$sizeB = [BitConverter]::GetBytes([uint32]$png.Length)
$d[8] = $sizeB[0]; $d[9] = $sizeB[1]; $d[10] = $sizeB[2]; $d[11] = $sizeB[3]
$d[12] = 22           # data offset = 6 + 16

$ico = $header + $d + $png
[System.IO.File]::WriteAllBytes($out, $ico)
Write-Host "icon written: $out ($($ico.Length) bytes)"
