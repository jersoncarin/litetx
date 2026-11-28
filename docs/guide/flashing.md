# 1. Flashing LiteTX

You can flash **LiteTX** onto your RadioMaster T8L directly from your web browser — no extra tools or desktop software required.

::: tip Safe to Try
You can always update LiteTX later or switch back to the official RadioMaster firmware at any time using the same flasher.
:::

## What You Need

- A **RadioMaster T8L**
- A **USB-C data cable** (not a charge-only cable)
- **Google Chrome** or **Microsoft Edge** on a computer
- The LiteTX firmware file (`litetx_t8l.bin`) from [GitHub Releases](https://github.com/jersoncarin/litetx/releases)

::: warning Back Up Your Settings First
Updating firmware over USB clears saved settings on the radio. If you are already running LiteTX, connect to the WebUI and go to **System → Backup & DFU → Export .bin** first so you can restore your models and stick calibration afterward.
:::

## Step-by-Step Flashing

### Step 1: Open the Firmware Flasher

Open the **LiteTX WebUI** in Chrome or Edge. On the start screen, click **Firmware Flasher**.

*(Already connected in the WebUI? Go to **System → Backup & DFU** and click **Enter DFU & Flash** to jump straight into update mode.)*

### Step 2: Put the Radio in Update Mode

Pick whichever method is easiest:

- **Option A — From USB mode (easiest):**
  1. Turn on the radio in USB mode: **hold `M` while holding `Power`** until it boots.
  2. Plug the USB-C cable into your computer.
  3. Click **Enter Bootloader** in the Firmware Flasher and pick your radio's COM port.
  4. The radio restarts into update mode (works from both stock RadioMaster firmware and LiteTX).

- **Option B — Button recovery combo (works even if the radio won't boot):**
  1. Start with the radio **OFF** and USB unplugged.
  2. Hold **`SA + SD + M + Power`** together for ~1 second while plugging in the USB-C cable.
  3. Release the buttons — the radio is now ready to flash.

### Step 3: Pick `litetx_t8l.bin` and Flash

1. Click the file box (or drag and drop) to select `litetx_t8l.bin`.
2. Make sure the green **Firmware file ready** badge appears.
3. Leave **Reboot radio automatically after flashing** checked.
4. Click **Flash Firmware** and choose the radio's COM port in the browser popup.
5. Wait until the progress bar reaches 100% — the radio restarts automatically.

### Step 4: Next Steps

Continue to [2. First Boot & Connecting](/guide/getting-started) to connect to the WebUI and calibrate your sticks.

## Going Back to Official RadioMaster Firmware

To return to stock RadioMaster firmware, open **Firmware Flasher** and flash an official RadioMaster `.bin` file using the exact same steps above.
