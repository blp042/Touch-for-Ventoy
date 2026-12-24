$ErrorActionPreference = 'Continue'
Add-Type -Namespace W -Name K -MemberDefinition '[DllImport("kernel32.dll", CharSet=CharSet.Unicode, SetLastError=true)] public static extern uint QueryDosDevice(string d, System.Text.StringBuilder t, int m);'
function DevOf($n) { $sb = New-Object System.Text.StringBuilder 1024; [void][W.K]::QueryDosDevice($n, $sb, 1024); $sb.ToString() }
$id = [Security.Principal.WindowsIdentity]::GetCurrent()
$admin = (New-Object Security.Principal.WindowsPrincipal $id).IsInRole([Security.Principal.WindowsBuiltInRole]::Administrator)
"=== USER: " + $id.Name + "  ADMIN(elevated): " + $admin
"=== SECURE BOOT"
try { "Confirm-SecureBootUEFI: " + (Confirm-SecureBootUEFI) } catch { "Confirm-SecureBootUEFI error: " + $_.Exception.Message }
"=== DISKS"
Get-Disk | Format-Table -AutoSize Number,FriendlyName,BusType,PartitionStyle,@{n='SizeGB';e={[math]::Round($_.Size/1GB,1)}} | Out-String -Width 200
"=== PARTITIONS (with NT device names)"
Get-Partition | ForEach-Object {
  $g = ($_.AccessPaths | Where-Object { $_ -like '\\?\Volume*' } | Select-Object -First 1)
  $dev = ''; if ($g) { $dev = DevOf ($g.TrimStart('\','?').TrimEnd('\')) }
  [pscustomobject]@{Disk=$_.DiskNumber;Part=$_.PartitionNumber;Letter=$_.DriveLetter;SizeMB=[math]::Round($_.Size/1MB);GptType=$_.GptType;Dev=$dev;Vol=$g}
} | Format-Table -AutoSize | Out-String -Width 300
"=== VOLUMES"
Get-Volume | Format-Table -AutoSize DriveLetter,FileSystemLabel,FileSystem,@{n='SizeMB';e={[math]::Round($_.Size/1MB)}},@{n='FreeMB';e={[math]::Round($_.SizeRemaining/1MB)}} | Out-String -Width 200
"=== bcdedit /enum {bootmgr} /v"
bcdedit /enum '{bootmgr}' /v
"=== bcdedit /enum firmware"
bcdedit /enum firmware
"=== VENTOY STICK"
foreach ($d in (Get-PSDrive -PSProvider FileSystem)) {
  $j = Join-Path $d.Root 'ventoy\ventoy.json'
  if (Test-Path $j) {
    "Found ventoy dir on " + $d.Root
    "--- ventoy.json:"; Get-Content -Raw $j
    $c = Join-Path $d.Root 'ventoy\ventoy_grub.cfg'
    if (Test-Path $c) { "--- ventoy_grub.cfg set default/timeout lines:"; Select-String -Path $c -Pattern 'set\s+(default|timeout)' | ForEach-Object { "  line " + $_.LineNumber + ": " + $_.Line }
      "--- menuentry titles:"; Select-String -Path $c -Pattern '^\s*menuentry' | ForEach-Object { "  " + $_.Line.Trim() } }
  }
}
"=== ESP via mountvol S: /S"
if (Test-Path 'S:\') { "S: ALREADY IN USE - not mounting"; Get-Item S:\ } else {
  mountvol S: /S
  if (Test-Path 'S:\') {
    "S: device = " + (DevOf 'S:')
    "BCD exists: " + (Test-Path 'S:\EFI\Microsoft\Boot\BCD')
    "bootmgfw exists: " + (Test-Path 'S:\EFI\Microsoft\Boot\bootmgfw.efi')
    "refind already: " + (Test-Path 'S:\EFI\refind')
    Get-ChildItem S:\EFI | Format-Table -AutoSize Name,LastWriteTime | Out-String
    $fs = Get-WmiObject Win32_Volume | Where-Object { $_.DriveLetter -eq 'S:' }
    "S: FS=" + $fs.FileSystem + " Capacity MB=" + [math]::Round($fs.Capacity/1MB) + " Free MB=" + [math]::Round($fs.FreeSpace/1MB)
    "Size of S:\EFI\Microsoft\Boot MB: " + [math]::Round(((Get-ChildItem -Recurse -Force S:\EFI\Microsoft\Boot | Measure-Object Length -Sum).Sum)/1MB,1)
    mountvol S: /D
    "S: unmounted: " + (-not (Test-Path 'S:\'))
  } else { "mountvol S: /S failed" }
}
