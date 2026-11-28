import { MSP2_LTX_ENTER_DFU, buildMspV2Request } from './litetxEngine';

/* WebSerial firmware flasher for the 24 KB T8L bootloader. */

const SOH = 0x01;
const STX = 0x02;
const EOT = 0x04;
const ACK = 0x06;
const NAK = 0x15;
const CAN = 0x18;
const CRC_C = 0x43;

const PACKET_128 = 128;
const PACKET_1024 = 1024;
const MAX_RETRY = 15;
const ACK_TIMEOUT_MS = 5000;

const T8L_APP_MIN = 0x08006000;
const T8L_APP_MAX = 0x08020000;
const T8L_RAM_MIN = 0x20000000;
const T8L_RAM_MAX = 0x20008000;
const T8L_MAX_IMAGE_BYTES = 104 * 1024; // 0x08006000..0x0801FFFF
const T8L_LITETX_SLOT_BYTES = 88 * 1024; // 0x08006000..0x0801BFFF (leaves settings at 0x0801C000)

const FACTORY_ENTER_DFU_CMD = new Uint8Array([0xa5, 0x66, 0x01, 0x0d, 0x0a]);

export interface WebSerialPortLike {
  open: (options: { baudRate: number }) => Promise<void>;
  close: () => Promise<void>;
  writable: WritableStream<Uint8Array> | null;
  readable: ReadableStream<Uint8Array> | null;
}

interface WebSerialNav {
  serial?: {
    requestPort: () => Promise<WebSerialPortLike>;
  };
}

export interface FirmwareValidation {
  ok: boolean;
  error?: string;
  warning?: string;
  size: number;
  initialSp: number;
  resetVector: number;
}

export interface FlashProgress {
  sent: number;
  total: number;
  packet: number;
  totalPackets: number;
}

export type FlashLogFn = (msg: string) => void;

export function isWebSerialAvailable(): boolean {
  const nav = navigator as unknown as WebSerialNav;
  return Boolean(nav.serial);
}

async function requestSerialPort(): Promise<WebSerialPortLike> {
  const nav = navigator as unknown as WebSerialNav;
  if (!nav.serial) {
    throw new Error('This browser cannot use USB serial ports. Use Chrome or Edge on a computer.');
  }
  return nav.serial.requestPort();
}

function sleep(ms: number): Promise<void> {
  return new Promise((resolve) => setTimeout(resolve, ms));
}

export function crc16Ccitt(buf: Uint8Array): number {
  let crc = 0;
  for (let i = 0; i < buf.length; i++) {
    crc ^= buf[i] << 8;
    for (let j = 0; j < 8; j++) {
      if ((crc & 0x8000) !== 0) {
        crc = ((crc << 1) ^ 0x1021) & 0xffff;
      } else {
        crc = (crc << 1) & 0xffff;
      }
    }
  }
  return crc & 0xffff;
}

/* Sanity check for a valid radio firmware image */
export function validateT8lFirmware(data: Uint8Array): FirmwareValidation {
  const size = data.length;
  if (size < 256) {
    return { ok: false, error: 'This file is too small to be a firmware image.', size, initialSp: 0, resetVector: 0 };
  }
  if (size > T8L_MAX_IMAGE_BYTES) {
    return {
      ok: false,
      error: 'This file is too large for the radio flash.',
      size,
      initialSp: 0,
      resetVector: 0,
    };
  }

  const dv = new DataView(data.buffer, data.byteOffset, data.byteLength);
  const initialSp = dv.getUint32(0, true);
  const resetVector = dv.getUint32(4, true);

  if (initialSp < T8L_RAM_MIN || initialSp > T8L_RAM_MAX || (initialSp & 3) !== 0) {
    return {
      ok: false,
      error: 'Not a valid firmware file (make sure you picked a firmware .bin, not a settings backup).',
      size,
      initialSp,
      resetVector,
    };
  }

  if ((resetVector & 1) === 0 || resetVector < T8L_APP_MIN || resetVector >= T8L_APP_MAX) {
    return {
      ok: false,
      error: 'Not a valid firmware update file (full flash dumps and bootloader images are not accepted).',
      size,
      initialSp,
      resetVector,
    };
  }

  const warning =
    size > T8L_LITETX_SLOT_BYTES
      ? 'Large firmware image (normal for stock factory firmware — this will clear saved LiteTX settings).'
      : undefined;

  return { ok: true, warning, size, initialSp, resetVector };
}

/* Reboots the radio into bootloader mode (works on both LiteTX and stock firmware). */
export async function sendEnterBootloader(log: FlashLogFn): Promise<void> {
  log('Select your radio COM port...');
  const port = await requestSerialPort();
  await port.open({ baudRate: 115200 });
  const writer = port.writable?.getWriter();
  try {
    if (!writer) throw new Error('Serial port is not writable.');
    log('Requesting bootloader mode...');
    await writer.write(buildMspV2Request(MSP2_LTX_ENTER_DFU));
    await sleep(150);
    try {
      await writer.write(FACTORY_ENTER_DFU_CMD);
      await sleep(150);
    } catch {
      // Port already dropped as LiteTX rebooted into bootloader
    }
    log('Reboot command sent. Wait a moment for the radio to re-appear on USB.');
  } finally {
    try {
      writer?.releaseLock();
    } catch {
      // Ignore lock release errors
    }
    try {
      await port.close();
    } catch {
      // Port often drops immediately as the radio resets
    }
  }
}

function sanitizeYmodemName(name: string): string {
  const ascii = name.replace(/[^\x20-\x7e]/g, '_').trim();
  const base = ascii.length > 0 ? ascii : 'firmware.bin';
  return base.slice(0, 64);
}

/* Active bootloader port session: keeps the WebSerial handle open across handshake, YMODEM and exit */
export class T8lBootloaderSession {
  private port: WebSerialPortLike;
  private reader: ReadableStreamDefaultReader<Uint8Array> | null = null;
  private writer: WritableStreamDefaultWriter<Uint8Array> | null = null;
  private rxBuf: number[] = [];
  private closed = false;
  private readLoopDone: Promise<void> = Promise.resolve();

  private constructor(port: WebSerialPortLike) {
    this.port = port;
  }

  static async open(log: FlashLogFn): Promise<T8lBootloaderSession> {
    log('Select the bootloader COM port...');
    const port = await requestSerialPort();
    await port.open({ baudRate: 115200 });
    if (!port.readable || !port.writable) {
      await port.close();
      throw new Error('Serial port is not readable/writable.');
    }
    const session = new T8lBootloaderSession(port);
    session.writer = port.writable.getWriter();
    session.reader = port.readable.getReader();
    session.startReadLoop();
    return session;
  }

  private startReadLoop(): void {
    const reader = this.reader;
    if (!reader) return;
    this.readLoopDone = (async () => {
      try {
        while (!this.closed) {
          const { value, done } = await reader.read();
          if (done) break;
          if (value && value.length > 0) {
            for (let i = 0; i < value.length; i++) {
              this.rxBuf.push(value[i]);
            }
            if (this.rxBuf.length > 8192) {
              this.rxBuf.splice(0, this.rxBuf.length - 2048);
            }
          }
        }
      } catch {
        // Expected on port disconnect or cancel
      } finally {
        this.closed = true;
      }
    })();
  }

  isClosed(): boolean {
    return this.closed;
  }

  async write(data: Uint8Array): Promise<void> {
    if (!this.writer || this.closed) {
      throw new Error('Bootloader serial port closed.');
    }
    await this.writer.write(data);
  }

  /* Waits for the bootloader download handshake */
  async triggerDownloadMode(log: FlashLogFn, signal?: AbortSignal): Promise<void> {
    this.rxBuf.length = 0;
    const maxAttempts = 10;
    log('Connecting to bootloader...');

    for (let attempt = 1; attempt <= maxAttempts; attempt++) {
      if (signal?.aborted) throw new Error('Cancelled.');
      if (this.closed) throw new Error('USB connection lost while connecting to bootloader.');

      await this.write(new Uint8Array([0x33]));
      const stepEnd = Date.now() + 500;
      while (Date.now() < stepEnd) {
        if (signal?.aborted) throw new Error('Cancelled.');
        if (this.hasConsecutiveC(3)) {
          this.rxBuf.length = 0;
          log('Bootloader ready.');
          return;
        }
        await sleep(20);
      }
    }

    throw new Error(
      'No response from bootloader. Make sure the radio is in bootloader mode and you selected the right COM port.',
    );
  }

  private hasConsecutiveC(needed: number): boolean {
    let streak = 0;
    for (let i = 0; i < this.rxBuf.length; i++) {
      if (this.rxBuf[i] === CRC_C) {
        streak++;
        if (streak >= needed) return true;
      } else {
        streak = 0;
      }
    }
    return false;
  }

  private async waitControlByte(expect: number[], timeoutMs: number, signal?: AbortSignal): Promise<number> {
    const start = Date.now();
    while (Date.now() - start < timeoutMs) {
      if (signal?.aborted) throw new Error('Cancelled.');
      if (this.closed) throw new Error('Serial port disconnected during transfer.');

      for (let i = 0; i < this.rxBuf.length; i++) {
        const b = this.rxBuf[i];
        if (b === ACK || b === NAK || b === CAN || b === CRC_C || b === EOT) {
          this.rxBuf.splice(i, 1);
          if (expect.includes(b)) return b;
          if (b === CAN) throw new Error('Bootloader cancelled the transfer.');
          // Non-expected control byte; keep waiting
          i--;
        }
      }
      await sleep(10);
    }
    throw new Error('Timed out waiting for radio response.');
  }

  private drainCBytes(): void {
    for (let i = this.rxBuf.length - 1; i >= 0; i--) {
      if (this.rxBuf[i] === CRC_C) this.rxBuf.splice(i, 1);
    }
  }

  async ymodemSend(
    fileData: Uint8Array,
    fileName: string,
    onProgress: (p: FlashProgress) => void,
    log: FlashLogFn,
    signal?: AbortSignal,
  ): Promise<void> {
    const safeName = sanitizeYmodemName(fileName);
    const total = fileData.length;
    const totalPackets = Math.ceil(total / PACKET_1024);

    // 1. Wait for start prompt
    log('Preparing flash memory...');
    let gotC = false;
    for (let retry = 1; retry <= MAX_RETRY; retry++) {
      try {
        await this.waitControlByte([CRC_C], 3000, signal);
        gotC = true;
        break;
      } catch (err) {
        if (signal?.aborted || this.closed) throw err;
        log(`Waiting for radio (${retry}/${MAX_RETRY})...`);
      }
    }
    if (!gotC) throw new Error('Bootloader did not respond to start flashing.');

    // 2. Packet 0 (SOH + 128 bytes: name\0size\0 + zero padding + CRC16)
    const header = new Uint8Array(PACKET_128 + 5);
    header[0] = SOH;
    header[1] = 0x00;
    header[2] = 0xff;
    const enc = new TextEncoder();
    const nameBytes = enc.encode(safeName);
    const sizeBytes = enc.encode(String(total));
    header.set(nameBytes, 3);
    header[3 + nameBytes.length] = 0x00;
    header.set(sizeBytes, 4 + nameBytes.length);
    header[4 + nameBytes.length + sizeBytes.length] = 0x00;
    const hdrCrc = crc16Ccitt(header.subarray(3, 3 + PACKET_128));
    header[PACKET_128 + 3] = (hdrCrc >> 8) & 0xff;
    header[PACKET_128 + 4] = hdrCrc & 0xff;

    log(`Starting upload (${safeName}, ${(total / 1024).toFixed(1)} KB)...`);
    let headerAcked = false;
    for (let retry = 1; retry <= MAX_RETRY; retry++) {
      await this.write(header);
      const start = Date.now();
      let resend = false;
      while (Date.now() - start < ACK_TIMEOUT_MS) {
        if (signal?.aborted) throw new Error('Cancelled.');
        if (this.closed) throw new Error('USB connection lost while starting upload.');
        for (let i = 0; i < this.rxBuf.length; i++) {
          const b = this.rxBuf[i];
          if (b === ACK) {
            this.rxBuf.splice(i, 1);
            headerAcked = true;
            break;
          }
          if (b === NAK || b === CAN || b === CRC_C) {
            this.rxBuf.splice(i, 1);
            if (b === CAN) throw new Error('Bootloader rejected the upload.');
            if (b === NAK) {
              resend = true;
              break;
            }
            i--;
          }
        }
        if (headerAcked || resend) break;
        await sleep(10);
      }
      if (headerAcked) {
        this.drainCBytes();
        break;
      }
      log(`Retrying start (${retry}/${MAX_RETRY})...`);
    }
    if (!headerAcked) throw new Error('Bootloader did not accept the firmware file.');

    // 3. Data packets (STX + 1024 bytes, padded with 0x1A)
    log(`Flashing firmware (${totalPackets} chunks)...`);
    let sent = 0;
    let pktIndex = 0;
    let pktNum = 1;
    onProgress({ sent: 0, total, packet: 0, totalPackets });

    while (sent < total) {
      const chunk = fileData.subarray(sent, Math.min(sent + PACKET_1024, total));
      const pkt = new Uint8Array(PACKET_1024 + 5);
      pkt[0] = STX;
      pkt[1] = pktNum & 0xff;
      pkt[2] = 0xff - pkt[1];
      pkt.set(chunk, 3);
      pkt.fill(0x1a, 3 + chunk.length, 3 + PACKET_1024);
      const crc = crc16Ccitt(pkt.subarray(3, 3 + PACKET_1024));
      pkt[PACKET_1024 + 3] = (crc >> 8) & 0xff;
      pkt[PACKET_1024 + 4] = crc & 0xff;

      let pktAcked = false;
      for (let retry = 1; retry <= MAX_RETRY; retry++) {
        await this.write(pkt);
        try {
          const resp = await this.waitControlByte([ACK, NAK], ACK_TIMEOUT_MS, signal);
          if (resp === ACK) {
            pktAcked = true;
            break;
          }
          log(`Chunk ${pktIndex + 1} retry (${retry}/${MAX_RETRY})...`);
        } catch (err) {
          if (signal?.aborted || this.closed || retry >= MAX_RETRY) throw err;
          log(`Chunk ${pktIndex + 1} timeout, retrying (${retry}/${MAX_RETRY})...`);
        }
      }
      if (!pktAcked) throw new Error(`Failed while writing chunk ${pktIndex + 1}.`);

      sent += chunk.length;
      pktIndex++;
      pktNum = (pktNum + 1) & 0xff;
      onProgress({ sent, total, packet: pktIndex, totalPackets });
    }

    // 4. End of transfer
    log('Finishing flash...');
    let eotAcked = false;
    for (let retry = 1; retry <= MAX_RETRY; retry++) {
      await this.write(new Uint8Array([EOT]));
      try {
        const resp = await this.waitControlByte([ACK, NAK], ACK_TIMEOUT_MS, signal);
        if (resp === ACK) {
          eotAcked = true;
          break;
        }
      } catch (err) {
        if (signal?.aborted || this.closed || retry >= MAX_RETRY) throw err;
      }
    }
    if (!eotAcked) throw new Error('Radio did not confirm end of flash.');

    // 5. End packet (SOH + 128 zero bytes + CRC16)
    const endPkt = new Uint8Array(PACKET_128 + 5);
    endPkt[0] = SOH;
    endPkt[1] = 0x00;
    endPkt[2] = 0xff;
    const endCrc = crc16Ccitt(endPkt.subarray(3, 3 + PACKET_128));
    endPkt[PACKET_128 + 3] = (endCrc >> 8) & 0xff;
    endPkt[PACKET_128 + 4] = endCrc & 0xff;

    let endAcked = false;
    for (let retry = 1; retry <= MAX_RETRY; retry++) {
      await this.write(endPkt);
      try {
        const resp = await this.waitControlByte([ACK], ACK_TIMEOUT_MS, signal);
        if (resp === ACK) {
          endAcked = true;
          break;
        }
      } catch (err) {
        if (signal?.aborted || this.closed || retry >= MAX_RETRY) throw err;
      }
    }
    if (!endAcked) throw new Error('Radio did not finalize flash.');

    await sleep(100);
    log('Firmware flashed successfully.');
  }

  /* Exits bootloader mode and reboots into the flashed firmware */
  async exitBootloader(log: FlashLogFn): Promise<boolean> {
    log('Rebooting radio...');
    const deadline = Date.now() + 5000;
    while (Date.now() < deadline && !this.closed) {
      try {
        await this.write(new Uint8Array([0x34]));
      } catch {
        this.closed = true;
        break;
      }
      await sleep(100);
    }
    if (this.closed) {
      log('Radio rebooted.');
      return true;
    }
    log('No automatic reboot detected. Power-cycle the radio to start the new firmware.');
    return false;
  }

  async close(): Promise<void> {
    this.closed = true;
    if (this.reader) {
      try {
        await this.reader.cancel();
      } catch {
        // Ignore cancel errors
      }
      try {
        this.reader.releaseLock();
      } catch {
        // Ignore lock release errors
      }
      this.reader = null;
    }
    await this.readLoopDone;
    if (this.writer) {
      try {
        this.writer.releaseLock();
      } catch {
        // Ignore lock release errors
      }
      this.writer = null;
    }
    try {
      await this.port.close();
    } catch {
      // Ignore close errors (normal after reboot)
    }
  }
}
