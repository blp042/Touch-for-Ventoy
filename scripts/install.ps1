# install.ps1 - backup + rEFInd/vtoy_picker install. Run from an ELEVATED PowerShell.
# Stops on any unexpected condition. Does not reboot. Does not touch ventoy.json / ventoy_grub.cfg / firmware settings.
param([string]$Stick = 'J:', [switch]$WhatIfOnly)
$ErrorActionPreference = 'Stop'
Add-Type -Namespace W -Name K -MemberDefinition '[DllImport("kernel32.dll", CharSet=CharSet.Unicode, SetLastError=true)] public static extern uint QueryDosDevice(string d, System.Text.StringBuilder t, int m);'
function DevOf($n) { $sb = New-Object System.Text.StringBuilder 1024; [void][W.K]::QueryDosDevice($n, $sb, 1024); $sb.ToString() }
function Fail($m) { Write-Host "STOP: $m" -ForegroundColor Red; exit 1 }
$p = New-Object Security.Principal.WindowsPrincipal ([Security.Principal.WindowsIdentity]::GetCurrent())
if (-not $p.IsInRole([Security.Principal.WindowsBuiltInRole]::Administrator)) { Fail 'not elevated' }
$sb = $null; try { $sb = Confirm-SecureBootUEFI } catch { Fail ('Secure Boot check failed: ' + $_.Exception.Message) }
"Secure Boot: $sb"; if ($sb) { Fail 'Secure Boot is ON - rEFInd/picker are unsigned' }
if (-not (Test-Path "$Stick\ventoy\ventoy.json")) { Fail "Ventoy stick not at $Stick" }
$bundle = Join-Path $PSScriptRoot 'install_bundle.zip'; if (-not (Test-Path $bundle)) { Fail 'install_bundle.zip missing' }
$bm = (bcdedit /enum '{bootmgr}' /v) -join "`n"
$bm
$m = [regex]::Match($bm, 'device\s+partition=(\\Device\\HarddiskVolume\d+|[A-Za-z]:)')
if (-not $m.Success) { Fail 'cannot read {bootmgr} device' }
$bmDev = $m.Groups[1].Value
if ($bmDev -match '^[A-Za-z]:$') { $bmDev = DevOf $bmDev.ToUpper() }
if ($bmDev -notmatch '^\\Device\\HarddiskVolume\d+$') { Fail "cannot resolve {bootmgr} device ($bmDev)" }
if (Test-Path 'S:\') { if ((DevOf 'S:') -ne $bmDev) { Fail ('S: is in use by ' + (DevOf 'S:')) } } else { mountvol S: /S }
$sDev = DevOf 'S:'; "S: = $sDev ; {bootmgr} = $bmDev"
if ($sDev -ne $bmDev) { mountvol S: /D; Fail 'mountvol /S ESP is not the {bootmgr} ESP' }
if (-not (Test-Path 'S:\EFI\Microsoft\Boot\BCD')) { Fail 'no BCD on S:' }
if (Test-Path 'S:\EFI\refind') { Fail 'S:\EFI\refind already exists' }
$free = ([System.IO.DriveInfo]::new('S:')).AvailableFreeSpace
"ESP free MB: " + [math]::Round($free/1MB,1); if ($free -lt 6MB) { Fail 'ESP has less than 6 MB free' }
if ($WhatIfOnly) { 'WhatIfOnly: checks passed, nothing changed'; exit 0 }
# ---- BACKUP
$stamp = Get-Date -Format 'yyyyMMdd-HHmm'
foreach ($d in @('C:\BootBackup', "$Stick\BootBackup", 'S:\EFI\BootBackup')) { New-Item -ItemType Directory -Force $d | Out-Null
  if (Test-Path "$d\BCD.backup") { $old = "$d\old_$stamp"; New-Item -ItemType Directory -Force $old | Out-Null; Get-ChildItem -Force "$d\BCD.backup*" | Move-Item -Destination $old -Force }
  bcdedit /export "$d\BCD.backup"; if ($LASTEXITCODE) { Fail "export to $d failed" } }
bcdedit /enum all /v > C:\BootBackup\bcdedit_enum_all_v.txt
bcdedit /enum firmware /v > C:\BootBackup\bcdedit_enum_firmware_v.txt
bcdedit /enum all > C:\BootBackup\bcdedit_enum_all.txt
Copy-Item C:\BootBackup\bcdedit_*.txt "$Stick\BootBackup\"
# live BCD hive is locked by Windows; it is already saved above via bcdedit /export
robocopy S:\EFI\Microsoft\Boot C:\BootBackup\ESP_Microsoft_Boot /E /COPY:DAT /XF BCD BCD.LOG BCD.LOG1 BCD.LOG2 /R:0 /W:0 /NP /NFL /NDL; if ($LASTEXITCODE -ge 8) { Fail 'robocopy to C: failed' }
robocopy S:\EFI\Microsoft\Boot "$Stick\BootBackup\ESP_Microsoft_Boot" /E /COPY:DAT /XF BCD BCD.LOG BCD.LOG1 BCD.LOG2 /R:0 /W:0 /NP /NFL /NDL; if ($LASTEXITCODE -ge 8) { Fail 'robocopy to stick failed' }
$global:LASTEXITCODE = 0
"$sDev ($stamp) mountvol S: /S" | Out-File C:\BootBackup\which_esp.txt
Copy-Item C:\BootBackup\which_esp.txt "$Stick\BootBackup\"
foreach ($f in @('C:\BootBackup\BCD.backup', "$Stick\BootBackup\BCD.backup", 'S:\EFI\BootBackup\BCD.backup', 'C:\BootBackup\ESP_Microsoft_Boot\bootmgfw.efi', "$Stick\BootBackup\ESP_Microsoft_Boot\bootmgfw.efi")) {
  if (-not (Test-Path $f)) { Fail "backup missing: $f" }; "{0,10} {1}" -f (Get-Item -Force $f).Length, $f }
# ---- INSTALL FILES
$tmp = Join-Path $env:TEMP 'vtoy_bundle'; Remove-Item -Recurse -Force $tmp -ErrorAction SilentlyContinue
Expand-Archive $bundle $tmp
Copy-Item -Recurse "$tmp\EFI\refind" S:\EFI\refind
New-Item -ItemType Directory -Force S:\EFI\tools | Out-Null
Copy-Item -Recurse -Force "$tmp\EFI\tools\*" S:\EFI\tools\
Get-ChildItem -Recurse S:\EFI\refind\refind_x64.efi, S:\EFI\refind\refind.conf, S:\EFI\refind\drivers_x64, S:\EFI\tools | Select-Object FullName, Length | Format-Table -AutoSize | Out-String -Width 200
Get-FileHash S:\EFI\refind\refind_x64.efi, S:\EFI\tools\vtoy_picker.efi, S:\EFI\tools\drivers\exfat_x64.efi | Format-Table -AutoSize Hash, Path | Out-String -Width 200
# ---- BCD CHANGE
bcdedit /set '{bootmgr}' path \EFI\refind\refind_x64.efi; if ($LASTEXITCODE) { Fail 'bcdedit path failed (files are copied, BCD unchanged)' }
bcdedit /set '{bootmgr}' description "rEFInd Boot Manager"
'=== {bootmgr} after:'; bcdedit /enum '{bootmgr}' /v
'=== firmware after:'; bcdedit /enum firmware
mountvol S: /D
'S: unmounted: ' + (-not (Test-Path 'S:\'))
'DONE - not rebooting.'
