# install.ps1 - copy Touch for Ventoy onto the EFI system partition.
# Run from an elevated PowerShell. Does not reboot.
# Does not change ventoy.json, ventoy_grub.cfg, or firmware settings unless
# you pass -ReplaceBootmgr.
#
#   powershell -ExecutionPolicy Bypass -File .\scripts\install.ps1 -WhatIf
#   powershell -ExecutionPolicy Bypass -File .\scripts\install.ps1
#   powershell -ExecutionPolicy Bypass -File .\scripts\install.ps1 -EfiPath C:\build\vtoy_picker.efi
#   powershell -ExecutionPolicy Bypass -File .\scripts\install.ps1 -VentoyDrive E:
#   powershell -ExecutionPolicy Bypass -File .\scripts\install.ps1 -ReplaceBootmgr
#
# Default boot behaviour: leave {bootmgr} pointing at Windows Boot Manager and
# add a separate firmware boot entry for the picker (bcdedit /copy {bootmgr}).
# -ReplaceBootmgr is opt-in and retargets {bootmgr} at the picker.

[CmdletBinding(SupportsShouldProcess = $true)]
param(
    [string]$EfiPath,
    [string]$VentoyDrive,
    [switch]$ReplaceBootmgr,
    [Alias('WhatIfOnly')]
    [switch]$DryRun
)

$ErrorActionPreference = 'Stop'
$PickerRelPath = '\EFI\tools\vtoy_picker.efi'
$WinBootPath = '\EFI\Microsoft\Boot\bootmgfw.efi'
$EntryName = 'Touch for Ventoy'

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

function Normalize-DriveLetter([string]$Value) {
    if ([string]::IsNullOrWhiteSpace($Value)) { return $null }
    $v = $Value.Trim().TrimEnd('\')
    if ($v -match '^[A-Za-z]$') { $v = $v + ':' }
    if ($v -notmatch '^[A-Za-z]:$') {
        Write-Stop "VentoyDrive must be a drive letter such as E: (got '$Value')"
    }
    return $v.ToUpperInvariant()
}

function Get-VentoyCandidates {
    $list = @()
    foreach ($vol in Get-Volume) {
        if (-not $vol.DriveLetter) { continue }
        $root = ([string]$vol.DriveLetter) + ':\'
        $hasFolder = Test-Path -LiteralPath (Join-Path $root 'ventoy')
        $label = [string]$vol.FileSystemLabel
        $labelMatch = $label -match '^(?i)ventoy$'
        if ($hasFolder -or $labelMatch) {
            $list += [pscustomobject]@{
                Drive          = (([string]$vol.DriveLetter) + ':').ToUpperInvariant()
                Label          = $label
                HasVentoyFolder = $hasFolder
                HasJson        = Test-Path -LiteralPath (Join-Path $root 'ventoy\ventoy.json')
            }
        }
    }
    return $list
}

function Resolve-VentoyDrive {
    $override = Normalize-DriveLetter $VentoyDrive
    if ($override) {
        $root = $override + '\'
        if (-not (Test-Path -LiteralPath $root)) {
            Write-Stop "VentoyDrive $override is not mounted"
        }
        $hasFolder = Test-Path -LiteralPath (Join-Path $root 'ventoy')
        $label = ''
        try { $label = [string](Get-Volume -DriveLetter $override.Substring(0, 1)).FileSystemLabel } catch { }
        if (-not $hasFolder -and $label -notmatch '^(?i)ventoy$') {
            Write-Stop "VentoyDrive $override has no ventoy folder and is not labelled Ventoy"
        }
        Write-Host "Ventoy data partition (override): $override  label='$label'"
        return $override
    }

    $cands = @(Get-VentoyCandidates)
    if ($cands.Count -eq 0) {
        Write-Stop 'no Ventoy data partition found. Plug in the Ventoy stick, or pass -VentoyDrive E:'
    }
    $withJson = @($cands | Where-Object { $_.HasJson })
    if ($withJson.Count -eq 1) {
        Write-Host ("Ventoy data partition: {0}  label='{1}'" -f $withJson[0].Drive, $withJson[0].Label)
        return $withJson[0].Drive
    }
    if ($cands.Count -eq 1) {
        Write-Host ("Ventoy data partition: {0}  label='{1}'" -f $cands[0].Drive, $cands[0].Label)
        return $cands[0].Drive
    }
    Write-Host 'More than one Ventoy-like volume was found:'
    $cands | ForEach-Object { Write-Host ("  {0}  label='{1}'  ventoy folder={2}  ventoy.json={3}" -f $_.Drive, $_.Label, $_.HasVentoyFolder, $_.HasJson) }
    Write-Stop 'pass -VentoyDrive with the data-partition letter'
}

function Get-BootmgrInfo {
    $text = (bcdedit /enum '{bootmgr}' /v) -join [Environment]::NewLine
    $devMatch = [regex]::Match($text, '(?m)^device\s+partition=(\\Device\\HarddiskVolume\d+|[A-Za-z]:)')
    if (-not $devMatch.Success) { Write-Stop 'cannot read {bootmgr} device' }
    $dev = $devMatch.Groups[1].Value
    if ($dev -match '^[A-Za-z]:$') { $dev = Get-NtDevice $dev }
    if ($dev -notmatch '^\\Device\\HarddiskVolume\d+$') {
        Write-Stop "cannot resolve {bootmgr} device ($dev)"
    }
    $pathMatch = [regex]::Match($text, '(?m)^path\s+(\S+)')
    $path = ''
    if ($pathMatch.Success) { $path = $pathMatch.Groups[1].Value }
    return [pscustomobject]@{ Device = $dev; Path = $path; Text = $text }
}

function Find-PickerFirmwareEntry {
    $fw = (bcdedit /enum firmware /v) -join [Environment]::NewLine
    $blocks = [regex]::Split($fw, '(?:\r?\n){2,}')
    foreach ($block in $blocks) {
        if ($block -notmatch [regex]::Escape($PickerRelPath)) { continue }
        $id = [regex]::Match($block, '(?m)^identifier\s+(\{[0-9a-fA-F-]+\})')
        if ($id.Success) { return $id.Groups[1].Value }
    }
    return $null
}

function Get-CopiedGuid([string]$CopyOutput) {
    $m = [regex]::Match($CopyOutput, '\{[0-9a-fA-F]{8}-[0-9a-fA-F]{4}-[0-9a-fA-F]{4}-[0-9a-fA-F]{4}-[0-9a-fA-F]{12}\}')
    if (-not $m.Success) { Write-Stop "bcdedit /copy did not return a new identifier:`n$CopyOutput" }
    return $m.Value
}

function Dismount-EspIfOurs {
    if ($script:MountedByUs -and $script:EspLetter) {
        mountvol ($script:EspLetter + ':') /D | Out-Null
        $still = Test-Path -LiteralPath ($script:EspLetter + ':\')
        Write-Host ("ESP {0}: unmounted: {1}" -f $script:EspLetter, (-not $still))
        $script:MountedByUs = $false
    }
}

# ---- elevation and inputs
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
Write-Host "Source picker: $EfiPath"
Write-Host "SHA256: $srcHash"

$secure = $null
try { $secure = Confirm-SecureBootUEFI } catch { Write-Stop ('Secure Boot check failed: ' + $_.Exception.Message) }
Write-Host "Secure Boot: $secure"
if ($secure) { Write-Stop 'Secure Boot is ON. vtoy_picker.efi is unsigned, so Secure Boot must be off' }

$ventoy = Resolve-VentoyDrive
$bootmgr = Get-BootmgrInfo
Write-Host ("{bootmgr} device: {0}" -f $bootmgr.Device)
Write-Host ("{bootmgr} path:   {0}" -f $bootmgr.Path)

if ($ReplaceBootmgr) {
    Write-Host ''
    Write-Host 'WARNING: -ReplaceBootmgr retargets {bootmgr} at \EFI\tools\vtoy_picker.efi.' -ForegroundColor Yellow
    Write-Host 'Windows will no longer start by default until you roll that change back.' -ForegroundColor Yellow
    Write-Host 'The picker has a Start Windows button, but a failed picker can leave the' -ForegroundColor Yellow
    Write-Host 'machine without the usual Windows boot path until you use the firmware boot' -ForegroundColor Yellow
    Write-Host 'menu or recovery media.' -ForegroundColor Yellow
    Write-Host ''
}

$dry = Test-IsDryRun
$backupDir = $null
$newEntry = $null
$existingEntry = $null

try {
    $script:EspLetter = Get-FreeDriveLetter
    $espRoot = $script:EspLetter + ':\'
    Write-Host ("Mounting EFI system partition as {0}:" -f $script:EspLetter)
    mountvol ($script:EspLetter + ':') /S
    $script:MountedByUs = $true
    if (-not (Test-Path -LiteralPath $espRoot)) { Write-Stop 'mountvol /S failed' }

    $espDev = Get-NtDevice ($script:EspLetter + ':')
    Write-Host ("ESP device: {0}" -f $espDev)
    if ($espDev -ne $bootmgr.Device) {
        Write-Stop 'mounted ESP is not the partition used by {bootmgr}'
    }
    if (-not (Test-Path -LiteralPath (Join-Path $espRoot 'EFI\Microsoft\Boot\BCD'))) {
        Write-Stop 'no BCD on the mounted EFI system partition'
    }

    $dest = Join-Path $espRoot 'EFI\tools\vtoy_picker.efi'
    $haveOld = Test-Path -LiteralPath $dest
    if ($haveOld) {
        Write-Host 'Existing picker on ESP:'
        Get-FileHash -LiteralPath $dest -Algorithm SHA256 | Format-Table -AutoSize Hash, Path | Out-String -Width 200 | Write-Host
    } else {
        Write-Host 'No picker is installed on the ESP yet.'
    }

    $existingEntry = Find-PickerFirmwareEntry
    if ($existingEntry) {
        Write-Host "Existing firmware entry for the picker: $existingEntry"
    }

    if ($dry) {
        Write-Host ''
        Write-Host 'Dry run: no files, BCD entries, or firmware entries will be changed.'
        Write-Host "Would copy $EfiPath to $($script:EspLetter):\EFI\tools\vtoy_picker.efi"
        Write-Host 'Would export the BCD and back up any existing picker to a timestamped folder under ProgramData\TouchForVentoy\'
        if ($ReplaceBootmgr) {
            Write-Host 'Would set {bootmgr} path to \EFI\tools\vtoy_picker.efi'
        } elseif (-not $existingEntry) {
            Write-Host 'Would add a firmware boot entry with: bcdedit /copy {bootmgr} /d "Touch for Ventoy"'
            Write-Host 'Would set that entry path to \EFI\tools\vtoy_picker.efi and add it to {fwbootmgr} displayorder'
        } else {
            Write-Host "Would reuse existing firmware entry $existingEntry"
        }
        Write-Host 'Dry run complete.'
        return
    }

    $stamp = Get-Date -Format 'yyyyMMdd-HHmmss'
    $backupDir = Join-Path $env:ProgramData ("TouchForVentoy\backup-$stamp")
    New-Item -ItemType Directory -Force -Path $backupDir | Out-Null
    Write-Host "Backup folder: $backupDir"

    bcdedit /export (Join-Path $backupDir 'BCD.backup')
    if ($LASTEXITCODE) { Write-Stop "bcdedit /export failed" }
    bcdedit /enum '{bootmgr}' /v | Out-File -FilePath (Join-Path $backupDir 'bootmgr.txt') -Encoding ascii
    bcdedit /enum firmware /v | Out-File -FilePath (Join-Path $backupDir 'firmware.txt') -Encoding ascii
    bcdedit /enum all /v | Out-File -FilePath (Join-Path $backupDir 'bcd-all.txt') -Encoding ascii

    if ($haveOld) {
        Copy-Item -LiteralPath $dest -Destination (Join-Path $backupDir 'vtoy_picker.efi') -Force
        $bakHash = (Get-FileHash -LiteralPath (Join-Path $backupDir 'vtoy_picker.efi') -Algorithm SHA256).Hash
        $oldHash = (Get-FileHash -LiteralPath $dest -Algorithm SHA256).Hash
        if ($bakHash -ne $oldHash) { Write-Stop 'backup of the existing picker failed hash check' }
    }

    New-Item -ItemType Directory -Force -Path (Join-Path $espRoot 'EFI\tools') | Out-Null
    Copy-Item -LiteralPath $EfiPath -Destination $dest -Force
    $dstHash = (Get-FileHash -LiteralPath $dest -Algorithm SHA256).Hash
    if ($dstHash -ne $srcHash) { Write-Stop "hash mismatch after copy. Restore from $backupDir" }
    Write-Host "Installed picker SHA256: $dstHash"

    if ($ReplaceBootmgr) {
        bcdedit /set '{bootmgr}' path $PickerRelPath
        if ($LASTEXITCODE) { Write-Stop 'bcdedit /set {bootmgr} path failed. Files are copied; BCD path was not changed' }
        bcdedit /set '{bootmgr}' description $EntryName
        if ($LASTEXITCODE) { Write-Stop 'bcdedit /set {bootmgr} description failed' }
        Write-Host '{bootmgr} now points at the picker.'
    } else {
        if ($existingEntry) {
            $newEntry = $existingEntry
            Write-Host "Reusing firmware entry $newEntry"
        } else {
            $copyOut = (bcdedit /copy '{bootmgr}' /d $EntryName) -join [Environment]::NewLine
            Write-Host $copyOut
            if ($LASTEXITCODE) { Write-Stop 'bcdedit /copy {bootmgr} failed. The picker file is installed; no firmware entry was added' }
            $newEntry = Get-CopiedGuid $copyOut
            bcdedit /set $newEntry path $PickerRelPath
            if ($LASTEXITCODE) { Write-Stop "bcdedit /set $newEntry path failed" }
            bcdedit /set $newEntry description $EntryName
            bcdedit /set '{fwbootmgr}' displayorder $newEntry /addlast
            if ($LASTEXITCODE) {
                Write-Host "NOTE: could not add $newEntry to {fwbootmgr} displayorder. Use the firmware boot menu or add it yourself." -ForegroundColor Yellow
            }
            Write-Host "Firmware boot entry: $newEntry"
        }
        Write-Host '{bootmgr} was left pointing at Windows Boot Manager.'
    }

    Write-Host ''
    Write-Host 'Rollback commands (elevated PowerShell):'
    Write-Host ("  bcdedit /import `"{0}`"" -f (Join-Path $backupDir 'BCD.backup'))
    if ($ReplaceBootmgr) {
        Write-Host "  bcdedit /set '{bootmgr}' path $WinBootPath"
        Write-Host "  bcdedit /set '{bootmgr}' description `"Windows Boot Manager`""
    } elseif ($newEntry -and -not $existingEntry) {
        Write-Host ("  bcdedit /delete {0}" -f $newEntry)
    }
    $espLetterForRollback = $script:EspLetter
    Write-Host ("  mountvol {0}: /S" -f $espLetterForRollback)
    if ($haveOld) {
        Write-Host ("  copy /Y `"{0}`" {1}:\EFI\tools\vtoy_picker.efi" -f (Join-Path $backupDir 'vtoy_picker.efi'), $espLetterForRollback)
    } else {
        Write-Host ("  del {0}:\EFI\tools\vtoy_picker.efi" -f $espLetterForRollback)
    }
    Write-Host ("  mountvol {0}: /D" -f $espLetterForRollback)
    Write-Host ''
    Write-Host 'DONE - not rebooting.'
    if (-not $ReplaceBootmgr) {
        Write-Host 'Start the picker from the firmware boot menu entry "Touch for Ventoy".'
    }
}
finally {
    Dismount-EspIfOurs
}
