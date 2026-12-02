# 6. ELRS, Telemetry & Finder

LiteTX controls the T8L's built-in **ExpressLRS** module directly with live telemetry, lost-model recovery, and full parameter access.

## Binding a Receiver

You can start ExpressLRS Binding in two ways:

- **From the radio (default shortcut):** Hold the **`M`** button for **2 seconds**.
- **From the WebUI:** Open **RF Settings → RF Module**, find **Bind**, and click **Start**.

*(If you use an ExpressLRS Binding Phrase, your receiver connects automatically without pressing Bind.)*

## ELRS Settings & Firmware Version (`RF Settings → RF Module`)

LiteTX works with both **ExpressLRS 3.x and 4.x** modules. When RF is **ON**, the radio connects to the ELRS module automatically and plays **2 short beeps** once the module is ready (no beep plays when RF is OFF):

- **RF Toggle:** Turns the RF module ON or OFF globally (also mapped to **`M + Power`** by default).
- **Receiver / Model ID (`0–63`):** Saved **per model**. Each model slot can have its own Model Match ID and ExpressLRS profile (Packet Rate, Telem Ratio, Switch Mode, TX Power, Dynamic Power).
- **TX Params / RX Params:** Switch between your transmitter module and a connected receiver. The ExpressLRS firmware version (e.g. `v3.5.x` or `v4.0.x`) appears right next to the device name.
- **Enable WiFi:** Starts WiFi mode on the ELRS module so you can open its web interface (`10.0.0.1`).

## ELRS Finder — Lost-Model Locator

Use **ELRS Finder** to walk straight toward a downed aircraft using live signal strength (Geiger-counter style):

- **Start / Stop:**
  - Press **`M` Short Click** on the radio (default), OR
  - Flip a switch assigned to **ELRS Finder** under Special Functions, OR
  - Open **RF Settings → ELRS Finder** and click **Start Finder**.
- **While connected to the model:**
  - Beeps and `1–4` bar LEDs flash **faster** as you get closer (`1.2 s` apart when far, up to rapid beeps when right beside the model).
  - Adjust **Far dBm** (default `-110 dBm`) and **Near dBm** (default `-40 dBm`) in the WebUI to match your flying spot.
- **When disconnected / no link:**
  - **All 4 bar LEDs blink slowly** with a slow beep so you know right away there is no link yet, until the signal comes back or you turn Finder off.

## Last Saved GPS Coordinates (Crash Recovery)

If your aircraft has a GPS module, LiteTX lets you capture its last known location right on the radio so you can retrieve it later in the WebUI:

1. Assign **Save Last Coordinates** to any button shortcut (**Switches → Buttons & LEDs**) or to a switch via **Special Functions → Radio Action**.
2. Trigger that button or switch whenever you have a valid GPS fix — or even right after a crash once the link drops (the radio remembers the last received GPS fix in memory until power-off).
   - **Valid GPS fix:** Saves the coordinates (latitude, longitude, altitude, satellites) and plays a **double confirmation beep**. They are written to radio storage automatically when you power off, just like your settings.
   - **No GPS / no valid fix:** Plays a **long error beep** and leaves any previously saved coordinates untouched.
3. Connect the radio to the WebUI and open **RF Settings → ELRS Finder** to view **Last Saved GPS Coordinates**:
   - **Copy:** Copies `latitude, longitude` to your clipboard.
   - **Open Map:** Opens the exact spot in **Google Maps**.
   - **Clear:** Removes the saved coordinates from the radio.

## Live Telemetry (`Telemetry`)

Open the **Telemetry** tab right after **RF Settings** to monitor live ExpressLRS sensors from your bound receiver and flight controller:

- **Summary Dashboard:** Live **RF Link** (LQ %, RSSI, SNR, TX power, active antenna), **Aircraft Battery** (voltage, current, mAh used, %), **Attitude** (live artificial horizon with pitch, roll, yaw, and flight mode), and **GPS & Altitude** (satellites, altitude, speed, heading, vario, and one-click **Copy GPS**).
- **Sensor Table:** Shows every sensor your aircraft is actively sending (`1RSS`, `2RSS`, `RQly`, `RSNR`, `TRSS`, `TQly`, `TPWR`, `RxBt`, `Curr`, `Capa`, `Bat%`, `FM`, `Ptch`, `Roll`, `Yaw`, `GPS`, `GSpd`, `Hdg`, `Alt`, `BAlt`, `VSpd`, `Sats`) with live **Min / Max** tracking in the browser.
- **Reset Min/Max** clears browser-recorded highs and lows for a fresh test; **Clear** resets the live discovered sensor list when switching aircraft. Live telemetry stays in memory only and never wears down radio storage.

## Updating the Built-In ELRS Module (Passthrough)

You can update the T8L's ExpressLRS module over USB-C using **ExpressLRS Configurator**:

1. Connect your radio to the **LiteTX WebUI** in USB VCP mode (hold **`M` + Power**) with **RF ON**.
2. Go to **System → Backup & DFU** and click **Start Passthrough**.
3. Click **Disconnect** in the WebUI to free the COM port.
4. Open **ExpressLRS Configurator**, pick the **RadioMaster T8L** target with **EdgeTXPassthrough** / **UART**, choose the radio's COM port, and click **Flash**.
5. When flashing finishes, **hold the `Power` button for 3 seconds** to exit Passthrough and restart the ELRS module normally.
