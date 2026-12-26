# update.ps1 - replace \EFI\tools\vtoy_picker.efi on the EFI system partition.
# Run from an elevated PowerShell. No BCD changes, no reboot.
#
#   powershell -ExecutionPolicy Bypass -File .\scripts\update.ps1 -WhatIf
#   powershell -ExecutionPolicy Bypass -File .\scripts\update.ps1
#   powershell -ExecutionPolicy Bypass -File .\scripts\update.ps1 -EfiPath C:\build\vtoy_picker.efi
#
# The new picker is taken from -EfiPath, or from vtoy_picker.efi next to this script.

[CmdletBinding(SupportsShouldProcess = $true)]
param(
    [string]$EfiPath,
    [Alias('WhatIfOnly')]
    [switch]$DryRun
)

$ErrorActionPreference = 'Stop'
$script:EspLetter = $null
$script:MountedByUs = $false

function Write-Stop([string]$Message) {
    Write-Host "STOP: $Message" -ForegroundColor Red
    exit 1
}

function Test-IsDryRun {
    return [bool]($DryRun -or $WhatIfPreference)
}

function Get-NtDevice([string]$Letter) {
    $name = $Letter.TrimEnd('\')
    if ($name -notmatch ':$') { $name = $name + ':' }
    $sb = New-Object System.Text.StringBuilder 1024
    $n = [TouchVentoy.Native]::QueryDosDevice($name, $sb, $sb.Capacity)
    if ($n -eq 0) { return $null }
    return $sb.ToString()
}

function Get-FreeDriveLetter {
    $used = @{}
    foreach ($d in Get-PSDrive -PSProvider FileSystem) {
        $used[$d.Name.ToUpperInvariant()] = $true
    }
    foreach ($code in 90..68) {
        $letter = [string][char]$code
        if (-not $used.ContainsKey($letter) -and -not (Test-Path -LiteralPath ($letter + ':\'))) {
            return $letter
        }
    }
    Write-Stop 'no free drive letter is available to mount the EFI system partition'
}

function Dismount-EspIfOurs {
    if ($script:MountedByUs -and $script:EspLetter) {
        mountvol ($script:EspLetter + ':') /D | Out-Null
        $still = Test-Path -LiteralPath ($script:EspLetter + ':\')
        Write-Host ("ESP {0}: unmounted: {1}" -f $script:EspLetter, (-not $still))
        $script:MountedByUs = $false
    }
}

$principal = New-Object Security.Principal.WindowsPrincipal ([Security.Principal.WindowsIdentity]::GetCurrent())
if (-not $principal.IsInRole([Security.Principal.WindowsBuiltInRole]::Administrator)) {
    Write-Stop 'not elevated - start PowerShell with Run as administrator'
}

Add-Type -Namespace TouchVentoy -Name Native -MemberDefinition @'
[DllImport("kernel32.dll", CharSet=CharSet.Unicode, SetLastError=true)]
public static extern uint QueryDosDevice(string lpDeviceName, System.Text.StringBuilder lpTargetPath, int ucchMax);
'@

if (-not $EfiPath) {
    $EfiPath = Join-Path $PSScriptRoot 'vtoy_picker.efi'
}
if (-not (Test-Path -LiteralPath $EfiPath)) {
    Write-Stop "vtoy_picker.efi not found at '$EfiPath'. Put it next to this script or pass -EfiPath"
}
$EfiPath = (Resolve-Path -LiteralPath $EfiPath).Path
$srcHash = (Get-FileHash -LiteralPath $EfiPath -Algorithm SHA256).Hash
Write-Host "New picker: $EfiPath"
Write-Host "SHA256: $srcHash"

$bm = (bcdedit /enum '{bootmgr}' /v) -join [Environment]::NewLine
$devMatch = [regex]::Match($bm, '(?m)^device\s+partition=(\\Device\\HarddiskVolume\d+|[A-Za-z]:)')
if (-not $devMatch.Success) { Write-Stop 'cannot read {bootmgr} device' }
$bmDev = $devMatch.Groups[1].Value
if ($bmDev -match '^[A-Za-z]:$') { $bmDev = Get-NtDevice $bmDev }
if ($bmDev -notmatch '^\\Device\\HarddiskVolume\d+$') { Write-Stop "cannot resolve {bootmgr} device ($bmDev)" }
$pathMatch = [regex]::Match($bm, '(?m)^path\s+(\S+)')
if ($pathMatch.Success) { Write-Host ("{bootmgr} path: {0}" -f $pathMatch.Groups[1].Value) }

$dry = Test-IsDryRun

try {
    $script:EspLetter = Get-FreeDriveLetter
    $espRoot = $script:EspLetter + ':\'
    Write-Host ("Mounting EFI system partition as {0}:" -f $script:EspLetter)
    mountvol ($script:EspLetter + ':') /S
    $script:MountedByUs = $true
    if (-not (Test-Path -LiteralPath $espRoot)) { Write-Stop 'mountvol /S failed' }

    $espDev = Get-NtDevice ($script:EspLetter + ':')
    Write-Host ("ESP device: {0} ; {bootmgr}: {1}" -f $espDev, $bmDev)
    if ($espDev -ne $bmDev) { Write-Stop 'mounted ESP is not the partition used by {bootmgr}' }

    $tools = Join-Path $espRoot 'EFI\tools'
    $dest = Join-Path $tools 'vtoy_picker.efi'
    $haveOld = Test-Path -LiteralPath $dest
    Write-Host '=== current picker on ESP ==='
    if ($haveOld) {
        Get-FileHash -LiteralPath $dest -Algorithm SHA256 | Format-Table -AutoSize Hash, Path | Out-String -Width 220 | Write-Host
    } else {
        Write-Host '(none: vtoy_picker.efi is not on the ESP yet)'
    }
    Write-Host '=== new picker ==='
    Get-FileHash -LiteralPath $EfiPath -Algorithm SHA256 | Format-Table -AutoSize Hash, Path | Out-String -Width 220 | Write-Host

    if ($dry) {
        Write-Host 'Dry run: nothing will be copied.'
        Write-Host "Would copy $EfiPath to $($script:EspLetter):\EFI\tools\vtoy_picker.efi"
        return
    }

    $stamp = Get-Date -Format 'yyyyMMdd-HHmmss'
    $backupDir = Join-Path $env:ProgramData ("TouchForVentoy\picker_update-$stamp")
    New-Item -ItemType Directory -Force -Path $backupDir | Out-Null
    if ($haveOld) {
        Copy-Item -LiteralPath $dest -Destination (Join-Path $backupDir 'vtoy_picker.efi') -Force
        $bakHash = (Get-FileHash -LiteralPath (Join-Path $backupDir 'vtoy_picker.efi') -Algorithm SHA256).Hash
        $oldHash = (Get-FileHash -LiteralPath $dest -Algorithm SHA256).Hash
        if ($bakHash -ne $oldHash) { Write-Stop "backup hash mismatch: $backupDir\vtoy_picker.efi" }
        Write-Host "Backup saved in $backupDir"
    } else {
        Write-Host "No old picker to back up; backup folder $backupDir left without a picker file"
    }

    New-Item -ItemType Directory -Force -Path $tools | Out-Null
    Copy-Item -LiteralPath $EfiPath -Destination $dest -Force
    $dstHash = (Get-FileHash -LiteralPath $dest -Algorithm SHA256).Hash
    Write-Host '=== picker on ESP after update ==='
    Write-Host $dstHash
    if ($dstHash -ne $srcHash) { Write-Stop "hash mismatch after copy - restore from $backupDir" }
    Write-Host 'Hash matches.'
    Write-Host ''
    Write-Host 'Rollback commands (elevated PowerShell):'
    $letter = $script:EspLetter
    Write-Host ("  mountvol {0}: /S" -f $letter)
    if ($haveOld) {
        Write-Host ("  copy /Y `"{0}`" {1}:\EFI\tools\vtoy_picker.efi" -f (Join-Path $backupDir 'vtoy_picker.efi'), $letter)
    } else {
        Write-Host ("  del {0}:\EFI\tools\vtoy_picker.efi" -f $letter)
    }
    Write-Host ("  mountvol {0}: /D" -f $letter)
    Write-Host 'DONE - no BCD changes, not rebooting.'
}
finally {
    Dismount-EspIfOurs
}
