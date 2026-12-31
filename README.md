# Zelda Save Vault - Lightshifter

[![QR code for FBI Remote Install](qr/fbi-cia.png)](https://github.com/Lightshifter/3ds-zelda-save-vault/releases/download/v1.0/Lightshifter-Zelda-Save-Vault-v1.0.cia)

**Install on your 3DS:** in FBI choose *Remote Install*, then *Scan QR Code*, and scan the code above. Or download [Lightshifter-Zelda-Save-Vault-v1.0.cia](https://github.com/Lightshifter/3ds-zelda-save-vault/releases/download/v1.0/Lightshifter-Zelda-Save-Vault-v1.0.cia) from the [v1.0 release](https://github.com/Lightshifter/3ds-zelda-save-vault/releases/tag/v1.0) and install it with FBI.

A save backup and restore tool for Wind Waker and Twilight Princess .gci saves (from the 3DS ports) on the New Nintendo 3DS. It verifies backups with CRC32 checksums and backs up the current save before any restore.

- **Version:** 1.0
- **Title ID:** `000400000F3B7400`
- **Console:** New Nintendo 3DS only. Confirmed working on a New Nintendo 3DS XL.
- **Author:** Lightshifter
- **License:** MIT

## Setup

No setup is needed. Close the game before backing up or restoring. Backups are stored in sdmc:/3ds/ZeldaSaveVault/. No game data or saves are included.

## Screenshots

![Zelda Save Vault](screenshots/screenshot.png)

Screenshots are rendered from the app with sample data.

---

Standalone New Nintendo 3DS app for backing up and restoring Wind Waker and Twilight Princess .gci saves.
Install Zelda-Save-Vault.cia with FBI. Title ID: 000400000F3B7400.

Close the game before backing up or restoring saves. The app scans Card A and Card B folders under
sdmc:/3ds/WindWaker/ and sdmc:/3ds/zeldatp/ (plus older /3ds/TwilightPrincess/ and /3ds/DuskLight/ folders). Backups are stored in sdmc:/3ds/ZeldaSaveVault/.
Each backup has a .meta file recording its original location and CRC32 checksum; keep these files together.

Restoring requires opening the confirmation screen and then tapping CONFIRM RESTORE or holding A + X for one second.
The current live save is backed up first as pre_restore_YYYYMMDD_HHMMSS.gci.
The Game ID display is read-only. Restores between different games or regions are blocked.

Controls: touch or D-pad to select; L/R switches tabs; A backs up a live save or opens restore for a backup;
Y backs up all; X deletes the selected backup after confirmation; B cancels; SELECT rescans; START exits.

Build: make clean && make
Verify package: python3 verify_cia.py
Run the host checks and generate simulated screenshots: make screenshots-host

## Third-party notices

The app code is MIT licensed (see LICENSE). It is built with devkitARM and libctru (zlib license). The bitmap fonts are rasterised from Barlow (and, where used, Rajdhani or Marcellus), which are licensed under the SIL Open Font License 1.1; see licenses/OFL-1.1.txt.

## Disclaimer

Unofficial homebrew, use at your own risk. Not affiliated with Nintendo.
