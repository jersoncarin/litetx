# 2. First Boot & Connecting

## Turning the Radio On and Off

- **Power On:** Hold the **Power** button for **1.5 seconds** (default). The 4 LEDs count up `1 → 2 → 3 → 4`, followed by a short beep.
- **Power Off:** While running, hold the **Power** button for **1.5 seconds**. The 4 LEDs count down `4 → 3 → 2 → 1 → 0`, save any unsaved changes to flash, and power off.
- Releasing the Power button early cancels turning on or off.

::: tip Power Hold Time
You can change the Power On / Off hold duration (1.5 s to 5 s) under **Switches → Buttons & LEDs**.
:::

## Two USB Modes: Simulator (HID) vs Configurator (VCP)

LiteTX picks the USB mode based on whether you hold the **`M`** button while turning the radio on:

| How You Power On | USB Mode | What It Does |
|---|---|---|
| Hold **Power** only | **USB HID Joystick** | Plug into a PC and fly FPV simulators (Liftoff, VelociDrone, Uncrashed, etc.). Internal ELRS RF also works normally. |
| Hold **`M` + Power** | **USB VCP (COM Port)** | Connects to the **LiteTX WebUI** for live configuration, backups, and ELRS Passthrough. |

## Connecting to the WebUI

1. Turn on the radio in **VCP mode** (hold **`M`** while holding **Power** until it beeps).
2. Connect the USB-C cable to your computer.
3. Open the **LiteTX WebUI** in Chrome or Edge and click **Connect**.
4. Select your radio's COM port in the browser popup.
5. The radio beeps once when connected and loads your live channels, models, and ELRS settings.

## Live Editing & Saving Changes

Every setting you change in the WebUI is sent to the radio **immediately** so you can test mixes, trims, and switches live on your bench.

- While changes exist only in RAM, an **`Unsaved Changes`** pill appears in the header.
- Click **Save changes** in the header to write them to flash (1 beep confirms data was written).
- A clean **Power Off** also saves any pending changes automatically.
- Pulling the battery without saving loses unsaved RAM changes.

## Guided Walkthrough

The first time the WebUI connects to the radio, it starts a short walkthrough of every page. Use **Next** and **Back** to move through the steps, or **Skip walkthrough** to close it. The walkthrough only runs while the radio is connected.

To open it again later, click **Walkthrough** in the radio header next to **Save changes**.

## Reading the LEDs

The T8L has **4 main bar LEDs** and **2 trim LEDs** (left / right stick):

| Radio State | 4 Bar LEDs | Trim LEDs |
|---|---|---|
| Off + plugged into USB (charging) | Animated charging sweep | Off |
| Off + plugged into USB (full) | All 4 solid | Off |
| Turning on / off | Countdown `1→4` / `4→0` | Off |
| Startup warning active | All 4 blink (with 1 beep/sec) | Trim state |
| Calibrating | All 6 LEDs blink | Blink |
| ELRS Finder active | 1–4 LEDs flash with signal (all 4 blink slowly if no link) | Trim state |
| Normal running | Battery Level (default), Signal Strength, or Active Model | On if that stick has non-zero trim |

::: info Battery Level LEDs (Default)
- **4 LEDs:** 75% – 100%
- **3 LEDs:** 50% – 74%
- **2 LEDs:** 25% – 49%
- **1 LED:** Below 25%
:::
