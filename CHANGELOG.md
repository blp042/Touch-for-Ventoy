# vtoy_picker v4 (Touch for Ventoy) - 2026-12-24

Binary: vtoy_picker.efi, SHA256 5423c5035564e68622d8f1a1af73b351b54a6851acd8b569d35fe615ed7aa6a6
Previous (v3e): c9dca76bcce913ccc56e2ff0562d9a6b49a32c22079ecd5eaf79c4ae44cec0c7 (backup_before_v4/)

- Auto-boot countdown: Off/3/5/10/20/30 s in Settings -> Boot & display. Shows remaining seconds and a
  CANCEL button; any tap or key cancels; after cancel it waits until the next reboot.
- Default: star button on every entry and on Start Windows; gold star and frame mark the default.
  "Remember my last choice" option. Missing default => no auto-boot, note in header.
- Resolution chooser: lists GOP modes, applies with SetMode, saved and re-applied at startup if still
  available, otherwise the firmware's mode. Touch mapping scales to the active mode.
- Settings file extended backward-compatibly (autoboot, remember_last, mode_w, mode_h, default, last);
  unknown keys preserved.
- install_bundle and install_scripts/update_bundle (+ zip) updated with the v4 efi.
- Not deployed to any real machine.
