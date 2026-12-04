# The README's screenshots: every page of Pad2Link's window, then the installer's welcome screen, in
# French and in English, into assets/screenshots/<language>/<name>.png.
#
# Needs the daemon running with a controller connected (the pages show its state). Each window is
# started in screenshot mode (PAD2LINK_SCREENSHOT=<page>:<language>:<theme>): it opens on that page, beside
# a window already open, with the controller's Bluetooth address and serial
# number hidden; the installer shows its welcome screen as on a PC without Pad2Link. The capture is
# the window as Windows draws it, title bar included, without the invisible resize borders.
#
#   powershell -ExecutionPolicy Bypass -File tools\screenshots\capture.ps1 [-Languages fr] [-Pages test]
#
# -TestDelay gives time to hold a few buttons and tilt the sticks before the test page is captured.
param(
    [string]$Apps = (Join-Path $PSScriptRoot "..\..\build\windows-cross-release\apps"),
    [string]$Out = (Join-Path $PSScriptRoot "..\..\assets\screenshots"),
    [string[]]$Languages = @("fr", "en"),
    [string]$Theme = "dark",  # dark, light or auto (Windows')
    [string[]]$Pages = @("test", "setup", "controller", "audio", "diagnostic", "preferences"),  # the README's
    [int]$TestDelay = 0
)

$ErrorActionPreference = "Stop"
# With -File, "-Pages a,b" arrives as one string.
$Languages = $Languages | ForEach-Object { $_ -split "," }
$Pages = $Pages | ForEach-Object { $_ -split "," }
Add-Type -AssemblyName System.Drawing
Add-Type @"
using System;
using System.Runtime.InteropServices;
public static class Shot {
    [StructLayout(LayoutKind.Sequential)] public struct RECT { public int Left, Top, Right, Bottom; }
    [DllImport("user32.dll")] public static extern bool SetProcessDpiAwarenessContext(IntPtr value);
    [DllImport("user32.dll")] public static extern bool GetWindowRect(IntPtr window, out RECT rect);
    [DllImport("user32.dll")] public static extern bool PrintWindow(IntPtr window, IntPtr dc, uint flags);
    [DllImport("user32.dll")] public static extern bool PostMessage(IntPtr window, uint message, IntPtr w, IntPtr l);
    [DllImport("dwmapi.dll")] public static extern int DwmGetWindowAttribute(IntPtr window, int attribute, out RECT rect, int size);
}
"@
[Shot]::SetProcessDpiAwarenessContext([IntPtr]-4) | Out-Null  # per monitor v2: real pixels

function Save-Window([IntPtr]$window, [string]$file) {
    $outer = New-Object Shot+RECT
    [Shot]::GetWindowRect($window, [ref]$outer) | Out-Null
    $frame = New-Object Shot+RECT
    [Shot]::DwmGetWindowAttribute($window, 9, [ref]$frame, 16) | Out-Null  # DWMWA_EXTENDED_FRAME_BOUNDS
    $bitmap = New-Object System.Drawing.Bitmap ($outer.Right - $outer.Left), ($outer.Bottom - $outer.Top)
    $graphics = [System.Drawing.Graphics]::FromImage($bitmap)
    $dc = $graphics.GetHdc()
    [Shot]::PrintWindow($window, $dc, 2) | Out-Null  # PW_RENDERFULLCONTENT: Direct3D content included
    $graphics.ReleaseHdc($dc)
    $graphics.Dispose()
    $visible = New-Object System.Drawing.Rectangle ($frame.Left - $outer.Left), ($frame.Top - $outer.Top),
        ($frame.Right - $frame.Left), ($frame.Bottom - $frame.Top)
    $cropped = $bitmap.Clone($visible, $bitmap.PixelFormat)
    $cropped.Save($file, [System.Drawing.Imaging.ImageFormat]::Png)
    $cropped.Dispose()
    $bitmap.Dispose()
}

function Capture([string]$program, [string]$mode, [string]$file, [int]$delay) {
    $env:PAD2LINK_SCREENSHOT = $mode
    $process = Start-Process -FilePath $program -PassThru
    try {
        for ($i = 0; $i -lt 100 -and $process.MainWindowHandle -eq [IntPtr]::Zero; $i++) {
            Start-Sleep -Milliseconds 100
            $process.Refresh()
        }
        if ($process.MainWindowHandle -eq [IntPtr]::Zero) {
            throw "no window for $mode"
        }
        Start-Sleep -Seconds 3  # the daemon's state, the fonts, the first frames
        for ($left = $delay; $left -gt 0; $left--) {
            Write-Host "  $mode in $left s"
            Start-Sleep -Seconds 1
        }
        Save-Window $process.MainWindowHandle $file
        Write-Host "  $file"
    } finally {
        if (-not $process.HasExited) {
            [Shot]::PostMessage($process.MainWindowHandle, 0x0010, [IntPtr]::Zero, [IntPtr]::Zero) | Out-Null  # WM_CLOSE
            $process.WaitForExit(5000) | Out-Null
        }
        Remove-Item Env:PAD2LINK_SCREENSHOT
    }
}

foreach ($language in $Languages) {
    $folder = Join-Path $Out $language
    New-Item -ItemType Directory -Force -Path $folder | Out-Null
    foreach ($page in $Pages) {
        $file = Join-Path $folder "$page.png"
        if ($page -eq "setup") {
            Capture (Join-Path $Apps "setup\pad2link-setup.exe") "setup:${language}:$Theme" $file 0
        } else {
            Capture (Join-Path $Apps "ui\pad2link-ui.exe") "${page}:${language}:$Theme" $file ($(if ($page -eq "test") { $TestDelay } else { 0 }))
        }
    }
}
