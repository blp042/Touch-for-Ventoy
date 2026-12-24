# update.ps1 (v3d) - replace only S:\EFI\tools\vtoy_picker.efi on the ESP.
# Run from an ELEVATED PowerShell. Needs update_bundle.zip next to this script.
# No bcdedit changes, no reboot. Does not touch \EFI\refind, refind.conf, ventoy.json,
# ventoy_grub.cfg or firmware settings.
#   powershell -ExecutionPolicy Bypass -File .\update.ps1 -WhatIfOnly    (checks only)
#   powershell -ExecutionPolicy Bypass -File .\update.ps1
param([switch]$WhatIfOnly)
$ErrorActionPreference = 'Stop'
Add-Type -Namespace W -Name K -MemberDefinition '[DllImport("kernel32.dll", CharSet=CharSet.Unicode, SetLastError=true)] public static extern uint QueryDosDevice(string d, System.Text.StringBuilder t, int m);'
function DevOf($n) { $sb = New-Object System.Text.StringBuilder 1024; [void][W.K]::QueryDosDevice($n, $sb, 1024); $sb.ToString() }
$script:mountedByUs = $false
function UnmountIfOurs { if ($script:mountedByUs) { mountvol S: /D; 'S: unmounted (it was mounted by this script): ' + (-not (Test-Path 'S:\')); $script:mountedByUs = $false } }
function Fail($m) { Write-Host "STOP: $m" -ForegroundColor Red; UnmountIfOurs; exit 1 }

$p = New-Object Security.Principal.WindowsPrincipal ([Security.Principal.WindowsIdentity]::GetCurrent())
if (-not $p.IsInRole([Security.Principal.WindowsBuiltInRole]::Administrator)) { Fail 'not elevated - start PowerShell with "Run as administrator"' }
$bundle = Join-Path $PSScriptRoot 'update_bundle.zip'
if (-not (Test-Path $bundle)) { Fail "update_bundle.zip not found next to this script ($PSScriptRoot)" }

# ---- {bootmgr} device: accept \Device\HarddiskVolumeN or a drive letter such as S:
$bm = (bcdedit /enum '{bootmgr}' /v) -join [Environment]::NewLine
$bm
$m = [regex]::Match($bm, '(?m)^device\s+partition=(\\Device\\HarddiskVolume\d+|[A-Za-z]:)')
if (-not $m.Success) { Fail 'cannot read {bootmgr} device' }
$bmDev = $m.Groups[1].Value
if ($bmDev -match '^[A-Za-z]:$') { $bmDev = DevOf $bmDev.ToUpper() }
if ($bmDev -notmatch '^\\Device\\HarddiskVolume\d+$') { Fail "cannot resolve {bootmgr} device ($bmDev)" }
$pm = [regex]::Match($bm, '(?m)^path\s+(\S+)'); $bmPath = $pm.Groups[1].Value; "bootmgr path: $bmPath"
if ($bmPath -notmatch '(?i)^\\EFI\\tools\\vtoy_picker\.efi$') { "NOTE: {bootmgr} does not point at \EFI\tools\vtoy_picker.efi (only the picker file is updated either way)" }

# ---- mount S: only if not already mounted
if (Test-Path 'S:\') { 'S: already mounted by ' + (DevOf 'S:') + ' - leaving it as is' }
else { mountvol S: /S; if (-not (Test-Path 'S:\')) { Fail 'mountvol S: /S failed' }; $script:mountedByUs = $true; 'S: mounted by this script' }
$sDev = DevOf 'S:'; "S: = $sDev ; {bootmgr} = $bmDev"
if ($sDev -ne $bmDev) { Fail 'S: is not the ESP that {bootmgr} uses' }
if (-not (Test-Path 'S:\EFI\tools')) { Fail 'missing on ESP: S:\EFI\tools' }

# ---- unpack bundle
$tmp = Join-Path $env:TEMP 'vtoy_update_bundle'; Remove-Item -Recurse -Force $tmp -ErrorAction SilentlyContinue
Expand-Archive $bundle $tmp
$newPicker = Join-Path $tmp 'EFI\tools\vtoy_picker.efi'
if (-not (Test-Path $newPicker)) { Fail "bundle incomplete: $newPicker" }

$dst = 'S:\EFI\tools\vtoy_picker.efi'
$haveOld = Test-Path $dst
'=== current picker on ESP ==='
if ($haveOld) { Get-FileHash $dst | Format-Table -AutoSize Hash, Path | Out-String -Width 220 } else { '(none: vtoy_picker.efi is not on the ESP yet)' }
'=== new picker (bundle) ==='
Get-FileHash $newPicker | Format-Table -AutoSize Hash, Path | Out-String -Width 220
if ($WhatIfOnly) { 'WhatIfOnly: checks passed, nothing changed.'; UnmountIfOurs; exit 0 }

# ---- backup the old picker
$stamp = Get-Date -Format 'yyyyMMdd-HHmmss'
$bk = "C:\BootBackup\picker_update_$stamp"
New-Item -ItemType Directory -Force $bk | Out-Null
if ($haveOld) {
  Copy-Item $dst "$bk\vtoy_picker.efi"
  if (-not (Test-Path "$bk\vtoy_picker.efi")) { Fail "backup failed: $bk\vtoy_picker.efi" }
  if ((Get-FileHash $dst).Hash -ne (Get-FileHash "$bk\vtoy_picker.efi").Hash) { Fail "backup hash mismatch: $bk\vtoy_picker.efi" }
  "backup saved in $bk"
  Get-FileHash "$bk\vtoy_picker.efi" | Format-Table -AutoSize Hash, Path | Out-String -Width 220
} else { "no old picker to back up; backup folder $bk left empty" }

# ---- replace only the picker
Copy-Item $newPicker $dst -Force
$ok = (Get-FileHash $newPicker).Hash -eq (Get-FileHash $dst).Hash
'=== picker on ESP after update ==='
Get-FileHash $dst | Format-Table -AutoSize Hash, Path | Out-String -Width 220
if (-not $ok) { Fail "hash mismatch after copy - restore from $bk" }
'hash matches.'
UnmountIfOurs
if ((Test-Path 'S:\')) { 'S: left mounted (it was already mounted before this script ran)' }
if ($haveOld) { "DONE - no bcdedit changes, not rebooting. Undo: copy $bk\vtoy_picker.efi back to S:\EFI\tools\." }
else { 'DONE - no bcdedit changes, not rebooting.' }
