# Installing LoVE, and going back

You need an M-VAVE FM-1, a USB **data** cable, a computer, and about ten minutes. Keep the FM-1 plugged in throughout.

> **Tried so far** on a newer FM-1 (chip `0xB36014`, logo under the screen). Not on an older one yet: wait for a first report.
>
> **Which memory chip?** Newer FM-1s (logo under the screen) have another chip than the older ones,
> [says Adafruit](https://learn.adafruit.com/fm-1-firmware-flasher). M-Flasher shows its number: `0xB36014` is the newer one,
> `0x856014` the older one. With the newer chip, m-bootloader 2.4 runs on one unit, but another did not start after it was
> installed: LoVE does not need m-bootloader, M-Flasher is enough.

## 1. Back up (do not skip this)

1. Download [M-Flasher](https://github.com/jvitkauskas/m-flasher/releases/latest) (Windows, macOS, Linux) and open it.
2. Connect the FM-1, then click **DOWNLOAD MODE** in M-Flasher. The FM-1's screen does not change. If Windows offers to format a disk, click Cancel.
3. **Back up** the whole memory and keep the file somewhere safe. Keep it to yourself: it holds your sounds and your unit's own data.

## 2. Install

**A safety net (with the newer chip, read the note above first):** M-Flasher can also install **m-bootloader**. It adds a rescue menu that opens
even when a firmware does not start. Without it, an FM-1 whose firmware is broken may not get back to download mode from its keys.

1. In M-Flasher, choose **Install firmware (.fwsc)** and pick the `LoVE-….fwsc` file of the
   [latest release](https://github.com/Kuma303LoVE/LoVE/releases).
2. Wait until it has checked what it wrote, then switch the FM-1 off and on. The LoVE heart appears.
3. Turn MASTER up gently.

Use M-Flasher for this, not M-VAVE's own updater (M-UPGRADE): LoVE's file is not made for it.

### Or from the browser

If **m-bootloader** is on your FM-1 (hold PLAY while switching on: a menu appears), LoVE's installer page does it all from
Chrome or Edge, backup included: choose **MIDI MODE** in that menu, then follow the page. m-bootloader also gives you a
rescue menu if an install is ever interrupted.

## 3. Go back to the firmware you had

1. Put the FM-1 in download mode. With LoVE running: switch it on while holding **OCT-**, then press **REC**. With m-bootloader: switch it on while holding **REC**.
2. In M-Flasher, **restore** the backup you made in step 1. The FM-1 is exactly as it was that day.

What you made with LoVE is not in that backup. To keep it, first save it from the web editor (**Projects**, full backup).

## If something goes wrong

| What you see | What to do |
|---|---|
| LoVE does not start, or badly | Switch on while holding **OCT-** (RESCUE), then **PLAY**: it starts with an empty project and keeps yours |
| The install stopped halfway | Do not switch the FM-1 off: it is still in download mode, so install again from M-Flasher. If it is already off, m-bootloader's menu opens by itself when it is there |
| M-Flasher does not see the FM-1 | Another cable, another USB port, no hub, and close other MIDI programs |
| **PROJECT NOT READ: KEPT** | The project comes from another version of LoVE. Nothing is erased: reinstall that version to open it |

Still stuck? [Open a bug report](https://github.com/Kuma303LoVE/LoVE/issues/new/choose) with what the screen shows.

## Updating

Install the new `.fwsc` the same way. **A new beta may not open the projects of the one before**: its release notes say so.
Use the web editor that comes with the same version.
