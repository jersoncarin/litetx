# 5. Switches, Buttons & LEDs

## Physical Switches (`Switches → Physical Switches`)

Switch behavior is configured **per model**:

| Switch | Default Channel | Hardware Type | Configurable Modes |
|---|---|---|---|
| **SE** | `CH5` | Push-to-lock button | Always `2-POS (push-lock)` |
| **SA** | `CH6` | Momentary button | **Single** (default), Click, Double, Hold |
| **SB** | `CH7` | 3-position lever | **3-POS** (default) or 2-POS |
| **SC** | `CH8` | 3-position lever | **3-POS** (default) or 2-POS |
| **SD** | `CH9` | Momentary button | **Single** (default), Click, Double, Hold |

### SA & SD Button Modes
- **Single (Default):** Press once to latch ON (2 beeps), press again to latch OFF (1 beep). Latched states are saved on clean power-off.
- **Click:** Momentary — ON only while held down.
- **Double:** Double-click to toggle ON/OFF.
- **Hold:** Hold for `1 second` to toggle ON/OFF.

## Logical Switches (`Switches → Logical Switches`)

Create up to **8 virtual switches (`L1` – `L8`)** that can be used anywhere a normal switch or source is accepted:

- **Comparisons (`a > x`, `a < x`, `|a| > x`):** Compare any source (stick, channel, input, or **`VBAT`** in millivolts) against a threshold.
  - *Example:* Set `L1` to `a < x`, `V1 = VBAT`, `V2 = 7200` to trigger a custom Special Function alert whenever the radio battery drops below `7.20 V`.
- **Logic (`AND`, `OR`, `XOR`):** Combine two switches (including inverted `!` switches).
- **Sticky:** Turns ON when `V1` activates and stays ON until `V2` activates.
- **AND Switch:** Optional extra switch condition that must also be active.

## Special Functions (`Switches → Special Functions`)

Assign up to **8 switch-triggered actions (`SF1` – `SF8`)** per model:

| Function | Behavior |
|---|---|
| **Override Channel** | Forces `CH1–CH16` to a fixed percentage while the switch is active (great for a throttle cut). |
| **Play Beep** | Plays 1, 2, or 4 beeps when the switch turns on. |
| **RF Power** | Forces internal RF Off or On while the switch is active (restores global RF setting when turned off). |
| **Reset Trims** | Zeroes all 4 trims of the active model when triggered. |
| **ELRS Finder** | Runs the lost-model ELRS Finder while the switch is active. |
| **Radio Action** | Runs any button action (Next/Prev Model, Bind, WiFi, Toggle RF, ELRS Finder, **Save Last Coordinates**, Mute, LED Mode, etc.) when the switch turns on. |

## M & Power Buttons (`Switches → Buttons & LEDs`)

All button shortcuts are global (shared across models) and fully customizable. Here are the **built-in defaults**:

| Button Gesture | Default Action |
|---|---|
| **M Short Click** | **ELRS Finder** (toggle on / off) |
| **M Double Click** | None |
| **M Long Hold (2 s)** | **ELRS Bind** |
| **Power Short Click** | None |
| **Power Double Click** | **Mute Buzzer** |
| **M + Power Combo** | **Toggle RF On / Off** |
| **Power On / Off Hold** | **1.5 Seconds** |

## LED Bar Display (`Switches → Buttons & LEDs`)

Choose what the 4 bar LEDs display during normal operation:

- **Battery Level (Default):** `1–4` LEDs based on 2S battery percentage.
- **Signal Strength:** `0–4` LEDs based on live ELRS Link Quality (LQ).
- **Active Model:** Lights `1–4` LEDs for Model 1–4+ (useful if you switch models with a button shortcut).
