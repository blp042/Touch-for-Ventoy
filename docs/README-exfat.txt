exfat_x64.efi - read-only exFAT UEFI driver from EfiFs (https://efi.akeo.ie)

  Project : https://github.com/pbatard/efifs   (release v1.13)
  Download: https://github.com/pbatard/EfiFs/releases/download/v1.13/exfat_x64.efi
  SHA-256 : 3f16a8b72ea81a6e7f9dea0fe92a108cd9b980e29c21f058ddb2f2730027ec81
  License : GNU General Public License v3 (see COPYING.GPLv3.txt). EfiFs is
            built from GRUB 2 file system code; source is at the project URL.

It is distributed here unmodified, as a separate program that vtoy_picker.efi
loads at runtime (LoadImage/StartImage). It is READ-ONLY, which is why the
picker has its own small in-place exFAT writer for ventoy.json (src/exfat.c).

Two ways to use it (either is fine):
  A) \EFI\tools\drivers\exfat_x64.efi  - loaded by vtoy_picker.efi itself, only
     when the Ventoy data partition is not readable yet.
  B) \EFI\refind\drivers_x64\exfat_x64.efi - loaded by rEFInd at startup
     (refind.conf: scan_driver_dirs drivers_x64).
