import { PageId } from './lib/types';

export type WalkthroughTarget = { selector: string } | { panelTitle: string };

export interface WalkthroughStep {
  title: string;
  body: string;
  page?: PageId;
  target?: WalkthroughTarget;
  /** Show the card to the right of the target instead of below or above it. */
  popoverRight?: boolean;
}

const WALKTHROUGH_SEEN_KEY = 'ltx_walkthrough_seen_v1';

export function walkthroughSeen(): boolean {
  try {
    return window.localStorage.getItem(WALKTHROUGH_SEEN_KEY) === '1';
  } catch {
    return false;
  }
}

export function markWalkthroughSeen(): void {
  try {
    window.localStorage.setItem(WALKTHROUGH_SEEN_KEY, '1');
  } catch {
    // Storage can be unavailable; then the walkthrough opens again on the next connection.
  }
}

export const WALKTHROUGH_STEPS: WalkthroughStep[] = [
  {
    title: 'Welcome to LiteTX',
    body: 'Welcome to the LiteTX Web Configurator. This page controls your RadioMaster T8L over USB in VCP mode. Each change goes to the radio immediately. The change stays in RAM until you click Save changes or power off the radio in the normal way. Click Next to walk through all pages. Click Skip walkthrough to close the walkthrough. The Esc key also closes it.',
  },
  {
    title: 'Top bar',
    body: 'The top bar has three parts. On the left is the LiteTX logo. In the middle are the six sections: Channels, Model, Switches, RF Settings, Telemetry and System. On the right is the live link status and the battery status.',
    target: { selector: '#device-info-bar' },
  },
  {
    title: 'Link and battery status',
    body: 'The signal bars show the ExpressLRS link. The text gives the RSSI in dBm and the link quality (LQ) in percent. The bars show No Link when the receiver is off or out of range. The battery icon shows the radio battery voltage and charge level.',
    target: { selector: '.status-right' },
  },
  {
    title: 'Six sections',
    body: 'Each top button opens one section. Most sections have a side menu with their pages. The side menu remembers the last page that you opened in each section. The walkthrough opens all sections in this order: Channels, Model, Switches, RF Settings, Telemetry, System.',
    target: { selector: '.menu-section' },
  },
  {
    title: 'Radio status header',
    body: 'This header shows the active model name, the stick mode and the firmware version. It also shows the RF state: ON or OFF. The Boot pill gives the cause of the last start. The Beep pill gives the cause of the last beep. The orange Unsaved Changes pill appears when RAM and flash have different settings.',
    target: { selector: '.edgetx-screen' },
  },
  {
    title: 'LED mirror',
    body: 'These four dots copy the four bar LEDs on the radio. The TRIM dots copy the two trim LEDs, one for each stick. You can set the function of the bar LEDs in Switches > Buttons & LEDs: battery level, signal strength or active model.',
    target: { selector: '.etx-leds' },
  },
  {
    title: 'Save changes and Disconnect',
    body: 'Click Save changes to write the settings from RAM to the radio flash. The radio beeps one time when the write is complete. Click Disconnect to close the USB VCP session. A normal power-off also saves all pending changes.',
    target: { selector: '.etx-actions' },
  },
  {
    title: 'Channel monitor (CH1 to CH16)',
    body: 'This grid shows the live output of all 16 channels. Each channel shows a pulse width in microseconds and a percentage. The range is 988 to 2012 microseconds. The value 1500 is the centre. Move the sticks and flip the switches. The bars change in real time. A trim moves the centre of its channel.',
    page: 'channels',
    target: { selector: '.ch-grid' },
  },
  {
    title: 'Switches and trims (live)',
    body: 'These cards show the state of the five switches: SE, SA, SB, SC and SD on channels 5 to 9. Two-position controls show ON or OFF. The three-position levers show UP, MID or DOWN. The cards at the bottom show the four trims: Ail, Ele, Thr and Rud. Use - and + to change a trim, or click 0 to reset it.',
    page: 'channels',
    target: { selector: '.switches-bar' },
  },
  {
    title: 'Model section: side menu',
    body: 'The Model section contains all settings for one aircraft. The side menu has these pages: Models, Inputs, Mixes, Delta / V-Tail, Outputs, Curves and Startup Warnings. Click a page name on the left to open it. The walkthrough visits each page in this order.',
    page: 'models',
    target: { selector: '.side-menu' },
    popoverRight: true,
  },
  {
    title: 'Models: name and stick mode',
    body: 'Use this page to set the model name and the stick mode. The name can have up to 15 characters. Mode 1 to Mode 4 sets which stick controls throttle and yaw. Mode 2 is the common layout: the left stick controls throttle and yaw, and the right stick controls pitch and roll. The changes apply to the active model.',
    page: 'models',
    target: { selector: '.side-content .section-header' },
  },
  {
    title: 'Ten model slots',
    body: 'The radio has 10 model memories, M1 to M10. Click Select to make a slot the active model. Click Reset to return one slot to its default settings. Reset does not change other slots. Reset does not change the radio calibration.',
    page: 'models',
    target: { selector: '.side-content .ltx-table' },
  },
  {
    title: 'Inputs',
    body: 'Inputs are the link between a stick and a channel function. The inputs are I1:Ail, I2:Ele, I3:Thr, I4:Rud, I5:S1 and I6 to I8. For each line you can set the source, weight, offset, expo, curve and switch. You can also enable or disable trim for that line. Click + Line to add a second line to the same input and set dual rates. The first line with a closed switch is the active line.',
    page: 'inputs',
    target: { selector: '.side-content .ltx-table' },
  },
  {
    title: 'Mixes (CH1 to CH16)',
    body: 'The mixer builds the 16 output channels from the inputs. Each mixer line has a channel, source, weight, offset, expo, curve and switch. It also has a multiplex mode: Add, Multiply or Replace. Slow up and Slow down set the servo speed. Midtone enables the centre beep. Each model can have up to 24 mixer lines.',
    page: 'mixer',
    target: { selector: '.side-content .ltx-table' },
  },
  {
    title: 'Delta and V-tail wizard',
    body: 'This wizard sets the mix for a flying wing or a V-tail aircraft. Select the aircraft mix type: V-Tail Mix or Delta Wing (Elevon). Set the weight and the direction of each servo. The live preview shows the control surface response. Click Apply to Mixes to add the mixer lines. Click Restore Standard to return to the default mix.',
    page: 'wingmix',
    target: { selector: '.side-content .section-header' },
  },
  {
    title: 'Outputs (CH1 to CH16)',
    body: 'The output stage is the last step before the signal goes to the RF module. For each channel you can set subtrim, minimum, maximum and direction (reverse). Subtrim steps are 0.1 percent. The Live Output column shows the value that the radio sends.',
    page: 'outputs',
    target: { selector: '.side-content .ltx-table' },
  },
  {
    title: '5-point curves (CV1 to CV8)',
    body: 'The radio has eight custom curves, CV1 to CV8. Select a curve in the list. Set its five points: -100%, -50%, 0%, +50% and +100%. An input line or a mixer line can use a curve in place of expo.',
    page: 'curves',
    target: { selector: '.side-content .section-header' },
  },
  {
    title: 'Startup warnings',
    body: 'The radio checks these conditions each time it starts. Throttle Idle requires the throttle stick at the low position. The switch rows (SE, SA, SB, SC, SD) require the selected switches in the safe position. If a check fails, the radio holds RF off. It also blinks all four LEDs and beeps one time per second until the condition is clear.',
    page: 'warnings',
    target: { panelTitle: 'Startup Warnings' },
  },
  {
    title: 'Physical switches',
    body: 'This page sets the behaviour of each physical switch. SE is a push-lock switch and always has two positions. SA and SD are momentary buttons. You can set them to Click, Single, Double or Hold. SB and SC are three-position levers. You can change them to 2-POS (two positions).',
    page: 'switches',
    target: { panelTitle: 'Physical Switches' },
  },
  {
    title: 'Logical switches (L1 to L8)',
    body: 'Logical switches are virtual switches built from conditions. A condition compares a source with a value: a > x, a < x, |a| > x, a ~ x or a !~ x. You can combine conditions with AND, OR, XOR or Sticky. You can also add an AND switch, a delay and a duration. Use logical switches in Special Functions or in the mixer.',
    page: 'logical',
    target: { panelTitle: 'Logical Switches' },
  },
  {
    title: 'Special functions (SF1 to SF8)',
    body: 'A special function runs an action when its switch condition is true. The available actions are: Override Channel, Play Beep, RF Power, Reset Trims, ELRS Finder and Radio Action. Reset Trims sets all trims of the model to zero. Radio Action includes bind, WiFi, finder and mute. For Play Beep you can set the beep count and repeat behaviour.',
    page: 'specialfn',
    target: { selector: '.side-content .ltx-table' },
  },
  {
    title: 'Buttons and LEDs',
    body: 'This page remaps the M and Power buttons. You can set the action for M short click, M double click, Power short click, Power double click and the M + Power combo. M long hold has its own action and duration. Power hold time sets how long you must hold Power to switch the radio on or off. LED Mode sets the function of the four bar LEDs: Battery Level, Signal Strength or Active Model.',
    page: 'buttons',
    target: { panelTitle: 'Programmable M & Power Buttons' },
  },
  {
    title: 'RF module',
    body: 'The RF switch turns the internal ExpressLRS module on or off. Receiver / Model ID gives each model its own ID from 0 to 63. A receiver with Model Match enabled then accepts only the matching model. When RF is on, the panel below shows the live ExpressLRS settings from the module, for example TX power and packet rate.',
    page: 'elrs',
    target: { selector: '.side-content .section-header' },
  },
  {
    title: 'ELRS Finder',
    body: 'ELRS Finder helps you find a lost model by signal strength. Click Start to begin. The radio beeps faster as the signal gets stronger. Far sets the signal level for the slowest beep. Near sets the level for the fastest beep. The LEDs also show the signal level. RF must be on. You can also start the finder from a button shortcut or a special function.',
    page: 'finder',
    target: { panelTitle: 'ELRS Finder' },
  },
  {
    title: 'Last saved GPS coordinates',
    body: 'This panel shows the GPS position saved by the Save Last Coordinates action. Use Copy to copy the coordinates to the clipboard. Use Clear to remove them from the radio. Paste the coordinates into a map app to walk to the model.',
    page: 'finder',
    target: { panelTitle: 'Last Saved GPS' },
  },
  {
    title: 'ELRS telemetry',
    body: 'When a receiver is connected, this page shows live telemetry. The RF Link tile shows LQ, RSSI, SNR and TX power. The Aircraft Battery tile shows voltage, current and used capacity. A GPS tile shows satellites and altitude. The sensor table shows each sensor with its minimum and maximum value. Click Reset Min/Max to clear the extremes. Click Clear to forget the discovered sensors.',
    page: 'telemetry',
    target: { selector: '.side-content .section-header' },
  },
  {
    title: 'Sound',
    body: 'Buzzer Audio turns the buzzer on or off. Buzzer Volume sets the loudness from 1 to 100 percent. Mix Midtone Beep enables the beep when a mix value crosses the centre.',
    page: 'sound',
    target: { panelTitle: 'Sound' },
  },
  {
    title: 'Sticks and calibration',
    body: 'Click Start Calibration to begin. Centre the sticks, move them to all ends and turn the S1 knob through its full range. Then save the result. Click Reset Calibration to load the built-in defaults. Do this if a stick no longer centres or gives wrong values. The Stick Filter section sets the ADC filter. The filter averages 2 to 10 readings to reduce jitter on a resting stick. The default window is 8.',
    page: 'calibration',
    target: { panelTitle: 'Stick Calibration' },
  },
  {
    title: 'Warning alarm',
    body: 'The Low Battery alarm warns you when the radio battery stays below a set voltage. You can set the threshold, the beep count and the repeat interval. The alarm only warns you. It does not switch the radio off. RF Link Lost / Back plays a beep pattern when the receiver link drops and when it comes back.',
    page: 'alarms',
    target: { panelTitle: 'Warning Alarm' },
  },
  {
    title: 'Radio info',
    body: 'This panel shows the firmware version, the configurator version, the hardware target (T8L) and the last boot cause. A normal boot cause is Power-On or Software Reboot. Other values, for example Watchdog or Brownout, mark an unexpected reset.',
    page: 'tools',
    target: { panelTitle: 'Radio Info' },
  },
  {
    title: 'Settings backup and restore',
    body: 'Click Export .bin to save a backup file. The backup contains the calibration, all global settings and all 10 models. Click Import .bin to load a backup and write it to flash. Always export a backup before a firmware update. Import it again after the update.',
    page: 'tools',
    target: { panelTitle: 'Settings Backup' },
  },
  {
    title: 'Recovery, passthrough and DFU',
    body: 'Force RF Power (Recovery) keeps the ELRS module on for troubleshooting. It resets on the next boot. ELRS Passthrough lets the ExpressLRS Configurator flash the RF module. Enter DFU & Flash reboots the radio into the bootloader and opens the Firmware Flasher. A firmware flash clears all saved settings. Other resets are smaller: one model (Models > Reset), calibration (Reset Calibration) or trims.',
    page: 'tools',
    target: { panelTitle: 'Recovery, Passthrough' },
  },
  {
    title: 'MSP logs',
    body: 'This panel lists the last 25 MSPv2 frames. The log shows frames sent to the radio and frames received from it, newest first. Use it to find the cause when the radio does not answer.',
    page: 'log',
    target: { panelTitle: 'MSP Logs' },
  },
  {
    title: 'Walkthrough complete',
    body: 'That is the end of the walkthrough. All pages of the configurator are covered. Press Finish to close it. To open the walkthrough again, click the Walkthrough button in the radio header.',
  },
];
