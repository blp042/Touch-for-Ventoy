# Touch for Ventoy

Touch for Ventoy is a touchscreen UEFI boot picker for [Ventoy](https://www.ventoy.net/).
It is meant for devices such as the Lenovo Yoga Book that have no usable keyboard
before an operating system starts. The picker is a small x86_64 EFI application
(`vtoy_picker.efi`) written in C with gnu-efi.

On those machines the firmware can still report the main touchscreen through
`EFI_ABSOLUTE_POINTER_PROTOCOL`. The picker uses that to choose what Ventoy
should boot, then starts Ventoy.

## Features

- Touch list of Ventoy images (`.iso`, `.wim`, `.img`, `.vhd`, `.vhdx`, `.efi`)
- Touch list of Ventoy F6 menu entries from `\ventoy\ventoy_grub.cfg`
- **Start Windows** button, which launches Windows Boot Manager
- One-time touch calibration, plus rotation if the firmware framebuffer is sideways
- Image scan that honors `VTOY_DEFAULT_SEARCH_ROOT` (and `.ventoyignore` / `VTOY_MAX_SEARCH_LEVEL`)
- v4 auto-boot countdown with a **Cancel** button
- Default star on each entry, and **Remember my last choice**
- Resolution chooser for the modes the firmware reports

Keyboard input still works as a fallback (arrows, Enter, Esc).

## Requirements

- 64-bit UEFI PC with a touchscreen
- Ventoy already installed, with boot images on the stick
- Administrator rights in Windows for install, update, and rollback
- Secure Boot **off**, because `vtoy_picker.efi` is unsigned
- One-time touch calibration on first run

If the Ventoy data partition is exFAT, the firmware usually cannot read it
until a read-only exFAT UEFI driver is loaded. See `docs/README-exfat.txt`.
That driver is a separate GPLv3 program and is not included in this source tree.

## How the choice is handed to Ventoy

The picker works with Ventoy. After you confirm an image or an F6 entry
(or after the auto-boot countdown finishes):

1. It backs up `\ventoy\ventoy.json` to `ventoy.json.pickerbak`.
2. It edits the JSON in place and sets `VTOY_DEFAULT_IMAGE` to the chosen path
   (`/BootImages/foo.iso`) or F6 title (`F6>Windows (internal)`).
3. It also sets `VTOY_MENU_TIMEOUT` to `"0"` and `VTOY_SECONDARY_BOOT_MENU` to
   `"0"` so Ventoy boots that choice immediately, in normal mode.
4. Other keys in `ventoy.json` are left as they are. Invalid JSON is refused
   and left untouched.
5. It chain-loads Ventoy from `\EFI\BOOT\BOOTX64.EFI` on the `VTOYEFI` partition.

**Ventoy as-is** starts Ventoy without changing `ventoy.json`.
**Start Windows** starts `\EFI\Microsoft\Boot\bootmgfw.efi` and does not touch
the Ventoy stick.

On x64 UEFI, Ventoy prefers a `control_uefi` section when that section exists.
The picker edits the section Ventoy will actually use.

If an F6 `ventoy_grub.cfg` contains its own `set default=...` line, that line
can override the picker's F6 choice. Plain menu order is fine.

## Settings file

The picker writes `\EFI\tools\vtoy_picker.cfg` next to itself. It is plain
`key=value` text. A file from an older version still loads; unknown keys are
kept when the picker saves.

```
# vtoy_picker settings (written by the calibration screen)
rotate=0          rotation of the UI: 0/90/180/270
swap=0            touch calibration
invx=0
invy=0
ax=10000
bx=0
ay=10000
by=0
debug=0
zerobtn=1
autoboot=10       countdown seconds, 0 = off (Off/3/5/10/20/30 in the UI)
remember_last=0   1 = the last booted entry is the default
mode_w=1920       saved resolution, 0 = firmware's mode
mode_h=1080
default=/BootImages/rescue.iso   starred default; "@windows" = Start Windows; empty = none
last=F6>Windows (internal)       last booted entry (same format)
```

`default` and `last` hold a `VTOY_DEFAULT_IMAGE` value (`/path/file.iso` or
`F6>Title`), or `@windows`.

## Ventoy menu resolution

The picker's own resolution chooser only affects the picker. Ventoy's menu
resolution is the theme `gfxmode` in `ventoy.json`, for example:

```json
"theme": { "gfxmode": "1920x1080" }
```

Set that to the same resolution if you want Ventoy to match the picker. The
picker never changes `ventoy.json` for this.

## Build

On Debian or Ubuntu:

```bash
sudo apt install build-essential gnu-efi
make CC=gcc
```

That produces `vtoy_picker.efi` in the repository root. GNU make defaults `CC`
to `cc`; use `CC=gcc` when `cc` is Clang, because the Makefile uses GCC EFI
flags. Optional compile-time defaults:

```bash
make CC=gcc CFLAGS_EXTRA='-DROTATE_UI=90 -DTOUCH_DEBUG=1'
```

`make clean` removes object files, `vtoy_picker.so`, and `vtoy_picker.efi`.
`.gitignore` keeps `*.o`, `*.so`, and `*.efi` out of the git tree.

## Install, update, and rollback

The PowerShell helpers live in `scripts/`. Run them from an elevated
PowerShell. They stop on unexpected conditions and do not reboot.

`scripts/recon.ps1` is a read-only diagnostic: Secure Boot, disks, BCD,
Ventoy stick contents, and the EFI system partition.

### Install

`scripts/install.ps1` backs up the BCD, copies rEFInd and the picker onto the
EFI system partition, and points `{bootmgr}` at rEFInd.

It expects `install_bundle.zip` next to the script, with this layout:

```
EFI/refind/          rEFInd files, including refind_x64.efi
EFI/tools/vtoy_picker.efi
EFI/tools/drivers/exfat_x64.efi
```

The default Ventoy stick letter is `J:`. Pass yours if it differs:

```powershell
powershell -ExecutionPolicy Bypass -File .\scripts\install.ps1 -Stick E: -WhatIfOnly
powershell -ExecutionPolicy Bypass -File .\scripts\install.ps1 -Stick E:
```

`-WhatIfOnly` runs the checks and changes nothing. Secure Boot must be off,
the stick must contain `\ventoy\ventoy.json`, and `S:` must be free or already
the `{bootmgr}` ESP. Backups go to `C:\BootBackup`, `<stick>\BootBackup`, and
`S:\EFI\BootBackup`.

Some later setups start the picker directly from Windows Boot Manager
(`\EFI\tools\vtoy_picker.efi`) instead of through rEFInd. The update script
accepts either path.

### Update

`scripts/update.ps1` replaces only `S:\EFI\tools\vtoy_picker.efi`. It expects
`update_bundle.zip` next to the script, containing `EFI\tools\vtoy_picker.efi`.
The previous picker is copied to `C:\BootBackup\picker_update_<timestamp>\`.

```powershell
powershell -ExecutionPolicy Bypass -File .\scripts\update.ps1 -WhatIfOnly
powershell -ExecutionPolicy Bypass -File .\scripts\update.ps1
```

To undo an update, copy the backed-up `vtoy_picker.efi` back to
`S:\EFI\tools\` (`mountvol S: /S` first if needed).

### Rollback

Restore Windows Boot Manager as the default boot path:

```powershell
mountvol S: /S
bcdedit /set '{bootmgr}' path \EFI\Microsoft\Boot\bootmgfw.efi
bcdedit /set '{bootmgr}' description "Windows Boot Manager"
mountvol S: /D
```

Or import the BCD backup written by the installer:

```powershell
bcdedit /import C:\BootBackup\BCD.backup
```

After Windows boots normally you can remove `S:\EFI\refind` and `S:\EFI\tools`
if you no longer want the picker. Keep the BCD backup until you are sure the
machine boots.

If Windows will not start, a Linux live system on the Ventoy stick can copy
the exported BCD back onto the internal ESP and, if needed, add a firmware
entry for `\EFI\Microsoft\Boot\bootmgfw.efi`. The longer recovery notes are in
`docs/DEVELOPER_NOTES.md`.

## Repository layout

| Path | Contents |
|---|---|
| `src/` | C sources and the Terminus 8x16 bitmap font |
| `scripts/` | Windows install, update, and recon helpers |
| `docs/DEVELOPER_NOTES.md` | Detailed original notes, testing, and recovery |
| `docs/README-exfat.txt` | Optional EfiFs exFAT driver notes |
| `Makefile` | gnu-efi build |
| `CHANGELOG.md` | v4 changes |
| `NOTICE` | Third-party credits |
| `LICENSE` | MIT license for this project's own sources |

## License and credits

This project's own source is MIT; see `LICENSE`.

- `src/font8x16.h` is a bitmap subset of Terminus Font, (c) Dimitar Zhekov,
  SIL Open Font License 1.1. The license text is in `licenses/OFL-1.1.txt`.
- The other files under `src/` are original to this project (MIT). `src/exfat.c`
  is a small in-place exFAT rewriter, not a copy of EfiFs or GRUB.
- Building depends on gnu-efi (BSD-style licenses). gnu-efi is not bundled.
- This is a companion to Ventoy (GPL-3.0). Ventoy is not bundled.
- The optional EfiFs `exfat_x64.efi` driver is GPLv3 and is not included here.

See `NOTICE` for the full credit list.
