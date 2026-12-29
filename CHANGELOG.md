# Changelog

## Touch for Ventoy v1.0.1 - 2026-12-28

- The main-screen button **Ventoy as-is** is now labeled **Ventoy**.
- Tapping **Ventoy** removes `VTOY_DEFAULT_IMAGE` and `VTOY_MENU_TIMEOUT` from the `control` and `control_uefi` sections of `ventoy.json`, then starts Ventoy. Ventoy opens its normal menu and waits, with no preselected image and no auto-boot. The previous file is backed up to `ventoy.json.pickerbak` first. A missing file, or a file with neither key, is left unchanged. If the write fails, the picker shows an error and still starts Ventoy.
- Picking an image afterwards still writes both keys again, as before.

## Touch for Ventoy v1.0.0 - 2026-12-27

First production release.

Binary: vtoy_picker.efi, SHA256 3efaf84134fb241903b919ff71e0367f661cfaf336b2c38ae231d6446da49810 (built on Debian 13 with gcc 14.2)
Previous public release (v4.3.3): 15a4ce27fffc05f9af09291d0780bde7bede7afefbc4264795885e72de31add2
Bundled UEFI shell: EFI/tools/Shell.efi, SHA256 e07b43d89eba476ddd9ff0236baccad376534810f9f3659da1212f56425fac39

- v1.0.0 is identical in code to the internal build 4.4.2. Only the version shown beside the name on the main screen changed, from v4.4.2 to v1.0.0. The internal 4.x builds from v4.3.4 to v4.4.2 were never released on GitHub; their entries are kept below as history.
- The release zip now also contains EFI/tools/Shell.efi (the EDK2 UEFI Shell for x64) and its license, Shell.efi.LICENSE.txt, so the UEFI shell button works.
- The release binary was rebuilt on Debian because the first build used a library with BMI2 instructions that older Atom CPUs cannot run.

Changes since v4.3.3:

- Confirmation screen: a "Don't ask again" checkbox. Settings gained a matching toggle, later renamed "Verify boot" (internal v4.3.4, v4.3.7).
- The "Start Windows" button was removed. The main screen lists only the images and F6 entries found on the Ventoy stick. An old "@windows" default is treated as no default (internal v4.3.4).
- The auto-boot countdown moved onto the yellow header line: "Boot in N s" beside a red CANCEL button (internal v4.3.5).
- The "Current default" header line and the green highlight of Ventoy's current default were removed. Only the starred entry is highlighted, with a gold frame and gold star (internal v4.3.6).
- New Settings layout: "Verify boot", "Calibrate" and "Debug" share a row under "Remember last boot option" and "Rotate screen"; the auto-boot countdown and its timer buttons come next; the bottom row holds "Undo changes", "Save" and "Back". "Calibrate" uses the same background as the other ordinary buttons (internal v4.3.7 to v4.3.9).
- New "Firmware setup" and "UEFI shell" buttons on the bottom row, between "Settings" and "Restart". Each is shown only when it can work, and each asks for confirmation first (internal v4.4.0, v4.4.1).
- New "Text size" setting in Settings: Small, Normal, Large, Extra large. Normal looks exactly as before. Saved as text_size in vtoy_picker.cfg (internal v4.4.2).

## Internal 4.x development history (v4.3.4 to v4.4.2, not released on GitHub)

## vtoy_picker v4.3.4 - 2026-12-27

Binary: vtoy_picker.efi, SHA256 39febccc8d6920c0fa0a5cbbc00fcc6598f891bf60ea4e0984ce7ac49422c795
Previous (v4.3.3): 15a4ce27fffc05f9af09291d0780bde7bede7afefbc4264795885e72de31add2

- The "Set as default and boot?" confirmation screen shows a "Don't ask again" checkbox row above the "Yes, boot it" and "Cancel" buttons. The row is about half the height of those buttons (at most 160 px), the whole row is tappable, and tapping it toggles a green check mark.
- If the checkbox is checked and "Yes, boot it" is tapped, confirm_boot=0 is saved to vtoy_picker.cfg and later picks boot right away without the confirmation screen (same action as Yes). Cancel does not save the checkbox. If saving fails, an error is shown and the entry still boots; the question is asked again next time.
- Settings has a new full-width toggle "Ask before booting: on/off" (on by default, green when on) below Remember last boot option / Rotate screen. It is previewed live and written by Save, like the other options; Back discards it and Undo changes restores it.
- New cfg key confirm_boot: 1 = ask (default), 0 = do not ask. A missing key means ask, so older cfg files keep working. The key is listed as known, so it is not duplicated through the preserved unknown-key lines; unknown keys such as skip_refind are still kept.
- The auto-boot countdown is unchanged: it boots the default without the confirmation screen, whatever confirm_boot is.
- The hard-coded "Start Windows" button and its star are removed from the main screen and the "Ventoy stick not found" screen, so the main screen shows only discovered images and F6 entries. Removed with it: its tap handling (ID_WINDOWS, ID_STAR_WIN), StartWindows, BootWindows, DetectWindows/gWindowsFound and the bootmgfw.efi search, and the DEF_WIN default case. No key was bound to it.
- Layout: the list area extends down to the Prev / Next row, using the space of the removed Start Windows row, so there is no empty gap. This is the same layout v4.3 already used when Windows was absent. Rescan for Ventoy and the other buttons are unchanged. The empty-list hints no longer mention Start Windows.
- Old cfg fallback: "default=@windows" or "last=@windows" (the former Start Windows default) is treated as no default (DEF_NONE): no countdown, no star, no "not found" note. The value stays in the file until the next save of a starred or booted default.
- Tested in QEMU/OVMF only.

## vtoy_picker v4.3.5 - 2026-12-27

Binary: vtoy_picker.efi, SHA256 2e1c3a33cfbc3f6c8457ce897f03275855c43ddf0a8ba6056b44f186a6b8e383
Previous (v4.3.4): 39febccc8d6920c0fa0a5cbbc00fcc6598f891bf60ea4e0984ce7ac49422c795

- The separate auto-boot countdown row (yellow-bordered box "Auto-boot: <name> in N s" plus CANCEL) is removed, because it repeated the yellow header line.
- While the countdown runs, the yellow header line reads "Auto-boot default: <name>", and "Boot in N s" (for example "Boot in 25 s") is drawn just left of a red CANCEL button at the right end of that same line. "Boot in N s" uses the same font scale as the CANCEL label, is vertically centered with the button, and is yellow like the auto-boot line. It updates every second (the screen is redrawn every 250 ms while counting, as before). The width reserved for it fits the widest value the countdown shows (at least two digits), and it is right-aligned beside the button, so nothing jumps as the number changes. The button is 68 px tall at scale 3 (at least 48 px) and at least a fifth of the screen width; the header grows by about 30 px while counting to fit it.
- The auto-boot name is shortened with "..." if needed, so it never overlaps the "Boot in N s" text.
- After a cancel (any tap, any key, or CANCEL) the yellow line shows "Auto-boot default: <name>", and "Boot in N s" and the CANCEL button disappear, and the header returns to its normal height. When no countdown is running, the header is as before.
- Any tap anywhere still cancels the countdown, as before. The CANCEL button is placed in logical coordinates, so rotation and resolution changes are handled by the existing touch mapping.
- The list starts directly below the header again and gets the freed space (more rows when they fit; row height unchanged).
- Tested in QEMU/OVMF only: 1920x1200, 1200x1920 portrait, and 1200x1920 with rotate 90, during the countdown and after cancel. Not tested on the Yoga Book.

## vtoy_picker v4.3.6 - 2026-12-27

Binary: vtoy_picker.efi, SHA256 ef397a4c5b38238c2481691509749637724e58eb32ce652aa231c42e5d821b01
Previous (v4.3.5): 2e1c3a33cfbc3f6c8457ce897f03275855c43ddf0a8ba6056b44f186a6b8e383

- The header line "Current default: ..." (Ventoy's VTOY_DEFAULT_IMAGE), including "Current default: (none)", is removed. The header now has two lines: the title with the version and page, and the yellow auto-boot line. The header is one line (32 px at scale 2) plus one padding shorter, and the list gets that space.
- The green fill of the list entry that matches Ventoy's current default is removed. Such rows look like normal rows. The only highlight left in the list is the starred entry's gold frame and gold star.
- The yellow line "Auto-boot default: <name>" (or "Starred default: <name>" when the timer is off), and "Boot in N s" plus CANCEL during the countdown, are unchanged.
- The list now opens on the page with the starred entry (it used to open on the page with Ventoy's current default), and keyboard focus starts on the starred entry.
- Boot behavior is unchanged: picking an entry still writes VTOY_DEFAULT_IMAGE, and "Ventoy as-is" still boots Ventoy's current default unchanged. Ventoy's default is still read and logged.
- The "Set as default and boot?" confirmation screen does not mention the green highlight or "current default", so its wording is unchanged.
- Tested in QEMU/OVMF only: 1920x1200 (countdown, after cancel, confirm screen, Ventoy as-is), 1200x1920 portrait and 1200x1920 with rotate 90 (countdown and after cancel). Not tested on the Yoga Book.

## vtoy_picker v4.3.7 - 2026-12-27

Binary: vtoy_picker.efi, SHA256 990aaab789cc6b8e671a39a21063041638012447a953412c3cbbf6639e93a297
Previous (v4.3.6): ef397a4c5b38238c2481691509749637724e58eb32ce652aa231c42e5d821b01

- Settings: the full-width "Ask before booting: on/off" button is moved off its own row onto the bottom tool row, which now has four equal buttons in the order "Verify boot: on/off", "Calibrate", "Debug: on/off", "Undo changes". The empty row is removed and the resolution section moves up into the freed space.
- The button is renamed from "Ask before booting: on/off" to "Verify boot: on/off". The label fits in the quarter-width button at every tested size, so no shorter form is used. It is still green when on, and it is still previewed live and written by Save. The cfg key confirm_boot is unchanged.
- Hit-testing follows the new positions, because each button is hit-tested by the rectangle it is drawn in.
- Tested in QEMU/OVMF only: Settings at 1920x1200, 1200x1920 portrait, 1200x1920 with rotate 90, and 800x600. At 1920x1200, Debug and Undo changes on the same row still work. Toggling Verify boot and tapping Save wrote confirm_boot, and after a reboot the saved value was shown. Not tested on the Yoga Book.

## vtoy_picker v4.3.8 - 2026-12-27

Binary: vtoy_picker.efi, SHA256 68635f0ed54160312a9e2c69290fbe75754c0b50b3776a4cfb2f5fbc69c0568e
Previous (v4.3.7): 990aaab789cc6b8e671a39a21063041638012447a953412c3cbbf6639e93a297

- Settings layout, top to bottom: the title; the auto-boot countdown label and the Off/3/5/10/20/30 row; the "Remember last boot option" and "Rotate screen" row; a new row of three equal buttons directly under it, "Verify boot: on/off", "Calibrate", "Debug: on/off"; the resolution label and resolution grid; and a bottom row of three equal buttons, "Undo changes", "Save", "Back".
- The v4.3.7 row of four buttons (Verify boot, Calibrate, Debug, Undo changes) and the separate Save/Back row are removed. Save keeps its blue (green while there are unsaved changes), Back keeps its red, and Undo changes uses the normal button style.
- Any empty space stays between the resolution grid and the bottom row, as before. The "Unsaved changes" / "Saved." line stays just above the bottom row. Where the resolution list is paged, the Prev/More row sits above that line.
- Hit-testing follows the new positions, because each button is hit-tested by the rectangle it is drawn in. All behaviors are unchanged, and the cfg key confirm_boot is unchanged.
- Tested in QEMU/OVMF only: Settings at 1920x1200, 1200x1920 portrait, 1200x1920 with rotate 90, and 800x600. At each size, tapping Verify boot toggled it, tapping Debug toggled it, Undo changes restored the previous values, Back discarded a Verify boot change (confirm_boot unchanged), and Save wrote confirm_boot, which was shown again when Settings was reopened. Not tested on the Yoga Book.

## vtoy_picker v4.3.9 - 2026-12-27

Binary: vtoy_picker.efi, SHA256 d433ed5b44bfa3550537719da1a16b29ed0a217b63a9d1070d86d5cb463c3aa0
Previous (v4.3.8): 68635f0ed54160312a9e2c69290fbe75754c0b50b3776a4cfb2f5fbc69c0568e

- Settings: the "Auto-boot countdown (boots the starred default; any tap or key cancels)" label and the Off/3/5/10/20/30 s timer row move below the Verify boot / Calibrate / Debug row. Order top to bottom: title; Remember last boot option and Rotate screen (stacked in portrait); Verify boot, Calibrate, Debug; auto-boot countdown label; timer row; resolution label and grid; bottom row Undo changes, Save, Back.
- Settings: Calibrate uses the normal button color C_BTN (0x2D3E50), the same as Debug: off and Undo changes, instead of the blue C_BTN_ACT. Verify boot is still green when on; Save keeps blue / green-when-dirty.
- Hit-testing follows the drawn rectangles, so the moved buttons are hit where they are drawn. Behaviors and cfg keys unchanged.
- Makefile default VERSION is 4.3.9.
- Tested in QEMU/OVMF only: Settings at 1920x1200, 1200x1920 portrait, 1200x1920 with rotate 90, and 800x600. Taps on the moved timer buttons, Verify boot, Debug, Remember last boot option, Rotate screen, Calibrate (opens the calibration screen) and Undo changes landed on the intended buttons. Not tested on the Yoga Book.

## vtoy_picker v4.4.0 - 2026-12-27

Binary: vtoy_picker.efi, SHA256 a165820edba4a233e932753586a1e42e36a49e84336d1d2058085568245ec7e5
Previous (v4.3.9): d433ed5b44bfa3550537719da1a16b29ed0a217b63a9d1070d86d5cb463c3aa0
Bundled shell: EFI/tools/Shell.efi, SHA256 e07b43d89eba476ddd9ff0236baccad376534810f9f3659da1212f56425fac39
  Source: Debian package efi-shell-x64 2026.11+ds-1 (source package edk2, built from TianoCore EDK2),
  https://deb.debian.org/debian/pool/main/e/edk2/efi-shell-x64_2026.11+ds-1_all.deb , file usr/share/efi-shell-x64/shellx64.efi.
  License: BSD-2-Clause-Patent (see shell/Shell.efi.LICENSE.txt).

- New row on the main screen directly above < Prev / Next >, next to the bottom area with Restart and Power off: "Firmware setup" (left) and "UEFI shell" (right), normal button color C_BTN. One available button spans the full width; if neither is available the row is omitted (layout as v4.3.9). The list loses one row while the new row is shown. Buttons are hit-tested by their drawn rectangles.
- Firmware setup: shown only if OsIndicationsSupported exists and has EFI_OS_INDICATIONS_BOOT_TO_FW_UI (0x1). Tap -> confirm "Restart into firmware setup?" (Restart / Cancel; always asked, independent of Verify boot). Restart: read OsIndications (0 if not found; other read errors -> error box, no reboot), OR 0x1, SetVariable with NV|BS|RT, cold reset. SetVariable failure -> error box, no reboot.
- UEFI shell: shown only if a shell is found. Search order: the picker's own device first, then all other Simple File System volumes; on each volume \EFI\tools\Shell.efi, \EFI\tools\shellx64.efi, \shellx64.efi, \EFI\BOOT\shellx64.efi. Tap -> confirm "Start the UEFI shell?" (Start shell / Cancel) noting that it needs a USB keyboard. LoadImage/StartImage; on return the GOP mode is restored if the shell changed it, the shell is searched again, and the main screen is redrawn. LoadImage failure -> error box.
- Makefile default VERSION is 4.4.0.
- update.ps1 also copies Shell.efi to S:\EFI\tools\ with backup into C:\BootBackup\picker_update_<stamp> and hash check; rest unchanged (no bcdedit changes, no reboot, -WhatIfOnly supported).
- Tested in QEMU/OVMF only: main screen at 1920x1200, 1200x1920 portrait, 1200x1920 with rotate 90, 800x600. Firmware setup button shown (OsIndicationsSupported = 0x41); tapping it, then Restart, set OsIndications = 0x1 and rebooted into the OVMF setup screen. UEFI shell button shown with Shell.efi at \EFI\tools; it launched UEFI Interactive Shell v2.2, and "exit" returned to the picker. With Shell.efi removed, only Firmware setup was shown, full width. Taps on the new buttons in portrait and rotate 90 landed on the intended buttons. Not tested on the Yoga Book.

## vtoy_picker v4.4.1 - 2026-12-27

Binary: vtoy_picker.efi, SHA256 7c581bb2085ef69813deb7c0a2367d2cd79a7c5a1afff6387a7075e5608c3676
Previous (v4.4.0): a165820edba4a233e932753586a1e42e36a49e84336d1d2058085568245ec7e5
Bundled shell: EFI/tools/Shell.efi, SHA256 e07b43d89eba476ddd9ff0236baccad376534810f9f3659da1212f56425fac39 (unchanged from v4.4.0)

- Bottom row order: Settings | Firmware setup | UEFI shell | Restart | Power off. The v4.4.0 extra row above Prev / Next is removed and the list gets that space back.
- Hidden buttons are left out and the remaining buttons share the row. If both are hidden, the bottom row is laid out as before v4.4.0. No-Ventoy screen: Settings | Firmware setup | UEFI shell | Power off (Restart stays in the row above).
- Widths: equal if every label fits at the current scale; otherwise proportional to label width (label + 16 px, leftover shared equally), lowering the common label scale only as needed. If "Firmware setup" cannot fit at scale 1 it becomes "Firmware". Landscape 1920x1200 and rotate 90: equal widths, normal scale. Portrait 1200x1920 with both buttons: proportional, scale 2. 800x600 with both buttons: equal, scale 1. Full labels everywhere tested.
- Hit-testing uses the drawn rectangles. Button actions unchanged.
- Makefile default VERSION is 4.4.1. update.ps1 unchanged from v4.4.0.
- Tested in QEMU/OVMF only, with and without Shell.efi, at 1920x1200, 1200x1920 portrait, 1200x1920 rotate 90, and 800x600. Taps: Firmware setup opened its confirm, UEFI shell opened its confirm and launched the shell, exit returned to the picker, Settings opened, Restart rebooted, Power off powered off the VM. Not tested on the Yoga Book.

## vtoy_picker v4.4.2 - 2026-12-27

Binary: vtoy_picker.efi, SHA256 e2b4549347306f052a2a37e4485299b70ded9c3430dcd775ff22bfea6a0cf1f4
Previous (v4.4.1): 7c581bb2085ef69813deb7c0a2367d2cd79a7c5a1afff6387a7075e5608c3676
Bundled shell: EFI/tools/Shell.efi, SHA256 e07b43d89eba476ddd9ff0236baccad376534810f9f3659da1212f56425fac39 (unchanged from v4.4.0)

- New Settings control: label "Text size" and a row of four buttons (Small, Normal, Large, Extra large; chosen one green), placed after the auto-boot timer row and before the resolution label/grid. IDs 580..583.
- New cfg key text_size=0..3 (0 small, 1 normal, 2 large, 3 extra large). Missing or out of range = 1. Written by SaveConfig; part of SettingsDirty, so Save/Undo/Back and the green Save / unsaved-changes line work as for the other settings. Applied live when tapped.
- Scale: gBaseScale = resolution scale as in v4.4.1 (3 if min side >= 1000, 2 if >= 600, else 1). gScale = base + (text_size - 1), minimum 1. Base 3: 2 / 3 / 4 / 5 (0.67x, 1x, 1.33x, 1.67x). Base 2: 1 / 2 / 3 / 4 (0.5x, 1x, 1.5x, 2x). The bitmap font only scales by whole numbers, so these are the nearest crisp steps to 0.75x / 1.25x / 1.5x. gLineScale (yellow header line, 2 in v4.4.1) = round(2 * gScale / gBaseScale), exactly 2 at Normal.
- Settings scale is capped by SettingsScale(): lowered from the chosen scale, not below the Normal scale (Small may stay below), until the fixed rows, labels, text size row, resolution label and one resolution row fit above Undo/Save/Back. Leaving Settings restores the chosen scale.
- Makefile default VERSION is 4.4.2. update.ps1 unchanged from v4.4.1.
- Tested in QEMU/OVMF only. Normal vs v4.4.1 main screen: identical except the version digits, at 1920x1200, 1200x1920 portrait, rotate 90 and 800x600; a cfg without text_size shows Normal. Settings at Normal and at each size fits at all four. Main screen at all four sizes at 1920x1200, Extra large in portrait, rotate 90 and 800x600. Tap test at 1920x1200: chose Small, Large, Extra large and Normal, Save wrote text_size 0, 2, 3, 1, and each survived a reboot; Undo and Back discarded an unsaved change. Not tested on the Yoga Book.

## vtoy_picker v4.3.3 - 2026-12-25

Binary: vtoy_picker.efi, SHA256 15a4ce27fffc05f9af09291d0780bde7bede7afefbc4264795885e72de31add2
Previous (v4.3.2): cdb1094caa88664876503fb79c0f7a7b912d30f9c1e02682991e81fe87760d39

- The key log file vtoy_picker_keys.log is written only when the Debug setting is on. With Debug off, no key log file is created or updated. Serial log lines for key events are kept.
- Any key still cancels the auto-boot countdown.
- Summary of changes since v4.2:
  - v4.3: "Rescan for Ventoy" button on the "Ventoy stick not found" screen; Start Windows hidden when no Windows Boot Manager is found; auto-boot skipped when the stick was missing at startup.
  - v4.3.1: version shown in the main screen header; any key cancels the countdown; key log added.
  - v4.3.2: Save in Settings returns to the main screen; the countdown runs at most once per boot; hint says "any tap or key cancels".
  - v4.3.3: key log written only when Debug is on.

## vtoy_picker v4.3.2 - 2026-12-25

Binary: vtoy_picker.efi, SHA256 cdb1094caa88664876503fb79c0f7a7b912d30f9c1e02682991e81fe87760d39
Previous (v4.3.1): d6881d5303be4ab2a0853f63340e077ea54e6fa59765cf4a9b1f48b465890aaf

- Settings: Save saves the settings, closes Settings and returns to the main screen. If the save fails, Settings stays open and shows the error.
- The auto-boot countdown runs at most once per boot. Changing the countdown time or "Remember last boot option", starring a default, leaving Settings, Undo changes, and rescan do not start it again.
- Settings hint now says "any tap or key cancels".

## vtoy_picker v4.3.1 - 2026-12-25

Binary: vtoy_picker.efi, SHA256 d6881d5303be4ab2a0853f63340e077ea54e6fa59765cf4a9b1f48b465890aaf
Previous (v4.3): 1d142b8cbaa9383854343cb98d0595741589b2550bda9c9f8180f56bf1705167

- The main screen header shows the version beside the name. The version comes from PICKER_VERSION, overridable with make VERSION=.... A leading v is dropped when shown.
- Any key cancels the auto-boot countdown.
- Key events can be logged to vtoy_picker_keys.log next to vtoy_picker.cfg.

## vtoy_picker v4.3 - 2026-12-25

Binary: vtoy_picker.efi, SHA256 1d142b8cbaa9383854343cb98d0595741589b2550bda9c9f8180f56bf1705167
Previous (v4.2): f6bd044320dce45e3fb8d35eaa75dc8529df8f1d4e532d7ae5451a46c963933d

- "Rescan for Ventoy" on the "Ventoy stick not found" screen. Rescan reconnects controllers, waits, and looks for Ventoy again.
- If Ventoy was not found at startup, no auto-boot countdown runs in that session, including after a successful rescan.
- Start Windows is hidden when Windows Boot Manager is not found. A saved "@windows" default is then treated as missing.

## vtoy_picker v4.2 - 2026-12-24

Binary: vtoy_picker.efi, SHA256 f6bd044320dce45e3fb8d35eaa75dc8529df8f1d4e532d7ae5451a46c963933d
Previous (v4.1): f1f6575d451314436c809d33fc5ef08151993981f0db93245fc5cb4873a7ba12

- Boot & display merged into one Settings screen. Title is "Settings". The dedicated tap-anywhere touch-test area is removed.
- One Save and one Back. Timer, Remember last boot option, rotation, resolution, Debug and calibration are previewed live and written only on Save. Back or Esc discards them. Undo changes restores unsaved edits, including calibration, and stays on Settings.
- Debug readout and tap marker appear only when Debug is on, as a small status line (two lines in portrait) and an overlay marker.
- Selected timer and selected resolution are green. The yellow keyboard-focus ring is hidden until arrow keys or Tab, and a tap hides it again.
- The startup resolution is listed once as "WxH (native)". A second button for the same size is omitted.
- Few modes use 3 wider columns so "1920x1200 (native)" is not truncated.
- 1200x1920 is a portrait GOP mode. Rotate is kept because a portrait framebuffer is not always shown upright.
- Not deployed to real hardware.

## vtoy_picker v4.1 - 2026-12-24

Binary: vtoy_picker.efi, SHA256 f1f6575d451314436c809d33fc5ef08151993981f0db93245fc5cb4873a7ba12
Previous (v4): 5423c5035564e68622d8f1a1af73b351b54a6851acd8b569d35fe615ed7aa6a6

- Rotate moved to Settings, above the resolution list. Removed from the main screen.
- Rotation uses the existing cfg key `rotate` (0/90/180/270), applied at startup before drawing. Missing or invalid key keeps the previous default (0).
- Settings changes are previewed live and written only on Save. Unsaved changes are indicated. Back or Esc discards them and restores the saved rotation and resolution.
- Starring a default on the main list still saves immediately.
- "Remember my last choice" renamed to "Remember last boot option". Cfg key remains `remember_last`.
- Not deployed to real hardware.

## vtoy_picker v4 (Touch for Ventoy) - 2026-12-24

Binary: vtoy_picker.efi, SHA256 5423c5035564e68622d8f1a1af73b351b54a6851acd8b569d35fe615ed7aa6a6
Previous (v3e): c9dca76bcce913ccc56e2ff0562d9a6b49a32c22079ecd5eaf79c4ae44cec0c7

- Auto-boot countdown: Off/3/5/10/20/30 s in Settings. Shows remaining seconds and a CANCEL button; any tap or key cancels; after cancel it waits until the next reboot.
- Default: star button on every entry and on Start Windows; gold star and frame mark the default. "Remember last boot option" option. Missing default => no auto-boot, note in header.
- Resolution chooser: lists GOP modes, applies with SetMode, saved and re-applied at startup if still available, otherwise the firmware's mode. Touch mapping scales to the active mode.
- Settings file extended backward-compatibly (autoboot, remember_last, mode_w, mode_h, default, last); unknown keys preserved.
- Not deployed to real hardware.
