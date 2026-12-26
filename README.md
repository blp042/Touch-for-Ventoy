# Touch for Ventoy

Touch for Ventoy is a touchscreen UEFI boot picker for [Ventoy](https://www.ventoy.net/).
It is meant for devices such as the Lenovo Yoga Book that have no usable keyboard
before an operating system starts. The picker is a small x86_64 EFI application
(`vtoy_picker.efi`) written in C with gnu-efi.

On those machines the firmware can still report the main touchscreen through
`EFI_ABSOLUTE_POINTER_PROTOCOL`. The picker uses that to choose what Ventoy
should boot, then starts Ventoy.

## Quick start (no compiling)

1. Open the [latest release](https://github.com/blp042/Touch-for-Ventoy/releases/latest)
   and download `touch-for-ventoy-<tag>.zip`.
2. Unzip it. The zip contains `vtoy_picker.efi` and `install.ps1`, `update.ps1`,
   and `recon.ps1`.
3. In an elevated PowerShell, change to the unzipped folder and run:

```powershell
powershell -ExecutionPolicy Bypass -File .\install.ps1 -WhatIf
powershell -ExecutionPolicy Bypass -File .\install.ps1
```

Every release is built by GitHub Actions from the tagged source. Check the
download with the release `SHA256SUMS.txt` file. Secure Boot must be off,
because the binary is unsigned.

## Features

- Touch list of Ventoy images (`.iso`, `.wim`, `.img`, `.vhd`, `.vhdx`, `.efi`)
- Touch list of Ventoy F6 menu entries from `\ventoy\ventoy_grub.cfg`
- **Start Windows** button, which launches Windows Boot Manager
- One **Settings** screen for auto-boot, remember-last, rotation, resolution,
  calibration, and debug
- Auto-boot timer: Off / 3 / 5 / 10 / 20 / 30 seconds, with a **Cancel** button
- Default star on each entry, and **Remember last boot option**
- **Rotate screen** and a resolution list; the firmware's startup mode is shown
  once as `WxH (native)`
- **Calibrate**, **Debug**, **Undo changes**, **Save**, and **Back**
- Image scan that honors `VTOY_DEFAULT_SEARCH_ROOT` (and `.ventoyignore` /
  `VTOY_MAX_SEARCH_LEVEL`)

On first run the picker asks for a 3-tap calibration, then opens Settings.
Calibration and the other Settings values are written only when you tap **Save**.
**Back** or Esc discards unsaved changes. The debug readout and tap marker appear
only when Debug is on. Selected timer and resolution buttons are green. The
yellow focus ring appears only after keyboard navigation (arrows or Tab) and
hides again on a tap.

Keyboard input still works as a fallback (arrows, Enter, Esc).

## Requirements

- 64-bit UEFI PC with a touchscreen
- Ventoy already installed, with boot images on the stick
- Administrator rights in Windows for install, update, and rollback
- Secure Boot **off**, because `vtoy_picker.efi` is unsigned
- One-time touch calibration on first run, confirmed with **Save**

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
mode_w=1920       saved resolution, 0 = firmware's native mode
mode_h=1080
default=/BootImages/rescue.iso   starred default; "@windows" = Start Windows; empty = none
last=F6>Windows (internal)       last booted entry (same format)
```

`default` and `last` hold a `VTOY_DEFAULT_IMAGE` value (`/path/file.iso` or
`F6>Title`), or `@windows`. Choosing the native resolution stores `mode_w=0`
and `mode_h=0`.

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

### Building on Windows

Use WSL:

```powershell
wsl --install
```

Then inside Ubuntu on WSL:

```bash
sudo apt install build-essential gnu-efi git
git clone https://github.com/blp042/Touch-for-Ventoy.git
cd Touch-for-Ventoy
make CC=gcc
```

The built `vtoy_picker.efi` is reachable from Windows at
`\\wsl$\Ubuntu\home\<user>\Touch-for-Ventoy\vtoy_picker.efi`, or build inside
`/mnt/c/...` if the clone lives on a Windows drive.

### Building from a live USB

Boot a stock Ubuntu live ISO through Ventoy, then:

```bash
sudo apt install build-essential gnu-efi git
git clone https://github.com/blp042/Touch-for-Ventoy.git
cd Touch-for-Ventoy
make CC=gcc
```

Copy the resulting `vtoy_picker.efi` to the Windows install folder, or run
the install scripts after copying them next to the binary.

## Install, update, and rollback

The PowerShell helpers live in `scripts/`. Run them from an elevated
PowerShell. They stop on unexpected conditions and do not reboot.

A release zip already places `vtoy_picker.efi` next to the scripts. If you
built the picker yourself, put `vtoy_picker.efi` next to the script or pass
`-EfiPath`.

`scripts/recon.ps1` is a read-only diagnostic: Secure Boot, disks, BCD,
Ventoy stick contents, and the EFI system partition.

### Install

`scripts/install.ps1` copies the picker to `\EFI\tools\vtoy_picker.efi` on the
EFI system partition. It auto-detects the Ventoy data partition by looking for
a volume with a `ventoy` folder or the Ventoy label. Pass `-VentoyDrive` if
more than one match is found.

By default the installer leaves `{bootmgr}` pointing at Windows Boot Manager
and adds a separate firmware boot entry named **Touch for Ventoy**
(`bcdedit /copy {bootmgr}`). Start that entry from the firmware boot menu.

`-ReplaceBootmgr` is opt-in. It retargets `{bootmgr}` at the picker and prints
a warning, because Windows will no longer start by default until you roll the
change back.

```powershell
powershell -ExecutionPolicy Bypass -File .\scripts\install.ps1 -WhatIf
powershell -ExecutionPolicy Bypass -File .\scripts\install.ps1 -EfiPath .\vtoy_picker.efi
powershell -ExecutionPolicy Bypass -File .\scripts\install.ps1 -VentoyDrive E:
powershell -ExecutionPolicy Bypass -File .\scripts\install.ps1 -ReplaceBootmgr
```

`-WhatIf` (or `-WhatIfOnly`) runs the checks and changes nothing. Secure Boot
must be off. The script mounts the EFI system partition on a free drive letter
and unmounts it when it finishes. Backups go to a timestamped folder under
`%ProgramData%\TouchForVentoy\`. The script prints the exact rollback commands.

### Update

`scripts/update.ps1` replaces only `\EFI\tools\vtoy_picker.efi`. It hash-checks
the source file, backs up any existing picker, copies the new file, and
hash-checks the copy.

```powershell
powershell -ExecutionPolicy Bypass -File .\scripts\update.ps1 -WhatIf
powershell -ExecutionPolicy Bypass -File .\scripts\update.ps1 -EfiPath .\vtoy_picker.efi
```

To undo an update, use the rollback commands printed by the script.

### Rollback

The installer prints the exact commands for that run. In general:

```powershell
bcdedit /import "$env:ProgramData\TouchForVentoy\backup-<timestamp>\BCD.backup"
```

If a firmware entry was added, you can also delete that entry by its GUID:

```powershell
bcdedit /delete "{xxxxxxxx-xxxx-xxxx-xxxx-xxxxxxxxxxxx}"
```

If `-ReplaceBootmgr` was used, restore Windows Boot Manager:

```powershell
bcdedit /set "{bootmgr}" path \EFI\Microsoft\Boot\bootmgfw.efi
bcdedit /set "{bootmgr}" description "Windows Boot Manager"
```

Keep the BCD backup until you are sure the machine boots. After Windows boots
normally you can remove `\EFI\tools\vtoy_picker.efi` if you no longer want the
picker.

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
| `CHANGELOG.md` | v4, v4.1, and v4.2 changes |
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
