# 7. Backup, Alarms & Troubleshooting

## Settings Backup & Restore (`System → Backup & DFU`)

Keep a backup before updating firmware or making major changes:

- **Export `.bin`:** Saves all your settings into one backup file (`litetx-settings-YYYY-MM-DD.bin`), including:
  - Stick & S1 wheel calibration
  - Global settings (buttons, LED mode, alarms, buzzer, stick filter, RF on/off, finder range)
  - All **10 model slots** (inputs, mixes, curves, outputs, trims, logical switches, special functions, warnings, Receiver IDs)
- **Import `.bin`:** Checks the backup file for errors, restores all 10 models and settings to your radio, and saves them automatically.

::: tip Restoring on a Different Radio
Stick calibration matches each individual radio's gimbals. If you load a backup onto a *different* T8L, run [Stick Calibration](/guide/calibration) afterward.
:::

## Sound & Alarms (`System → Sound` & `System → Alarms`)

- **Sound:** Mute or unmute the buzzer, adjust volume (`1–100%`), and toggle Mix Midtone Beeps.
- **Low Battery Alarm:** Beeps when the radio battery stays below your voltage threshold (default `6.80 V`) for 2 seconds and repeats at your chosen interval.
  - **Safety:** The low-battery alarm **only warns you** — it never turns off the radio while you are flying.
  - Automatically silenced while plugged in and charging.
- **RF Link Alarm:** Beeps when the receiver connects and when an active link drops (silenced while ELRS Finder is running).

## Live Status Indicators in the WebUI

The WebUI header and **System → Backup & DFU → Radio Info** show your live radio diagnostics when connected:

- **`FW vX.X.X` / Radio Info** — Shows the LiteTX firmware version installed on your radio, the Web Configurator version, hardware target (`T8L`), and last boot cause.

- **`Beep: <Reason>`** — Shows what caused the last beep (such as `System`, `Trim`, `Mix Midtone`, `Switch`, `Low Battery`, `RF Link`, or `Finder`). If your radio beeps unexpectedly, check here to see why immediately.
- **`Boot:` / `⚠ Last reset:`** — Shows how the radio last started:
  - Normal starts show **`Power-On`** or **`Software Reboot`**.
  - Unexpected restarts show a warning banner (such as **`Watchdog`** if the radio froze, **`Brownout`** on a power dip, or **`CPU Fault`**).

## Troubleshooting

### Browser does not show my radio's COM port
- Make sure you powered on in **USB VCP mode** (hold **`M`** while holding **Power**). Powering on normally enters USB Simulator (HID) mode instead.
- Try a different **USB-C data cable** (many thin USB-C cables are charge-only).
- Close any other app using the port (ExpressLRS Configurator, Betaflight, or another browser tab).
- Use **Google Chrome** or **Microsoft Edge** on Windows, macOS, or Linux.

### WebUI says "no response" after using ELRS Passthrough
- The radio is still in **ELRS Passthrough** mode.
- **Hold the `Power` button for 3 seconds** to exit Passthrough, then click **Connect** again.

### Radio turns on, all 4 LEDs blink, and it beeps every second
- A **Startup Warning** is holding RF output (throttle is above `-90%` or a checked switch is out of position).
- Lower the throttle stick and return switches to their safe positions — RF starts automatically as soon as everything clears.

### "ELRS module not responding"
- Go to **RF Settings → RF Module** and switch **RF** back **ON** (or press **`M + Power`**).
- If you just finished flashing the ELRS module over Passthrough, power-cycle the radio once cleanly.
- **Recovery (wrong serial pins / silent ELRS module):** Open **System → Backup & DFU** and turn on **Force RF Power (Recovery)**. This keeps the internal ELRS module powered ON even when RF is set to OFF and disables silent-module auto-shutoff, so you can wait 60 seconds for the module's `ExpressLRS TX` WiFi hotspot to fix its settings or start **ELRS Passthrough** to reflash it. This override is temporary and resets automatically when you power off or reboot.

### "Your radio is running firmware vX.X.X, which is older/newer than this configurator"
- The radio firmware and WebUI configurator are from different versions.
- If your **radio is older**, click **Firmware Flasher** right on the connect screen, flash the latest `litetx_t8l.bin`, then connect again (your models and settings are kept automatically).
- If the **configurator is older**, hard-refresh the browser page (**`Ctrl + F5`**) to load the latest version.

### Radio won't boot after a failed flash
- Unplug USB, hold **`SA + SD + M + Power`** for ~1 second while plugging in USB, then re-flash `litetx_t8l.bin` using **Firmware Flasher**.
