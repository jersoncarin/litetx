import {
  LTX_GLOBAL_SIZE,
  LTX_MAX_MODELS,
  LTX_MODEL_SIZE,
  MSP2_LTX_GET_GLOBAL,
  MSP2_LTX_GET_MODEL,
  MSP2_LTX_SAVE_FLASH,
  MSP2_LTX_SET_GLOBAL,
  MSP2_LTX_SET_MODEL,
} from '../msp/litetxEngine';
import { SendMspV2 } from '../hooks/useMspTransport';

/* Exact C ltx_storage_t layout (ltx_config.h) — byte-compatible with flash @ 0x0801C000 */
const LTX_STORAGE_MAGIC = 0x4c545831; // "LTX1"
const LTX_STORAGE_VERSION = 7;
const LTX_V6_GLOBAL_SIZE = 82;
const LTX_DFU_FLAG_NORMAL = 0xa5;
const HEADER_SIZE = 8; // magic (4) + version (1) + reserved (3)
const CRC_OFFSET = HEADER_SIZE + LTX_GLOBAL_SIZE + LTX_MAX_MODELS * LTX_MODEL_SIZE; // 7182
export const LTX_STORAGE_SIZE = CRC_OFFSET + 4; // 7186 bytes
const LTX_V6_CRC_OFFSET = HEADER_SIZE + LTX_V6_GLOBAL_SIZE + LTX_MAX_MODELS * LTX_MODEL_SIZE;
const LTX_V6_STORAGE_SIZE = LTX_V6_CRC_OFFSET + 4;

export interface LtxBinaryBackup {
  globalBytes: Uint8Array;
  modelBytes: Uint8Array[];
}

/* Reflected IEEE 802.3 CRC-32, matching C ltx_crc32_ieee() */
function crc32Ieee(data: Uint8Array, len: number): number {
  let crc = 0xffffffff;
  for (let i = 0; i < len; i++) {
    crc ^= data[i];
    for (let b = 0; b < 8; b++) {
      crc = (crc >>> 1) ^ (crc & 1 ? 0xedb88320 : 0);
    }
  }
  return (crc ^ 0xffffffff) >>> 0;
}

/* Pull global settings + all 10 models from the radio and seal an ltx_storage_t .bin image */
export async function readRadioBackupBin(sendMspV2: SendMspV2): Promise<Uint8Array> {
  const image = new Uint8Array(LTX_STORAGE_SIZE);
  const dv = new DataView(image.buffer);

  const glRes = await sendMspV2(MSP2_LTX_GET_GLOBAL, new Uint8Array(0), true, 'BACKUP_GET_GLOBAL');
  if (!glRes || !glRes.ok || glRes.payload.length < LTX_GLOBAL_SIZE) {
    throw new Error('Failed to read global settings from the radio.');
  }
  const gl = new Uint8Array(glRes.payload.subarray(0, LTX_GLOBAL_SIZE));
  gl[1] = LTX_DFU_FLAG_NORMAL; // never export an armed DFU flag

  dv.setUint32(0, LTX_STORAGE_MAGIC, true);
  image[4] = LTX_STORAGE_VERSION;
  image.set(gl, HEADER_SIZE);

  for (let i = 0; i < LTX_MAX_MODELS; i++) {
    const mdRes = await sendMspV2(MSP2_LTX_GET_MODEL, new Uint8Array([i]), true, `BACKUP_GET_MODEL_${i + 1}`);
    if (!mdRes || !mdRes.ok || mdRes.payload.length < LTX_MODEL_SIZE) {
      throw new Error(`Failed to read Model ${i + 1} from the radio.`);
    }
    const dst = HEADER_SIZE + LTX_GLOBAL_SIZE + i * LTX_MODEL_SIZE;
    image.set(mdRes.payload.subarray(0, LTX_MODEL_SIZE), dst);
    image[dst + 16] = i; // ensure model_id matches slot
  }

  dv.setUint32(CRC_OFFSET, crc32Ieee(image, CRC_OFFSET), true);
  return image;
}

/* Trigger browser download of the .bin backup and return the filename */
export function downloadRadioBackupBin(image: Uint8Array): string {
  const date = new Date().toISOString().slice(0, 10);
  const filename = `litetx-settings-${date}.bin`;
  const copy = new Uint8Array(image.byteLength);
  copy.set(image);
  const blob = new Blob([copy.buffer], { type: 'application/octet-stream' });
  const url = URL.createObjectURL(blob);
  const a = document.createElement('a');
  a.href = url;
  a.download = filename;
  document.body.appendChild(a);
  a.click();
  document.body.removeChild(a);
  URL.revokeObjectURL(url);
  return filename;
}

/* Verify magic, version, size and IEEE CRC-32 before sending anything to the radio */
export function parseRadioBackupBin(buf: Uint8Array): LtxBinaryBackup {
  if (buf.length < LTX_V6_STORAGE_SIZE) {
    throw new Error(`File too small (${buf.length} bytes; expected ${LTX_STORAGE_SIZE}-byte LiteTX settings .bin).`);
  }
  const dv = new DataView(buf.buffer, buf.byteOffset, buf.byteLength);
  const magic = dv.getUint32(0, true);
  if (magic !== LTX_STORAGE_MAGIC) {
    throw new Error(
      'Not a valid LiteTX settings backup (.bin magic mismatch — make sure this is not a firmware file).',
    );
  }
  const ver = buf[4];
  if (ver !== LTX_STORAGE_VERSION && ver !== 6) {
    throw new Error(`Unsupported settings backup version v${ver} (expected v${LTX_STORAGE_VERSION}).`);
  }
  const isV6 = ver === 6;
  const globalSize = isV6 ? LTX_V6_GLOBAL_SIZE : LTX_GLOBAL_SIZE;
  const crcOff = isV6 ? LTX_V6_CRC_OFFSET : CRC_OFFSET;
  const minSize = crcOff + 4;
  if (buf.length < minSize) {
    throw new Error(`File too small (${buf.length} bytes; expected ${minSize}-byte LiteTX settings .bin).`);
  }
  const storedCrc = dv.getUint32(crcOff, true);
  const calcCrc = crc32Ieee(buf, crcOff);
  if (storedCrc !== calcCrc) {
    throw new Error('Backup file CRC-32 mismatch (file is corrupted).');
  }

  const globalBytes = new Uint8Array(LTX_GLOBAL_SIZE);
  globalBytes.set(buf.subarray(HEADER_SIZE, HEADER_SIZE + globalSize));
  globalBytes[1] = LTX_DFU_FLAG_NORMAL;

  const modelBytes: Uint8Array[] = [];
  for (let i = 0; i < LTX_MAX_MODELS; i++) {
    const start = HEADER_SIZE + globalSize + i * LTX_MODEL_SIZE;
    const m = new Uint8Array(buf.subarray(start, start + LTX_MODEL_SIZE));
    m[16] = i;
    modelBytes.push(m);
  }
  return { globalBytes, modelBytes };
}

/* Push all 10 models + global settings to the radio and persist to flash */
export async function writeRadioBackupBin(
  sendMspV2: SendMspV2,
  backup: LtxBinaryBackup,
  onProgress?: (msg: string) => void,
): Promise<void> {
  for (let i = 0; i < backup.modelBytes.length; i++) {
    onProgress?.(`Importing Model ${i + 1} / ${backup.modelBytes.length}…`);
    const res = await sendMspV2(MSP2_LTX_SET_MODEL, backup.modelBytes[i], true, `RESTORE_SET_MODEL_${i + 1}`);
    if (!res || !res.ok) {
      throw new Error(`Radio rejected Model ${i + 1} — check compatibility with this firmware version.`);
    }
  }

  onProgress?.('Importing global settings & calibration…');
  const glRes = await sendMspV2(MSP2_LTX_SET_GLOBAL, backup.globalBytes, true, 'RESTORE_SET_GLOBAL');
  if (!glRes || !glRes.ok) {
    throw new Error('Radio rejected global settings — check compatibility with this firmware version.');
  }

  onProgress?.('Saving restored settings to Flash…');
  const saveRes = await sendMspV2(MSP2_LTX_SAVE_FLASH, new Uint8Array(0), true, 'RESTORE_SAVE_FLASH');
  if (!saveRes || !saveRes.ok) {
    throw new Error('Settings were loaded into RAM, but saving to Flash failed — click "Save changes" to retry.');
  }
}
