# Changelog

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
