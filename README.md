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
- Version label beside the title, currently `v1.0.0`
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

### Changes from v4.3 to v1.0.0

| Version | Change |
|---|---|
| v4.3 | **Rescan for Ventoy** button on the "Ventoy stick not found" screen |
| v4.3 | **Start Windows** hidden when no Windows Boot Manager is found |
| v4.3.1 | Version shown in the main screen header, beside the name |
| v4.3.1 | Any key cancels the auto-boot countdown |
| v4.3.2 | **Save** in Settings saves and returns to the main screen |
| v4.3.2 | The auto-boot countdown runs at most once per boot |
| v4.3.3 | The key log file is written only when Debug is on |
| v1.0.0 | First production release. Same code as the internal build 4.4.2; the internal builds v4.3.4 to v4.4.2 were not released on GitHub |
| v1.0.0 | "Don't ask again" checkbox on the "Set as default and boot?" screen, and a **Verify boot** toggle in Settings |
| v1.0.0 | **Start Windows** button removed; only discovered images and F6 entries are listed |
| v1.0.0 | Countdown moved onto the yellow header line: "Boot in N s" beside **CANCEL** |
| v1.0.0 | "Current default" line and green highlight removed; only the starred entry is highlighted |
| v1.0.0 | New Settings layout, with **Verify boot**, **Calibrate** and **Debug** on one row |
| v1.0.0 | **Firmware setup** and **UEFI shell** buttons between **Settings** and **Restart** |
| v1.0.0 | **Text size** setting: Small, Normal, Large, Extra large |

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
string is `1.0.0`; override it with `make CC=gcc VERSION=1.0.0`. A leading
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

Keep the BCD backup until you are sure the machine boots. After Windows boots
normally you can remove `\EFI\tools\vtoy_picker.efi` if you no longer want the
picker.

If Windows will not start, a Linux live system on the Ventoy stick can copy
the exported BCD back onto the internal ESP and, if needed, add a firmware
entry for `\EFI\Microsoft\Boot\bootmgfw.efi`. The longer recovery notes are in
`docs/DEVELOPER_NOTES.md`.

## Changes since v4.3.3 (included in v1.0.0)

v1.0.0 is the first production release. It is the same code as the internal build 4.4.2, with the version changed to 1.0.0. The internal builds v4.3.4 to v4.4.2 below were not released on GitHub; they are listed here so each change can be found.

## v4.3.4: "Don't ask again" on the confirmation screen, no "Start Windows" button

* The "Set as default and boot?" confirmation screen has a **Don't ask again** checkbox above the **Yes, boot it** and **Cancel** buttons. The whole row can be tapped, and a tap toggles a check mark. If the box is checked and **Yes, boot it** is tapped, later picks boot right away without the confirmation screen. **Cancel** never saves the checkbox.
* **Settings** has a new **Ask before booting** button (on by default, shown green when on; since v4.3.7 it is labeled **Verify boot**, and since v4.3.8 it sits on a row of three buttons, **Verify boot**, **Calibrate** and **Debug**, directly under Remember last boot option and Rotate screen). Turn it on and tap **Save** to get the confirmation screen back. Like the other Settings options, **Back** discards the change.
* New settings key `confirm_boot` in `vtoy_picker.cfg`: `1` = ask (default), `0` = boot a picked entry without asking. A file without the key keeps asking, so older settings files work unchanged.
* The auto-boot countdown is unchanged: when it reaches 0 it still boots the default without the confirmation screen.
* The hard-coded **Start Windows** button and its star are removed from the main screen and from the "Ventoy stick not found" screen. The main screen shows only the images and F6 entries found on the Ventoy stick (an F6 entry such as "Windows (internal)" is still listed if `ventoy_grub.cfg` defines it). The list area now uses the space the Start Windows row took, down to the Prev / Next row. **Rescan for Ventoy** is unchanged.
* The check for Windows Boot Manager (`bootmgfw.efi`) and the code that started it are removed, since nothing else used them.
* An old `vtoy_picker.cfg` whose `default` or `last` is `@windows` (the former Start Windows default) is treated as no default: no star, no auto-boot countdown, and no "not found" note. The value is left in the file until a new default is starred or booted.

## v4.3.5: countdown on the yellow header line

* The separate auto-boot countdown row (the yellow-bordered box "Auto-boot: <name> in N s" and its CANCEL button) is removed. It repeated the yellow header line.
* While the countdown runs, the yellow header line reads **Auto-boot default: <name>**. Just left of a red **CANCEL** button at the right end of the same line, **Boot in N s** (for example **Boot in 25 s**) counts down every second, in the same font size as the CANCEL label. The header is a little taller while counting so the button is easy to tap. Long names are shortened with "..." so they never overlap the "Boot in N s" text, and the space for "Boot in N s" fits its widest value so the text does not jump.
* After a cancel (any tap, any key, or CANCEL), the yellow line shows **Auto-boot default: <name>**, and "Boot in N s" and the button disappear. Any tap anywhere still cancels the countdown.
* The list starts directly below the header and uses the freed space.

## v4.3.6: no "Current default" line, no green highlight

* The header line **Current default: ...** (Ventoy's `VTOY_DEFAULT_IMAGE`), including **Current default: (none)**, is removed. The header now shows the title line and the yellow auto-boot line, and the list uses the freed space.
* The green fill of the entry that matches Ventoy's current default is removed, so that row looks like any other row. The starred entry's gold frame and gold star are the only highlight in the list.
* The yellow line **Auto-boot default: <name>**, with **Boot in N s** and **CANCEL** during the countdown, is unchanged.
* The list opens on the page with the starred entry.
* Booting is unchanged: picking an entry still writes `VTOY_DEFAULT_IMAGE`, and **Ventoy as-is** still boots Ventoy's current default as before.

## v4.3.7: "Verify boot" on the Settings tool row

* On **Settings**, the full-width **Ask before booting: on/off** button is moved onto the bottom row with **Calibrate**, **Debug** and **Undo changes**. That row now has four equal buttons: **Verify boot: on/off**, **Calibrate**, **Debug: on/off**, **Undo changes**.
* The button is renamed from **Ask before booting** to **Verify boot**. It works as before: it is on by default and shown green when on, and the change is kept when you tap **Save**. The settings key `confirm_boot` is unchanged.
* The row the button used to occupy is removed, and the resolution section moves up.

## v4.3.8: new Settings layout

* On **Settings**, **Verify boot: on/off**, **Calibrate** and **Debug: on/off** are three equal buttons on a new row directly under **Remember last boot option** and **Rotate screen**.
* The bottom row has three equal buttons: **Undo changes**, **Save** and **Back**. **Save** stays blue (green while there are unsaved changes), **Back** stays red, and **Undo changes** keeps its normal style.
* The v4.3.7 row of four buttons and the separate Save/Back row are gone. The resolution list follows the Verify boot / Calibrate / Debug row, and any empty space stays between the resolution list and the bottom row.
* The buttons work as before, and the settings key `confirm_boot` is unchanged.

## v4.3.9: Settings order, Calibrate color

* On **Settings**, the **Auto-boot countdown (boots the starred default; any tap or key cancels)** label and the row of timer buttons (**Off**, **3 s**, **5 s**, **10 s**, **20 s**, **30 s**) move below the row with **Verify boot**, **Calibrate** and **Debug**. The order from top to bottom is now: the title; **Remember last boot option** and **Rotate screen**; **Verify boot**, **Calibrate** and **Debug**; the auto-boot countdown label; the timer buttons; the resolution label and grid; and the bottom row of **Undo changes**, **Save** and **Back**. In portrait, Remember last boot option and Rotate screen stay stacked, one above the other.
* **Calibrate** now uses the same dark slate background as the other ordinary buttons, such as **Debug: off** and **Undo changes**, instead of blue. **Verify boot** is still green when on, and **Save** keeps its colors (blue, green while there are unsaved changes).
* The buttons work as before, and the settings keys are unchanged.

## v4.4.0: "Firmware setup" and "UEFI shell" buttons

* The main screen has a new row directly above the **< Prev** / **Next >** row, next to the bottom area with **Restart** and **Power off**. It holds **Firmware setup** on the left and **UEFI shell** on the right, both in the normal dark slate button color. If only one of them is available, that button spans the full width. If neither is available, the row is not shown and the layout is the same as v4.3.9. The list shows one row fewer when the new row is shown.
* **Firmware setup** opens the firmware (BIOS/UEFI) settings screen, the same thing Windows does with "UEFI Firmware Settings". It is shown only when the firmware reports that it supports this, that is, when the UEFI variable `OsIndicationsSupported` has the `EFI_OS_INDICATIONS_BOOT_TO_FW_UI` bit (0x1) set.
* Tapping **Firmware setup** asks **Restart into firmware setup?** with **Restart** and **Cancel**. This question is always asked; the **Verify boot** setting only controls the "Set as default and boot?" question. **Restart** reads `OsIndications` (or starts from 0 if it does not exist), sets bit 0x1 while keeping the other bits, writes it back with the non-volatile, boot-services and runtime attributes, and does a cold restart. If reading or writing the variable fails, an error message is shown and the computer is not restarted.
* **UEFI shell** starts a UEFI shell, a command-line program that runs before any operating system. It is shown only when a shell file is found. The picker looks on its own drive first, then on every other EFI file-system drive, and on each drive checks these paths in order: `\EFI\tools\Shell.efi`, `\EFI\tools\shellx64.efi`, `\shellx64.efi`, `\EFI\BOOT\shellx64.efi`. The search is repeated after **Rescan for Ventoy**.
* Tapping **UEFI shell** asks **Start the UEFI shell?** with **Start shell** and **Cancel**, and says that the shell needs a USB keyboard. **The UEFI shell needs a USB keyboard**: the Yoga Book has no working built-in keyboard before an operating system starts, so plug in a USB keyboard to type commands. Type `exit` in the shell to return to the picker, which redraws its main screen. If the shell cannot be loaded, an error message is shown.
* The install bundle now also contains `EFI/tools/Shell.efi`, the EDK2 UEFI Shell for x64 from Debian's `efi-shell-x64` package version 2026.11+ds-1 (built from TianoCore EDK2, license BSD-2-Clause-Patent), SHA256 `e07b43d89eba476ddd9ff0236baccad376534810f9f3659da1212f56425fac39`. `update.ps1` copies it to `S:\EFI\tools\Shell.efi`, backs up an existing `Shell.efi` into the same `C:\BootBackup\picker_update_<date>` folder, and checks the hash. As before, it makes no bcdedit changes, does not reboot, and `-WhatIfOnly` only checks.

## v4.4.1: Firmware setup and UEFI shell on the bottom row

* **Firmware setup** and **UEFI shell** move to the bottom row, between **Settings** and **Restart**. The bottom row now reads **Settings**, **Firmware setup**, **UEFI shell**, **Restart**, **Power off**.
* The separate row above **< Prev** / **Next >** that v4.4.0 added is removed, so the list gets that space back.
* If one of the two buttons is hidden (the firmware does not support firmware setup, or no shell file is found), the remaining buttons share the bottom row. If both are hidden, the bottom row is the same as before v4.4.0. On the "Ventoy stick not found" screen, where Restart is in the row above, the order is Settings, Firmware setup, UEFI shell, Power off.
* The buttons on the bottom row share the width equally when every label fits. When equal buttons would be too narrow, each button gets the width its own label needs, and the leftover space is shared equally. All labels in the row use the same font size, made smaller only as far as needed. In landscape 1920x1200 the labels keep the normal size and read **Firmware setup** and **UEFI shell**. In portrait 1200x1920 the row uses a slightly smaller font with full labels. At 800x600 with both buttons shown, the row uses the smallest font with full labels. Only if "Firmware setup" still cannot fit at the smallest font is it shortened to **Firmware**.
* Each button is tapped where it is drawn. What the buttons do is unchanged from v4.4.0.

## v4.4.2: "Text size" setting

* **Settings** has a new **Text size** label and a row of four buttons, **Small**, **Normal**, **Large** and **Extra large**, directly under the auto-boot timer row and above the resolution label and grid. The chosen size is green, like the chosen auto-boot time. The order from top to bottom is now: the title; **Remember last boot option** and **Rotate screen**; **Verify boot**, **Calibrate** and **Debug**; the auto-boot countdown label; the timer buttons; the **Text size** label; the text size buttons; the resolution label and grid; and the bottom row of **Undo changes**, **Save** and **Back**.
* The text size works like a display scale and is independent of the resolution. It changes the main screen (header, list rows, stars and buttons, with fewer or more rows per page), the Settings screen and the confirmation screens. Tapping a size applies it at once as a preview. Like the other Settings options, it is written only when **Save** is tapped; **Save** turns green while there are unsaved changes, **Undo changes** restores the saved size, and **Back** discards the change.
* New settings key `text_size` in `\EFI\tools\vtoy_picker.cfg`: `0` = Small, `1` = Normal, `2` = Large, `3` = Extra large. A missing key, or a value outside 0..3, means Normal, so older settings files look exactly as before.
* **Normal** draws exactly as v4.4.1 did.
* The picker draws its 8x16 font only at whole-number scales, so the sizes are neighbouring whole scales instead of exactly 0.75x / 1.25x / 1.5x. The resolution picks a base scale (3 when the shorter screen side is at least 1000 pixels, 2 from 600 pixels, otherwise 1). Small is one step below the base (never below 1), Large one step above, Extra large two steps above:

  | Screen | Small | Normal | Large | Extra large |
  |---|---|---|---|---|
  | 1920x1200, 1200x1920 portrait, rotate 90 (base 3) | 2 (0.67x) | 3 (1x) | 4 (1.33x) | 5 (1.67x) |
  | 800x600 (base 2) | 1 (0.5x) | 2 (1x) | 3 (1.5x) | 4 (2x) |
  | shorter side under 600 (base 1) | 1 (1x) | 1 (1x) | 2 (2x) | 3 (3x) |

  The smaller yellow header line follows in proportion (scale 2 at Normal).
* Settings always fits on the screen. If the chosen size would push Settings controls off the bottom, Settings is drawn at the largest smaller size that fits, but never smaller than Normal (Small stays Small). So every control, including the **Normal** button and **Undo changes**, **Save** and **Back**, stays on screen and Normal can always be chosen again. At 1920x1200 and with rotate 90, Large and Extra large show Settings at the Large size. At 800x600, Large and Extra large show Settings at the Normal size. In portrait 1200x1920 all four sizes fit Settings without reducing. The main screen and the confirmation screens always use the chosen size.
* At Extra large on narrow screens, long names and labels are shortened with "..." as usual, and at 800x600 only one list row fits on a page. On the Settings text size row, **Extra large** is drawn in a smaller font than the other three buttons when the button is too narrow for it at the full size (seen in portrait and at 800x600).
* Buttons are tapped where they are drawn.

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
