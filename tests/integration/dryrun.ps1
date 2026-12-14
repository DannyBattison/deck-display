<#
.SYNOPSIS
  End-to-end test of DeckDisplay in --dry-run mode, with a simulated Steam stream.

.DESCRIPTION
  Starts the real exe with --dry-run on a private UDP port and a private data folder, then:
    1. checks it starts and writes its log,
    2. opens a UDP socket on that port (what Steam does when a stream begins) and checks the app notices,
    3. checks it reads the client resolution from a fake Steam log,
    4. closes the socket and checks the app notices the stream ended,
    5. asks the app to quit and checks it exits cleanly.
  Dry-run mode never changes any display, so this is safe to run anywhere (including CI).

.PARAMETER Exe
  Path to DeckDisplay.exe (default: build\DeckDisplay.exe next to the repo root).
#>
param(
    [string]$Exe = (Join-Path $PSScriptRoot '..\..\build\DeckDisplay.exe'),
    [int]$Port = 27999
)

$ErrorActionPreference = 'Stop'
$Exe = (Resolve-Path $Exe).Path
$work = Join-Path ([IO.Path]::GetTempPath()) ("deckdisplay-it-" + [guid]::NewGuid().ToString('N').Substring(0, 8))
New-Item -ItemType Directory -Path $work | Out-Null
$log = Join-Path $work 'log.txt'
$steamLog = Join-Path $work 'streaming_log.txt'
$failures = New-Object System.Collections.Generic.List[string]

function Check([bool]$ok, [string]$what) {
    if ($ok) { Write-Host "  ok    $what" } else { Write-Host "  FAIL  $what"; $failures.Add($what) }
}

function Wait-ForLog([string]$pattern, [int]$seconds = 10) {
    $deadline = (Get-Date).AddSeconds($seconds)
    while ((Get-Date) -lt $deadline) {
        if ((Test-Path $log) -and (Select-String -Path $log -Pattern $pattern -Quiet)) { return $true }
        Start-Sleep -Milliseconds 100
    }
    return $false
}

function Layout-Signature {
    Add-Type -AssemblyName System.Windows.Forms
    ([System.Windows.Forms.Screen]::AllScreens | ForEach-Object { "$($_.DeviceName):$($_.Bounds)" }) -join '|'
}

Write-Host "DeckDisplay dry-run integration test"
Write-Host "  exe:  $Exe"
Write-Host "  work: $work"

$before = Layout-Signature
$proc = $null
$udp = $null
try {
    # a fake Steam log whose newest "Client resolution" line is stamped "now"
    $stamp = (Get-Date).ToString('yyyy-MM-dd HH:mm:ss')
    @(
        '[2026-01-01 00:00:00][1.0] Client resolution: 1920x1080, maximum capture: 1920x1080 60.00 FPS',
        "[$stamp][2.0] Client resolution: 1280x800, maximum capture: 1280x800 59.00 FPS"
    ) | Set-Content -Path $steamLog -Encoding ASCII

    $instance = 'it-' + [guid]::NewGuid().ToString('N').Substring(0, 8)     # own lock + window title: never touches a real running copy
    $proc = Start-Process -FilePath $Exe -ArgumentList @('--dry-run', '--instance', $instance, '--port', $Port, '--data-dir', "`"$work`"", '--steam-log', "`"$steamLog`"") -PassThru
    Check (Wait-ForLog 'started .*\(dry run\)') 'starts and logs "started (dry run)"'
    Check (-not $proc.HasExited) 'keeps running'

    # Steam opens this UDP port (IPv6 dual-mode) for the length of a stream
    $udp = New-Object System.Net.Sockets.UdpClient([System.Net.Sockets.AddressFamily]::InterNetworkV6)
    $udp.Client.DualMode = $true
    $udp.Client.Bind((New-Object System.Net.IPEndPoint([System.Net.IPAddress]::IPv6Any, $Port)))
    Check (Wait-ForLog "stream signal: UDP $Port opened") 'notices the stream signal appearing'
    Check (Wait-ForLog 'virtual display .* -> mode|virtual display driver not installed' 5) 'picks a virtual display mode (or reports the driver missing)'
    Check (Wait-ForLog '\[dry run\] Steam log reports client resolution 1280x800') 'reads the newest client resolution from the Steam log (not the old 1920x1080 line)'
    Check (Wait-ForLog '\[dry run\] would remember \d+ window positions') 'counts the windows it would remember, without moving any'
    Check (Wait-ForLog '\[dry run\] would snapshot layout') 'says what it would do, without doing it'

    $udp.Close(); $udp = $null
    Check (Wait-ForLog "stream signal: UDP $Port closed" 10) 'notices the stream ending (after its debounce)'
    Check (Wait-ForLog '\[dry run\] would restore the saved layout') 'says it would restore the layout'

    Check ((Layout-Signature) -eq $before) 'did not change any display (dry run)'

    # a second stream must work too
    $udp = New-Object System.Net.Sockets.UdpClient([System.Net.Sockets.AddressFamily]::InterNetworkV6)
    $udp.Client.DualMode = $true
    $udp.Client.Bind((New-Object System.Net.IPEndPoint([System.Net.IPAddress]::IPv6Any, $Port)))
    Start-Sleep -Seconds 2
    $opened = @(Select-String -Path $log -Pattern "stream signal: UDP $Port opened").Count
    Check ($opened -ge 2) 'handles a second stream after the first'
    $udp.Close(); $udp = $null

    # a second instance must refuse to start (single instance)
    $second = Start-Process -FilePath $Exe -ArgumentList @('--dry-run', '--instance', $instance, '--port', $Port, '--data-dir', "`"$work`"") -PassThru
    $null = $second.WaitForExit(5000)
    Check $second.HasExited 'a second copy exits straight away (single instance)'

    # ask the window to close, as the tray "Exit" item does
    Add-Type @'
using System; using System.Runtime.InteropServices;
public class DDWin { [DllImport("user32.dll", CharSet = CharSet.Unicode)] public static extern IntPtr FindWindow(string cls, string title);
  [DllImport("user32.dll")] public static extern bool PostMessage(IntPtr h, uint msg, IntPtr w, IntPtr l); }
'@
    $hwnd = [DDWin]::FindWindow('DeckDisplayWnd', "DeckDisplay $instance")
    Check ($hwnd -ne [IntPtr]::Zero) 'has its hidden tray window'
    [void][DDWin]::PostMessage($hwnd, 0x0010, [IntPtr]::Zero, [IntPtr]::Zero)   # WM_CLOSE
    Check ($proc.WaitForExit(5000)) 'exits when asked to close'
    Check (Wait-ForLog '---- exited ----' 3) 'logs a clean exit'
}
finally {
    if ($udp) { $udp.Close() }
    if ($proc -and -not $proc.HasExited) { $proc.Kill() }
    if (Test-Path $log) { Write-Host "`n--- app log ---"; Get-Content $log | ForEach-Object { "  $_" } }
    Remove-Item -Recurse -Force $work -ErrorAction SilentlyContinue
}

if ($failures.Count -gt 0) { Write-Host "`n$($failures.Count) check(s) failed"; exit 1 }
Write-Host "`nall integration checks passed"
