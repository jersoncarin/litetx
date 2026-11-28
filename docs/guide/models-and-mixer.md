# 4. Models, Mixes & Outputs

LiteTX stores **10 independent models** (`M1` – `M10`) and runs a full 16-channel mixer pipeline:

`Sticks & Switches` → **`Inputs (I1–I8)`** → **`Mixes (CH1–CH16)`** → **`Outputs (Limits & Failsafe)`** → `ELRS / USB HID`

## Managing Models (`Model → Models`)

- Pick any of the **10 model slots** (`M1` – `M10`), rename the active model, change its **Stick Mode** (1–4), or **Reset** a slot back to defaults.
- **Model 1** defaults to a standard AETR quadcopter layout (`CH1–CH4 = AETR`, `CH5 = SE`, `CH6 = SA`, `CH7 = SB`, `CH8 = SC`, `CH9 = SD`, `CH10 = S1`).
- **Model 2** defaults to a flying-wing elevon mix on `CH1` / `CH2`.

## AUTO Switch & Source Detection

Every **Switch** and **Source** dropdown in **Inputs**, **Mixes**, **Logical Switches**, and **Special Functions** includes **`AUTO`** at the top:

1. Open any Switch or Source dropdown and choose **`AUTO`**.
2. The box highlights blue (`Flick switch…` or `Move stick / switch…`).
3. Flick the switch or move the stick on your radio — the WebUI detects it immediately and fills in the exact switch position (e.g. `SB↓`, `SA on`) or stick/input source.
4. Press **Esc** or select any manual option to cancel.

## Inputs (`Model → Inputs`)

Inputs (`I1` – `I8`, up to 16 lines total) shape raw sticks and `S1` before they reach the mixer:

- **Dual Rates / Expo:** Add multiple lines on the same destination input (e.g. `I1:Ail`) with different weights/expos and assign a **Switch** condition to each line. The **first active line** wins.
- **Curve:** Choose **Expo** (cubic expo curve) or a custom 5-point curve (`CV1` – `CV8`).
- **Trim:** Tick **Trim** to include stick trims on that input line.

## Mixes (`Model → Mixes`)

Mixes (`CH1` – `CH16`, up to 24 lines total) combine inputs, switches, logical switches, or other channels into final channel values:

- **Multiplex (`Add`, `Multiply`, `Replace`):** Controls how multiple active lines on the same channel combine from top to bottom.
- **Slow Up / Slow Down:** Smoothly slews a channel over `0.2 s` to `10.0 s` (great for flaps, retracts, or camera gimbals).
- **Midtone Beep:** Beeps once when that mix crosses center (`0%`), enabled by default on `CH10` (`S1` wheel).

## Delta Wing / V-Tail Wizard (`Model → Delta / V-Tail`)

Flying a wing or V-tail airplane? You don't have to hand-enter elevon mixes:

1. Open **Model → Delta / V-Tail**.
2. Select **Delta Wing (Elevon)** or **V-Tail Mix**.
3. Assign your **Left** and **Right** servo channels (`CH1` – `CH10`), toggle **NOR / REV** if a control surface moves the wrong way, and adjust **Mix Weight %** (default `50%`).
4. Verify movement on the live animated aircraft preview using your real sticks.
5. Click **Apply to Mixes** — it writes clean standard mixer lines directly to your model (using zero extra radio RAM).

## Curves (`Model → Curves`)

Configure up to **8 custom 5-point curves** (`CV1` – `CV8`) with points at `-100%`, `-50%`, `0%`, `+50%`, and `+100%`, then select them on any Input or Mix line.

## Outputs (`Model → Outputs`)

Fine-tune each servo / channel (`CH1` – `CH16`):

- **Subtrim:** Center adjustment (`-50.0%` to `+50.0%`).
- **Min / Max Limits:** Travel endpoints (`-125%` to `+125%`).
- **Direction:** `Normal` or `Reverse`.
- **Failsafe:** Output position held during stick calibration (`-100%` on `CH3` throttle by default).

## Startup Warnings (`Model → Startup Warnings`)

Protect yourself from accidental arming or spinning props on power-on or model switch:

- **Throttle Idle:** Holds RF and USB HID output until the throttle stick (or chosen channel) is at or below the threshold (default `-90%`).
- **Switch Checks:** Require any switch (`SA` – `SE`) to be in a specific position before RF starts.
- While a warning is active, all 4 LEDs blink and the radio beeps once per second until every check clears.
