import { APP_VERSION } from './constants';

export class SerialTimeoutError extends Error {
  constructor(message: string) {
    super(message);
    this.name = 'SerialTimeoutError';
  }
}

/* Radio firmware and this configurator use different settings layouts */
export class FirmwareMismatchError extends Error {
  radioIsOlder: boolean;
  radioVersion: string;
  constructor(radioIsOlder: boolean, radioVersion: string) {
    super('Firmware and configurator versions do not match.');
    this.name = 'FirmwareMismatchError';
    this.radioIsOlder = radioIsOlder;
    this.radioVersion = radioVersion;
  }
}

export function errorMessage(err: unknown): string {
  return err instanceof Error ? err.message : String(err);
}

/* Turns a WebSerial connect failure into an actionable user message.
 * stage: 'select' = browser port chooser, 'open' = opening port, 'sync' = initial handshake. */
export function friendlySerialError(err: unknown, stage: 'select' | 'open' | 'sync'): string {
  const name = err instanceof Error ? err.name : '';
  const msg = errorMessage(err);

  if (stage === 'select') {
    if (name === 'NotFoundError') {
      return (
        'No COM port selected. Click Connect again and pick your radio in the list. ' +
        'If it is not listed, check the USB cable and that the radio is on in VCP mode ' +
        '(hold M while switching on). If you just plugged it in, wait a few seconds and try again.'
      );
    }
    if (name === 'NotAllowedError' || name === 'SecurityError') {
      return (
        'The browser blocked access to the serial port. Allow it when asked, and use Chrome or Edge ' + 'on a computer.'
      );
    }
    return `Could not open the COM port list: ${msg}`;
  }

  if (stage === 'open') {
    if (name === 'InvalidStateError') {
      return 'This COM port is already open, maybe in another tab or program. Close it there and try again.';
    }
    return (
      'Could not open the COM port. Close any other program or tab using it (serial monitor, another ' +
      'configurator), then unplug the radio, plug it back in and try again.'
    );
  }

  /* sync */
  if (err instanceof FirmwareMismatchError) {
    if (err.radioIsOlder) {
      const fw = err.radioVersion ? `firmware ${err.radioVersion}` : 'an older firmware';
      return (
        `Your radio is running ${fw}, which is older than this configurator (v${APP_VERSION}). ` +
        'Click "Firmware Flasher" below to update your radio to the latest LiteTX release, then connect again. ' +
        'Your models and settings will be kept.'
      );
    }
    const fw = err.radioVersion ? `firmware ${err.radioVersion}` : 'a newer firmware';
    return (
      `Your radio is running ${fw}, which is newer than this configurator (v${APP_VERSION}). ` +
      'Hard-refresh this page (Ctrl+F5) to load the latest configurator, then connect again.'
    );
  }
  if (err instanceof SerialTimeoutError || /timeout/i.test(msg)) {
    return (
      'The radio did not answer. Make sure it is switched on in VCP mode (hold M while switching on), ' +
      "not in HID joystick mode, and that you picked the radio's COM port. If it is in ELRS Passthrough, " +
      'hold Power for 3 s to exit it first.'
    );
  }
  if (/closed/i.test(msg)) {
    return 'The radio was disconnected while connecting. Check the USB cable and try again.';
  }
  return `The radio did not answer correctly: ${msg}`;
}
