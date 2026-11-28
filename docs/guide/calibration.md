# 3. Stick & Pot Calibration

After flashing LiteTX for the first time, calibrate your gimbals and the **S1** wheel so every stick centers cleanly at `0%` and reaches full `-100%` / `+100%` smoothly.

::: info Safe While Calibrating
While calibration is active, all output channels are locked to their **failsafe values** (throttle at `-100%`) so a nearby model will not react while you move the sticks.
:::

## How to Calibrate in the WebUI

1. Connect your radio to the WebUI (VCP mode: hold **`M` + Power**).
2. Open **System → Sticks & Calibration**.
3. Click **Start Calibration** (all 6 LEDs on the radio begin blinking).
4. Move **both gimbals** smoothly to all corners and edges (full up, down, left, right).
5. Turn the **S1** wheel fully from one end to the other.
6. Release both sticks so they rest at **center** (center the throttle stick too).
7. Click **Save Calibration** and keep your hands off the sticks for a moment while centers are sampled.
8. Click **Save changes** in the header (or power off cleanly) to save the calibration permanently to flash.

If you want to abort without changing your old calibration, click **Cancel**. To return to built-in default values, click **Reset Calibration**.

## Stick Modes (Mode 1 – Mode 4)

Each model has its own **Stick Mode** (default **Mode 2**), selectable in **Model → Models**:

| Mode | Left Stick (Vertical / Horizontal) | Right Stick (Vertical / Horizontal) |
|---|---|---|
| **Mode 1** | Elevator / Rudder | Throttle / Aileron |
| **Mode 2** (Default) | Throttle / Rudder | Elevator / Aileron |
| **Mode 3** | Elevator / Aileron | Throttle / Rudder |
| **Mode 4** | Throttle / Aileron | Elevator / Rudder |

## Stick ADC Filter

Under **System → Sticks & Calibration → Stick Filter**, you can tune how stick readings are smoothed:

- **ON (Default: window `8`):** Averages the last `2–10` millisecond readings with a small deadband so resting sticks stay rock-steady without jitter.
- **OFF:** Uses every raw ADC reading with zero averaging for minimum latency.

*(Battery voltage uses its own separate ~1-second low-pass filter and deadband, so RF bursts and USB charging ripple will not make the battery readout jitter.)*

## Trims

The two trim keypads beside the gimbals adjust trim on the corresponding physical stick (following the active Stick Mode):

- **Step size:** `0.4%` per press (repeats every `200 ms` while held), range `±30%`.
- **Center stop:** When trimming back across `0%`, the trim pauses at `0%` with a higher-pitched center beep.
- **Reset stick trims:** Press both trim keys on a stick together to zero that stick's trims.
- The **Trim LED** below a stick lights up whenever either axis on that stick has non-zero trim.
