<#
.SYNOPSIS
  Manual hardware test: do your windows come back after the displays switch?

.DESCRIPTION
  Opens a few test windows (on each real monitor, one maximized, one minimized), runs the real DeckDisplay.exe
  against a simulated Steam stream, and compares where every test window was before, DURING (squashed onto the
  virtual display) and after the stream.

  THIS SWITCHES YOUR REAL DISPLAYS OFF FOR ABOUT 10 SECONDS. It needs real monitors, so it is not part of CI.
  The app is started with its own --instance and --data-dir, so it never touches a running copy.
#>
param(
    [string]$Exe = (Join-Path $PSScriptRoot '..\..\build\DeckDisplay.exe'),
    [int]$Port = 27998,
    [int]$HoldSeconds = 8
)
$ErrorActionPreference = 'Stop'
$Exe = (Resolve-Path $Exe).Path
Add-Type -AssemblyName System.Windows.Forms
Add-Type @'
using System; using System.Runtime.InteropServices;
public class WR {
  [StructLayout(LayoutKind.Sequential)] public struct POINT { public int x, y; }
  [StructLayout(LayoutKind.Sequential)] public struct RECT { public int l, t, r, b; }
  [StructLayout(LayoutKind.Sequential)] public struct WINDOWPLACEMENT { public int length, flags, showCmd; public POINT minPos, maxPos; public RECT normal; }
  [DllImport("user32.dll", CharSet = CharSet.Unicode)] public static extern IntPtr FindWindow(string c, string t);
  [DllImport("user32.dll")] public static extern bool GetWindowPlacement(IntPtr h, ref WINDOWPLACEMENT wp);
  [DllImport("user32.dll")] public static extern bool PostMessage(IntPtr h, uint m, IntPtr w, IntPtr l);
  public static string Describe(IntPtr h) {
    WINDOWPLACEMENT wp = new WINDOWPLACEMENT(); wp.length = Marshal.SizeOf(wp);
    if (!GetWindowPlacement(h, ref wp)) return "(gone)";
    return string.Format("cmd={0} {1}x{2} at {3},{4}", wp.showCmd, wp.normal.r - wp.normal.l, wp.normal.b - wp.normal.t, wp.normal.l, wp.normal.t);
  }
}
'@

$screens = [System.Windows.Forms.Screen]::AllScreens
Write-Host "Real monitors: $($screens.Count)"
$prim = [System.Windows.Forms.Screen]::PrimaryScreen.WorkingArea
$other = ($screens | Where-Object { -not $_.Primary } | Select-Object -First 1)
if (-not $other) { $other = $screens[0] }

$work = Join-Path ([IO.Path]::GetTempPath()) ("dd-wr-" + [guid]::NewGuid().ToString('N').Substring(0, 8))
New-Item -ItemType Directory -Path $work | Out-Null
$child = Join-Path $work 'window.ps1'
Set-Content $child @'
param($Title, $X, $Y, $W, $H, $State, $Sticky)
Add-Type -AssemblyName System.Windows.Forms
$f = New-Object System.Windows.Forms.Form
$f.Text = $Title; $f.StartPosition = 'Manual'
$f.Location = New-Object System.Drawing.Point([int]$X, [int]$Y); $f.Size = New-Object System.Drawing.Size([int]$W, [int]$H)
$f.WindowState = [System.Windows.Forms.FormWindowState]$State
if ($Sticky -eq '1') {
    # behaves like Electron/CEF apps (Steam, VS Code...): when the displays change, it repositions ITSELF to fit the main screen
    $fit = [Action]{ $f.Bounds = [System.Drawing.Rectangle]::Intersect($f.Bounds, [System.Windows.Forms.Screen]::PrimaryScreen.WorkingArea) }
    [Microsoft.Win32.SystemEvents]::add_DisplaySettingsChanged([EventHandler]{ param($s, $e) $f.BeginInvoke($fit) | Out-Null })
}
[System.Windows.Forms.Application]::Run($f)
'@

# Some windows are SMALLER than the 1280x800 virtual display (Windows moves them but keeps their size) and some are
# BIGGER (Windows shrinks them to fit, which is the real-world problem this feature exists to fix).
$specs = @(
    @{ Title = 'DD-TEST small on primary';      X = $prim.X + 200;  Y = $prim.Y + 150; W = 900;  H = 600;  State = 'Normal' },
    @{ Title = 'DD-TEST LARGE on primary';      X = $prim.X + 100;  Y = $prim.Y + 60;  W = 2200; H = 1200; State = 'Normal' },
    @{ Title = 'DD-TEST TALL on other monitor'; X = $other.Bounds.X + 20; Y = $other.Bounds.Y + 20; W = 1000; H = 1700; State = 'Normal' },
    @{ Title = 'DD-TEST maximized on primary';  X = $prim.X + 400;  Y = $prim.Y + 300; W = 800;  H = 500;  State = 'Maximized' },
    @{ Title = 'DD-TEST minimized (large)';     X = $prim.X + 500;  Y = $prim.Y + 400; W = 1800; H = 1000; State = 'Minimized' },
    @{ Title = 'DD-TEST self-repositioning (like Steam/VS Code)'; X = $prim.X + 300; Y = $prim.Y + 100; W = 2000; H = 1100; State = 'Normal'; Sticky = '1' }
)
$procs = @()
foreach ($s in $specs) {
    # not -WindowStyle Hidden: that flag makes the child's first window (our test window) invisible
    $procs += Start-Process powershell -PassThru -ArgumentList @('-NoProfile', '-STA', '-ExecutionPolicy', 'Bypass', '-File', "`"$child`"", "`"$($s.Title)`"", $s.X, $s.Y, $s.W, $s.H, $s.State, $(if ($s.Sticky) { $s.Sticky } else { '0' }))
}
Start-Sleep -Seconds 7
# [NullString]::Value, not $null: PowerShell turns $null into "" for string parameters, which would search for a window class named ""
function Snapshot { $h = @{}; foreach ($s in $specs) { $h[$s.Title] = [WR]::Describe([WR]::FindWindow([NullString]::Value, $s.Title)) }; $h }
$before = Snapshot
$missing = @($specs | Where-Object { $before[$_.Title] -eq '(gone)' })
if ($missing.Count) {
    $procs | ForEach-Object { if (-not $_.HasExited) { $_.Kill() } }
    throw ("could not open these test windows: " + (($missing | ForEach-Object { $_.Title }) -join '; '))
}

$stamp = (Get-Date).ToString('yyyy-MM-dd HH:mm:ss')
$fake = Join-Path $work 'streaming_log.txt'
Set-Content $fake "[$stamp][1.0] Client resolution: 1280x800, maximum capture: 1280x800 59.00 FPS" -Encoding ASCII
Set-Content (Join-Path $work 'setup-done.flag') 'x'
$instance = 'wr-' + [guid]::NewGuid().ToString('N').Substring(0, 6)
$app = Start-Process $Exe -PassThru -ArgumentList @('--instance', $instance, '--port', $Port, '--data-dir', "`"$work`"", '--steam-log', "`"$fake`"")
Start-Sleep -Seconds 2

$udp = New-Object System.Net.Sockets.UdpClient([System.Net.Sockets.AddressFamily]::InterNetworkV6)
$udp.Client.DualMode = $true
$udp.Client.Bind((New-Object System.Net.IPEndPoint([System.Net.IPAddress]::IPv6Any, $Port)))
Write-Host "Stream signal ON: your real monitors go dark now..."
$log = Join-Path $work 'log.txt'
$deadline = (Get-Date).AddSeconds(15)
while ((Get-Date) -lt $deadline -and -not (Test-Path $log) -or -not (Select-String -Path $log -Pattern 'switch to virtual display only: ok' -Quiet -ErrorAction SilentlyContinue)) { Start-Sleep -Milliseconds 200; if ((Get-Date) -gt $deadline) { break } }
Start-Sleep -Seconds 2
$during = Snapshot
Start-Sleep -Seconds $HoldSeconds
$udp.Close()
Write-Host "Stream signal OFF: monitors return..."
$deadline = (Get-Date).AddSeconds(25)
while ((Get-Date) -lt $deadline -and -not (Select-String -Path $log -Pattern 'windows: put back' -Quiet -ErrorAction SilentlyContinue)) { Start-Sleep -Milliseconds 300 }
Start-Sleep -Seconds 1
$after = Snapshot

[void][WR]::PostMessage([WR]::FindWindow('DeckDisplayWnd', "DeckDisplay $instance"), 0x0010, [IntPtr]::Zero, [IntPtr]::Zero)
$null = $app.WaitForExit(5000)

Write-Host ("`n{0,-32} {1}" -f 'window', 'placement (normal rectangle)')
$fail = 0
foreach ($s in $specs) {
    $t = $s.Title
    Write-Host ("`n{0}" -f $t)
    Write-Host ("   before : {0}" -f $before[$t])
    Write-Host ("   during : {0}" -f $during[$t])
    Write-Host ("   after  : {0}" -f $after[$t])
    if ($after[$t] -eq $before[$t]) { Write-Host "   -> restored exactly" -ForegroundColor Green } else { Write-Host "   -> NOT restored" -ForegroundColor Red; $fail++ }
}
Write-Host "`n--- app log ---"; Get-Content $log | ForEach-Object { "  $_" }

$procs | ForEach-Object { if (-not $_.HasExited) { $_.Kill() } }
Remove-Item -Recurse -Force $work -ErrorAction SilentlyContinue
if ($fail) { Write-Host "`n$fail window(s) were not restored" -ForegroundColor Red; exit 1 }
Write-Host "`nAll test windows came back exactly." -ForegroundColor Green
