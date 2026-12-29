# Touch for Ventoy

## Why I made this

This program grew out of my interest in Ventoy and my wish to get it running on my Lenovo Yoga Book, specifically the Windows model, the YB1-X91F. I love how portable it is, and I love its touchscreen, Halo keyboard and built-in Wacom tablet.

Ventoy lets me choose from several ISOs to boot, which makes it easy to try other operating systems. However, Ventoy works with neither the Halo keyboard nor the touchscreen, so I needed a front end that would let me pick the ISO or WIM file I wanted by touch.

I noticed that the Windows "Metro" boot menu accepted touch input, and that rEFInd partly worked. Still, I really like how easy Ventoy is to use, and I figured there had to be a way to give it a touch interface, ideally without modifying Ventoy itself. That's how this project was born.

I didn't know how to go about it, so I enlisted the help of AI, namely Grok Bot. At first I just wanted to know whether it was feasible. From there we moved on to a prototype, and then to what you see here.

I'm pleased to finally put it on GitHub for everyone to use as is, or to modify as they see fit. I use it in its current state on my Yoga Book, and I hope you find it useful on any touchscreen device you have.

Touch for Ventoy is a touchscreen UEFI boot picker for [Ventoy](https://www.ventoy.net/).
It is meant for devices such as the Lenovo Yoga Book that have no usable keyboard
before an operating system starts. The picker is a small x86_64 EFI application
(`vtoy_picker.efi`) written in C with gnu-efi.

On those machines the firmware can still report the main touchscreen through
`EFI_ABSOLUTE_POINTER_PROTOCOL`. The picker uses that to choose what Ventoy
should boot, then starts Ventoy.

## Support

Touch for Ventoy is shared as-is, as a gift to the community. I'm not able to offer support or take feature requests, but you're welcome to fork it and adapt it. If you'd like to share how it worked on your device or help others, use [Discussions](https://github.com/blp042/Touch-for-Ventoy/discussions).

## Before you install

Touch for Ventoy changes how your PC starts up, so before installing, have a bootable USB drive ready (for example, a Windows installation or recovery drive) in case something goes wrong. If it does, see [Rollback](#rollback).

Install Ventoy first and make sure it boots normally. Then install Touch for Ventoy and you'll have a touch-enabled boot menu for Ventoy.

## Screenshots

<img src="docs/images/yogabook_tap.jpg" alt="Touch for Ventoy v1.0.0 running on a Lenovo Yoga Book, with a finger tapping the Windows entry." width="600">

*Touch for Ventoy running on a Lenovo Yoga Book. The highlighted row was added for illustration, because the real highlight only shows while the finger is down.*

<img src="docs/images/yogabook_settings.jpg" alt="The Settings screen of Touch for Ventoy on a Lenovo Yoga Book." width="600">

*The Settings screen on the same Yoga Book.*

*Screenshots captured in a virtual machine at 1920x1200:*

[![Main screen of Touch for Ventoy v1.0.0 at 1920x1200, listing Ventoy images and F6 entries, with the starred default, the "Boot in 28 s" countdown and CANCEL, and the bottom row Settings, Firmware setup, UEFI shell, Restart, Power off](docs/images/main_1280.png)](docs/images/main.png)

*Main screen: the list of Ventoy images and F6 entries, the starred default with the auto-boot countdown, and the bottom row.*

[![Settings screen of Touch for Ventoy v1.0.0 at 1920x1200, with Remember last boot option, Rotate screen, Verify boot, Calibrate, Debug, the auto-boot countdown, Text size, the resolution list, Undo changes, Save and Back](docs/images/settings_1280.png)](docs/images/settings.png)

*Settings: remember last boot option, rotation, Verify boot, auto-boot countdown, text size and resolution.*

[!["Set as default and boot?" confirmation screen of Touch for Ventoy v1.0.0 at 1920x1200, with the "Don't ask again" checkbox and the "Yes, boot it" and Cancel buttons](docs/images/confirm_1280.png)](docs/images/confirm.png)

*Confirmation screen shown before booting a picked entry, with the "Don't ask again" checkbox.*

## Quick start (no compiling)

1. Open the [latest release](https://github.com/blp042/Touch-for-Ventoy/releases/latest)
   and download `touch-for-ventoy-<tag>.zip`.
2. Unzip it. The zip contains `vtoy_picker.efi` and `install.ps1`, `update.ps1`,
   and `recon.ps1`, plus `EFI\tools\Shell.efi` (the UEFI shell) and its
   license `Shell.efi.LICENSE.txt`.
3. In an elevated PowerShell, change to the unzipped folder and run:

```powershell
powershell -ExecutionPolicy Bypass -File .\install.ps1 -WhatIf
powershell -ExecutionPolicy Bypass -File .\install.ps1
```

The install and update scripts copy only `vtoy_picker.efi`. To get the
**UEFI shell** button, also copy `EFI\tools\Shell.efi` from the zip to
`\EFI\tools\Shell.efi` on the EFI system partition. Without it the button is
simply hidden.

Every release is built by GitHub Actions from the tagged source. Check the
download with the release `SHA256SUMS.txt` file. Secure Boot must be off,
because the binary is unsigned.

## Features

- Touch list of Ventoy images (`.iso`, `.wim`, `.img`, `.vhd`, `.vhdx`, `.efi`)
- Touch list of Ventoy F6 menu entries from `\ventoy\ventoy_grub.cfg`
- Only the images and F6 entries found on the Ventoy stick are listed (the
  **Start Windows** button was removed in v1.0.0)
- **Rescan for Ventoy** when the stick was not found at startup
- Version label beside the title, currently `v1.0.1`
- One **Settings** screen for auto-boot, remember-last, rotation, text size,
  resolution, verify boot, calibration, and debug
- Auto-boot timer: Off / 3 / 5 / 10 / 20 / 30 seconds. The hint says
  **any tap or key cancels**. The countdown runs at most once per boot, and
  it is skipped if the Ventoy stick was missing at startup
- Default star on each entry, and **Remember last boot option**
- **Rotate screen** and a resolution list; the firmware's startup mode is shown
  once as `WxH (native)`
- **Verify boot**, **Calibrate**, **Debug**, **Undo changes**, **Save**, and
  **Back**. **Save** writes the settings and returns to the main screen
- **Firmware setup** and **UEFI shell** buttons on the bottom row, between
  **Settings** and **Restart**. Each is shown only when it can work
- Image scan that honors `VTOY_DEFAULT_SEARCH_ROOT` (and `.ventoyignore` /
  `VTOY_MAX_SEARCH_LEVEL`)

On first run the picker asks for a 3-tap calibration, then opens Settings.
Calibration and the other Settings values are written only when you tap **Save**.
**Back** or Esc discards unsaved changes. The debug readout and tap marker appear
only when Debug is on. With Debug on, key events are also written to
`vtoy_picker_keys.log` next to the picker. Selected timer and resolution buttons
are green. The yellow focus ring appears only after keyboard navigation (arrows
or Tab) and hides again on a tap.

Keyboard input still works as a fallback (arrows, Enter, Esc).

### Version history

v1.0.0 is the first production release. Earlier versions were numbered 4.x
while the picker was being developed; their full history is in `CHANGELOG.md`.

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

**Ventoy** removes `VTOY_DEFAULT_IMAGE` and `VTOY_MENU_TIMEOUT` from `ventoy.json`, then starts Ventoy. Ventoy opens its normal menu and waits, with no preselected image and no auto-boot. The previous `ventoy.json` is backed up to `ventoy.json.pickerbak` first. If `ventoy.json` is missing, or it has neither key, the file is left unchanged. If the write fails, the picker shows an error and still starts Ventoy.

Since v1.0.0 there is no **Start Windows** button. The main screen lists only
the images and F6 entries found on the Ventoy stick.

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
text_size=1       0 = Small, 1 = Normal (default), 2 = Large, 3 = Extra large; missing = Normal
default=/BootImages/rescue.iso   starred default; empty = none (an old "@windows" is treated as none)
last=F6>Windows (internal)       last booted entry (same format)
```

`default` and `last` hold a `VTOY_DEFAULT_IMAGE` value (`/path/file.iso` or
`F6>Title`). An old `@windows` value (the former Start Windows default) is
treated as no default. Choosing the native resolution stores `mode_w=0`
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

That produces `vtoy_picker.efi` in the repository root. The default version
string is `1.0.1`; override it with `make CC=gcc VERSION=1.0.1`. A leading
`v` is dropped when the version is shown. GNU make defaults `CC`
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

#### From a Windows recovery drive

Boot the Windows installation or recovery drive and choose Troubleshoot, then Advanced options, then Command Prompt. This is Command Prompt, not PowerShell, so `$env:ProgramData` does not work there. Windows is often not on `C:` in that environment, so run `dir C:\` and `dir D:\` to find the drive that has Windows and ProgramData.

For example, import the backup with `bcdedit /import "D:\ProgramData\TouchForVentoy\backup-<timestamp>\BCD.backup"`, using the drive letter you found. The other `bcdedit` commands above also work in that Command Prompt.

If the backup cannot be found, `bcdboot D:\Windows`, using the Windows drive letter, rebuilds the Windows boot files and restores Windows Boot Manager.

With the default install, Windows Boot Manager stays the default and the picker is only an extra firmware entry, so this recovery path is mainly needed after `-ReplaceBootmgr`.

Keep the BCD backup until you are sure the machine boots. After Windows boots
normally you can remove `\EFI\tools\vtoy_picker.efi` if you no longer want the
picker.

If Windows will not start, a Linux live system on the Ventoy stick can copy
the exported BCD back onto the internal ESP and, if needed, add a firmware
entry for `\EFI\Microsoft\Boot\bootmgfw.efi`. The longer recovery notes are in
`docs/DEVELOPER_NOTES.md`.

## Installing from Linux (or a Linux live USB)

These steps add **Touch for Ventoy** to a PC that runs Linux, or to a PC with no operating system. You need:

* the release file `vtoy_picker.efi`
* UEFI firmware (not legacy BIOS)
* **Secure Boot turned off** in the firmware setup, because the picker is not signed for Secure Boot

Ventoy itself can stay on its USB stick. The picker is installed on the computer's EFI System Partition (ESP), not on the stick.

### 1. Get a Linux terminal

* **Linux PC:** open a terminal.
* **PC with no OS (or Windows only):** boot a Linux live USB, for example an Ubuntu desktop ISO. You can put that ISO on a Ventoy stick and start it from the Ventoy menu. Choose "Try Ubuntu" so nothing is installed. Open a terminal.

If `efibootmgr` is missing on the live system, install it while online: `sudo apt update && sudo apt install efibootmgr`.

Check that the PC booted in UEFI mode. This directory exists only in UEFI mode:

```
ls /sys/firmware/efi
```

### 2. Find the EFI System Partition

```
lsblk -o NAME,FSTYPE,PARTTYPE,MOUNTPOINT
```

The ESP is the small partition (usually 100 MB to 1 GB) with `FSTYPE` `vfat`. Its `PARTTYPE` is `c12a7328-f81f-11d2-ba4b-00a0c93ec93b`, the EFI System partition type. On an installed Linux it is usually mounted at `/boot/efi` (sometimes `/efi` or `/boot`).

Write down its name:

* SATA, USB or eMMC disks: `/dev/sda1` means disk `/dev/sda`, partition `1`.
* NVMe disks: `/dev/nvme0n1p1` means disk `/dev/nvme0n1`, partition `1`.

In the commands below, `/dev/X` is the disk and `N` is the partition number. For `/dev/nvme0n1p1`, `/dev/X` is `/dev/nvme0n1` and `N` is `1`.

If the ESP is not mounted yet (typical on a live USB), mount it:

```
sudo mkdir -p /mnt/esp
sudo mount /dev/nvme0n1p1 /mnt/esp
```

Use your ESP's name instead of `/dev/nvme0n1p1`. Below, `<esp>` is where the ESP is mounted: `/boot/efi` on an installed Linux, or `/mnt/esp` if you mounted it yourself.

### 3. Copy the picker

```
sudo mkdir -p <esp>/EFI/tools
sudo cp vtoy_picker.efi <esp>/EFI/tools/vtoy_picker.efi
```

Run the copy from the folder that contains the downloaded `vtoy_picker.efi`.

Optional: if the Ventoy stick uses exFAT and the firmware cannot read exFAT, also copy `exfat_x64.efi` to `<esp>/EFI/tools/drivers/exfat_x64.efi` (create that folder with `sudo mkdir -p <esp>/EFI/tools/drivers`). The picker loads drivers from that folder when it cannot find Ventoy.

Check the copy:

```
ls -l <esp>/EFI/tools
```

### 4. Add the firmware boot entry

Example for an ESP at `/dev/nvme0n1p1`:

```
sudo efibootmgr --create --disk /dev/nvme0n1 --part 1 --loader '\EFI\tools\vtoy_picker.efi' --label 'Touch for Ventoy'
```

Example for an ESP at `/dev/sda1`:

```
sudo efibootmgr --create --disk /dev/sda --part 1 --loader '\EFI\tools\vtoy_picker.efi' --label 'Touch for Ventoy'
```

The single quotes keep the backslashes. Then list the entries:

```
efibootmgr
```

The output looks like `Boot0003* Touch for Ventoy`. `efibootmgr --create` normally puts the new entry first in the boot order, so the picker starts on the next boot.

### 5. Boot order (optional)

To choose the order yourself, list the entries and pass the numbers in the order you want. For example, to start the picker (`0003`) before Linux (`0001`) and Windows (`0000`):

```
sudo efibootmgr -o 0003,0001,0000
```

You can also leave the boot order alone and pick **Touch for Ventoy** from the firmware boot menu (often F12, F11, F10 or Esc, depending on the PC).

If you mounted the ESP yourself, unmount it:

```
sudo umount <esp>
```

Reboot with the Ventoy stick plugged in. The picker lists the images on the stick.

There is no **Start Windows** button: the main screen lists only the images and F6 entries found on the Ventoy stick. Restart and Power off are still available.

Optional: to get the **UEFI shell** button, also copy `EFI/tools/Shell.efi` from the release zip to `<esp>/EFI/tools/Shell.efi`. The UEFI shell needs a keyboard.

### Settings

The picker creates `\EFI\tools\vtoy_picker.cfg` on the ESP when you change something in **Settings** and tap **Save** (or star a default). You do not need to create it.

### Uninstall

Find the entry number:

```
efibootmgr
```

Delete the entry (replace `0003` with your number) and remove the file:

```
sudo efibootmgr -b 0003 -B
sudo rm <esp>/EFI/tools/vtoy_picker.efi
sudo rm -f <esp>/EFI/tools/vtoy_picker.cfg
```

If `\EFI\tools` also holds the optional driver folder and nothing else uses it, you can remove that folder too: `sudo rm -r <esp>/EFI/tools/drivers`.

## Repository layout

| Path | Contents |
|---|---|
| `src/` | C sources and the Terminus 8x16 bitmap font |
| `scripts/` | Windows install, update, and recon helpers |
| `docs/DEVELOPER_NOTES.md` | Detailed original notes, testing, and recovery |
| `docs/README-exfat.txt` | Optional EfiFs exFAT driver notes |
| `Makefile` | gnu-efi build |
| `shell/` | Prebuilt EDK2 UEFI shell (`Shell.efi`, x64) with its license, bundled in the release zip |
| `CHANGELOG.md` | v4 through v1.0.0 changes |
| `NOTICE` | Third-party credits |
| `LICENSE` | MIT license for this project's own sources |

## Credits

Touch for Ventoy was designed, directed and tested by Bryan Phillips ([@blp042](https://github.com/blp042)) on a
Lenovo Yoga Book. He decided what it should do and how it should look, and tested every version on real hardware.
The code, scripts and docs were written by Grok Bot, an AI assistant, working under his direction.

Thanks to the [Ventoy](https://www.ventoy.net) and [rEFInd](https://www.rodsbooks.com/refind/) projects, and to
efifs for the exFAT driver.

## License and credits

This project's own source is MIT; see `LICENSE`.

- `src/font8x16.h` is a bitmap subset of Terminus Font, (c) Dimitar Zhekov,
  SIL Open Font License 1.1. The license text is in `licenses/OFL-1.1.txt`.
- The other files under `src/` are original to this project (MIT). `src/exfat.c`
  is a small in-place exFAT rewriter, not a copy of EfiFs or GRUB.
- Building depends on gnu-efi (BSD-style licenses). gnu-efi is not bundled.
- This is a companion to Ventoy (GPL-3.0). Ventoy is not bundled.
- The optional EfiFs `exfat_x64.efi` driver is GPLv3 and is not included here.
- `shell/Shell.efi` is the EDK2 UEFI Shell for x64 from Debian's `efi-shell-x64`
  package, BSD-2-Clause-Patent, (c) TianoCore and contributors. Its license is
  in `shell/Shell.efi.LICENSE.txt`.

See `NOTICE` for the full credit list.
