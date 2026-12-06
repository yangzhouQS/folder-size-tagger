# make-screenshots.ps1 - regenerate the screenshots used by README.md / DESIGN.md / AGENTS.md
# usage: powershell -NoProfile -ExecutionPolicy Bypass -File docs\make-screenshots.ps1
# needs build\folder-size-tagger.exe; the GUI is shown briefly; fixture folders are temp sparse files.
# ASCII + CRLF only. CJK fixture names are built from char codes.
$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName System.Drawing
Add-Type @"
using System; using System.Runtime.InteropServices; using System.Text; using System.Collections.Generic;
public static class FstWin {
  public delegate bool EnumProc(IntPtr h, IntPtr l);
  [StructLayout(LayoutKind.Sequential)] public struct RECT { public int Left, Top, Right, Bottom; }
  [DllImport("user32.dll")] public static extern bool SetProcessDPIAware();
  [DllImport("user32.dll")] public static extern bool PrintWindow(IntPtr h, IntPtr hdc, uint flags);
  [DllImport("user32.dll")] public static extern bool GetWindowRect(IntPtr h, out RECT r);
  [DllImport("user32.dll")] public static extern bool PostMessage(IntPtr h, uint msg, IntPtr w, IntPtr l);
  [DllImport("user32.dll")] public static extern bool EnumChildWindows(IntPtr p, EnumProc cb, IntPtr l);
  [DllImport("user32.dll")] public static extern bool EnumWindows(EnumProc cb, IntPtr l);
  [DllImport("user32.dll", CharSet=CharSet.Unicode)] public static extern int GetClassName(IntPtr h, StringBuilder s, int n);
  [DllImport("user32.dll")] public static extern int GetDlgCtrlID(IntPtr h);
  [DllImport("user32.dll")] public static extern uint GetWindowThreadProcessId(IntPtr h, out uint pid);
  public static List<IntPtr> Children(IntPtr p, string cls) {
    var r = new List<IntPtr>();
    EnumChildWindows(p, (h, l) => { var sb = new StringBuilder(64); GetClassName(h, sb, 64); if (cls == null || sb.ToString() == cls) r.Add(h); return true; }, IntPtr.Zero);
    return r;
  }
  public static IntPtr ChildById(IntPtr p, int id) {
    foreach (var h in Children(p, null)) if (GetDlgCtrlID(h) == id) return h;
    return IntPtr.Zero;
  }
  public static IntPtr FirstByClass(IntPtr p, string cls) {
    foreach (var h in Children(p, cls)) return h;
    return IntPtr.Zero;
  }
  public static IntPtr FindDialog(uint pid) {
    IntPtr found = IntPtr.Zero;
    EnumWindows((h, l) => {
      uint p; GetWindowThreadProcessId(h, out p);
      if (p == pid) { var sb = new StringBuilder(64); GetClassName(h, sb, 64); if (sb.ToString() == "#32770") { found = h; return false; } }
      return true; }, IntPtr.Zero);
    return found;
  }
}
"@
[void][FstWin]::SetProcessDPIAware()
# sparse files: large logical sizes without consuming real disk space
Add-Type @"
using System; using System.Runtime.InteropServices; using Microsoft.Win32.SafeHandles;
public static class FstSparse {
  [DllImport("kernel32.dll", CharSet=CharSet.Unicode, SetLastError=true)] public static extern SafeFileHandle CreateFileW(string name, uint access, uint share, IntPtr sa, uint disp, uint flags, IntPtr tmpl);
  [DllImport("kernel32.dll", SetLastError=true)] public static extern bool DeviceIoControl(SafeFileHandle h, uint code, IntPtr inBuf, int inSize, IntPtr outBuf, int outSize, out int ret, IntPtr ov);
  public static void Mark(string path) {
    using (var h = CreateFileW(path, 0x40000000, 0, IntPtr.Zero, 4, 0, IntPtr.Zero)) {
      if (!h.IsInvalid) { int ret; DeviceIoControl(h, 0x000900C4, IntPtr.Zero, 0, IntPtr.Zero, 0, out ret, IntPtr.Zero); }
    }
  }
}
"@

$proj = Split-Path -Parent $PSScriptRoot
$exe = Join-Path $proj 'build\folder-size-tagger.exe'
$outDir = Join-Path $proj 'docs\images'
New-Item -ItemType Directory -Path $outDir -Force | Out-Null
$fx = Join-Path $env:TEMP ('fst-demo-' + $PID)
if (Test-Path -LiteralPath $fx) { Remove-Item -LiteralPath $fx -Recurse -Force }
New-Item -ItemType Directory -Path $fx | Out-Null

function U([int[]]$codes) { return [string]::Join('', ($codes | ForEach-Object { [char]$_ })) }
function New-File([string]$path, [long]$size) {
    $fs = [System.IO.File]::Create($path)
    $fs.Dispose()
    if ($size -gt 0) {
        [FstSparse]::Mark($path)
        $fs = [System.IO.File]::Open($path, [System.IO.FileMode]::Open)
        $fs.SetLength($size)
        $fs.Dispose()
    }
    [System.IO.File]::SetLastWriteTime($path, (Get-Date).AddHours(-3))
}
function New-Folder([string]$name, [long[]]$sizes) {
    $d = Join-Path $fx $name
    New-Item -ItemType Directory -Path $d | Out-Null
    $i = 0
    foreach ($s in $sizes) { $i++; New-File (Join-Path $d ("part$i.bin")) $s }
    return $d
}

$dirs = @(
    (New-Folder ('AI' + (U 0x89C6, 0x9891, 0x521B, 0x4F5C, 0x7CFB, 0x7EDF, 0x8BFE, 0x7A0B)) @(71303168)),
    (New-Folder ('Claude Code ' + (U 0x5DE5, 0x7A0B, 0x5316, 0x5B9E, 0x6218)) @(1440000000)),
    (New-Folder ('GEO' + (U 0x64CD, 0x76D8, 0x624B, 0x5B9E, 0x6218, 0x8BFE)) @(2570000000)),
    (New-Folder ('LangGraph' + (U 0x591A) + 'Agent' + (U 0x4F01, 0x4E1A, 0x7EA7, 0x5E94, 0x7528)) @(21500000000)),
    (New-Folder ('Python' + (U 0x6838, 0x5FC3, 0x7F16, 0x7A0B)) @(17795382272)),
    (New-Folder ((U 0x5DF2, 0x6807, 0x6CE8, 0x8BFE, 0x7A0B) + '-2.0G') @(2147483648)),
    (New-Folder ((U 0x6B63, 0x5728, 0x4E0B, 0x8F7D, 0x7684, 0x8BFE, 0x7A0B)) @(1048576)),
    (New-Folder ((U 0x5C0F, 0x7EA2, 0x4E66, 0x8D77, 0x53F7, 0x8425)) @(11570))
)
New-File (Join-Path $dirs[6] 'video.mp4.baiduyun.downloading') 524288000

function Get-Rect([IntPtr]$h) { $r = New-Object 'FstWin+RECT'; [void][FstWin]::GetWindowRect($h, [ref]$r); return $r }
function Draw-Window([IntPtr]$h, $g, [int]$ox, [int]$oy) {
    $r = Get-Rect $h
    $w = $r.Right - $r.Left; $ht = $r.Bottom - $r.Top
    if ($w -le 0 -or $ht -le 0) { return }
    $bmp = New-Object System.Drawing.Bitmap -ArgumentList @($w, $ht)
    $bg = [System.Drawing.Graphics]::FromImage($bmp)
    $hdc = $bg.GetHdc()
    [void][FstWin]::PrintWindow($h, $hdc, 2)
    $bg.ReleaseHdc($hdc); $bg.Dispose()
    $g.DrawImageUnscaled($bmp, ($r.Left - $ox), ($r.Top - $oy))
    $bmp.Dispose()
}
function Save-Composite([IntPtr]$main, [IntPtr]$dlg, [string]$path) {
    $rm = Get-Rect $main
    $l = $rm.Left; $t = $rm.Top; $rr = $rm.Right; $b = $rm.Bottom
    if ($dlg -ne [IntPtr]::Zero) {
        $rd = Get-Rect $dlg
        $l = [Math]::Min($l, $rd.Left); $t = [Math]::Min($t, $rd.Top)
        $rr = [Math]::Max($rr, $rd.Right); $b = [Math]::Max($b, $rd.Bottom)
    }
    $bmp = New-Object System.Drawing.Bitmap -ArgumentList @(($rr - $l), ($b - $t))
    $g = [System.Drawing.Graphics]::FromImage($bmp)
    $g.Clear([System.Drawing.Color]::FromArgb(255, 236, 236, 236))
    Draw-Window $main $g $l $t
    if ($dlg -ne [IntPtr]::Zero) { Draw-Window $dlg $g $l $t }
    return @{ Bitmap = $bmp; Graphics = $g; OriginX = $l; OriginY = $t }
}
function Add-Callout($shot, [IntPtr]$main, [IntPtr]$ctl, [int]$n, [int]$dx, [int]$dy) {
    if ($ctl -eq [IntPtr]::Zero) { return }
    $rm = Get-Rect $main; $rc = Get-Rect $ctl
    $x = $rc.Left - $rm.Left + $dx; $y = $rc.Top - $rm.Top + $dy
    $g = $shot.Graphics
    $brush = New-Object System.Drawing.SolidBrush -ArgumentList @([System.Drawing.Color]::FromArgb(255, 214, 40, 40))
    $g.FillEllipse($brush, ($x - 12), ($y - 12), 24, 24)
    $font = New-Object System.Drawing.Font -ArgumentList @('Segoe UI', 10, [System.Drawing.FontStyle]::Bold)
    $sf = New-Object System.Drawing.StringFormat
    $sf.Alignment = [System.Drawing.StringAlignment]::Center
    $sf.LineAlignment = [System.Drawing.StringAlignment]::Center
    $rect = New-Object System.Drawing.RectangleF -ArgumentList @(($x - 12), ($y - 12), 24, 24)
    $g.DrawString([string]$n, $font, [System.Drawing.Brushes]::White, $rect, $sf)
    $font.Dispose(); $brush.Dispose()
}
function Save-Shot($shot, [string]$path) {
    $shot.Graphics.Dispose()
    $shot.Bitmap.Save($path, [System.Drawing.Imaging.ImageFormat]::Png)
    $shot.Bitmap.Dispose()
    Write-Host ('saved ' + $path)
}

try {
    $argLine = ($dirs | ForEach-Object { '"' + $_ + '"' }) -join ' '
    $p = Start-Process -FilePath $exe -ArgumentList $argLine -PassThru
    Start-Sleep -Seconds 4
    $p.Refresh()
    $main = $p.MainWindowHandle
    if ($p.HasExited -or $main -eq [IntPtr]::Zero) { throw 'main window not found' }

    # 1) main window after scanning, with callouts
    $shot = Save-Composite $main ([IntPtr]::Zero) (Join-Path $outDir 'main-window.png')
    Add-Callout $shot $main ([FstWin]::ChildById($main, 2001)) 1 0 0
    Add-Callout $shot $main ([FstWin]::ChildById($main, 2002)) 2 0 0
    $rl = Get-Rect ([FstWin]::FirstByClass($main, 'SysListView32'))
    Add-Callout $shot $main ([FstWin]::FirstByClass($main, 'SysListView32')) 3 16 ($rl.Bottom - $rl.Top - 16)
    $re = Get-Rect ([FstWin]::ChildById($main, 2009))
    Add-Callout $shot $main ([FstWin]::ChildById($main, 2009)) 4 ($re.Right - $re.Left - 12) 0
    Add-Callout $shot $main ([FstWin]::ChildById($main, 2015)) 5 0 0
    Add-Callout $shot $main ([FstWin]::ChildById($main, 2016)) 6 0 0
    $rsb = Get-Rect ([FstWin]::FirstByClass($main, 'msctls_statusbar32'))
    Add-Callout $shot $main ([FstWin]::FirstByClass($main, 'msctls_statusbar32')) 7 ($rsb.Right - $rsb.Left - 16) (($rsb.Bottom - $rsb.Top) / 2)
    Save-Shot $shot (Join-Path $outDir 'main-window.png')

    # 2) confirmation dialog
    [void][FstWin]::PostMessage($main, 0x0111, [IntPtr]2015, [IntPtr]::Zero)
    Start-Sleep -Milliseconds 1500
    $dlg = [FstWin]::FindDialog([uint32]$p.Id)
    $shot = Save-Composite $main $dlg (Join-Path $outDir 'confirm-apply.png')
    Save-Shot $shot (Join-Path $outDir 'confirm-apply.png')
    if ($dlg -eq [IntPtr]::Zero) { throw 'confirm dialog not found' }
    [void][FstWin]::PostMessage($dlg, 0x0111, [IntPtr]6, [IntPtr]::Zero)   # IDYES

    # 3) result after applying
    Start-Sleep -Milliseconds 2500
    $dlg = [FstWin]::FindDialog([uint32]$p.Id)
    $shot = Save-Composite $main $dlg (Join-Path $outDir 'after-apply.png')
    Save-Shot $shot (Join-Path $outDir 'after-apply.png')
    if ($dlg -ne [IntPtr]::Zero) { [void][FstWin]::PostMessage($dlg, 0x0111, [IntPtr]1, [IntPtr]::Zero) }  # IDOK
    Start-Sleep -Milliseconds 800
}
finally {
    if ($p -and -not $p.HasExited) { Stop-Process -Id $p.Id -Force }
    if (Test-Path -LiteralPath $fx) { Remove-Item -LiteralPath $fx -Recurse -Force }
    $buildDir = Split-Path -Parent $exe
    foreach ($junk in 'logs', 'folder-size-tagger.ini') {
        $jp = Join-Path $buildDir $junk
        if (Test-Path -LiteralPath $jp) { Remove-Item -LiteralPath $jp -Recurse -Force }
    }
}
