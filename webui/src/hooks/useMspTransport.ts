import { useState, useRef, useCallback } from 'react';
import { buildMspV2Request, extractMspV2Frame } from '../msp/litetxEngine';
import { WEBSERIAL_TIMEOUT_MS } from '../lib/constants';
import { SerialTimeoutError } from '../lib/errors';
import { concatBytes, toHex } from '../lib/util';

/* Low-level MSPv2 link over WebSerial, with a strictly serialized request queue and packet log. */
export function useMspTransport() {
  const [mspLog, setMspLog] = useState<string[]>([]);

  const mspQueueRef = useRef<Promise<unknown>>(Promise.resolve());
  const serialWriterRef = useRef<WritableStreamDefaultWriter<Uint8Array> | null>(null);
  const serialReaderRef = useRef<ReadableStreamDefaultReader<Uint8Array> | null>(null);
  const serialPortRef = useRef<{ close: () => Promise<void> } | null>(null);
  const serialRxBufRef = useRef<Uint8Array>(new Uint8Array(0));
  const pendingSerialReadRef = useRef<Promise<ReadableStreamReadResult<Uint8Array>> | null>(null);

  const appendLog = useCallback((dir: 'TX' | 'RX', frame: Uint8Array, tag: string) => {
    const hex = toHex(frame.subarray(0, Math.min(18, frame.length)));
    const line = `[${dir}] ${tag}: ${hex}${frame.length > 18 ? ' ...' : ''}`;
    setMspLog((prev) => [line, ...prev.slice(0, 24)]);
  }, []);

  const closeSerialPort = useCallback(async () => {
    const reader = serialReaderRef.current;
    const writer = serialWriterRef.current;
    const port = serialPortRef.current;
    serialReaderRef.current = null;
    serialWriterRef.current = null;
    serialPortRef.current = null;
    pendingSerialReadRef.current = null;
    serialRxBufRef.current = new Uint8Array(0);

    if (reader) {
      try {
        await reader.cancel();
      } catch {
        // Ignore cancel error
      }
      try {
        reader.releaseLock();
      } catch {
        // Ignore releaseLock error
      }
    }
    if (writer) {
      try {
        writer.releaseLock();
      } catch {
        // Ignore releaseLock error
      }
    }
    if (port) {
      try {
        await port.close();
      } catch {
        // Ignore close error
      }
    }
  }, []);

  // Serialize all MSPv2 transactions strictly one-at-a-time
  const enqueueMsp = useCallback(<T>(task: () => Promise<T>): Promise<T> => {
    const next = mspQueueRef.current.then(task, task);
    mspQueueRef.current = next.then(
      () => undefined,
      () => undefined,
    );
    return next;
  }, []);

  // Exchange binary MSPv2 frame over WebSerial
  const sendMspV2 = useCallback(
    (
      cmd: number,
      payload: Uint8Array = new Uint8Array(0),
      logPacket = false,
      tag = `0x${cmd.toString(16).toUpperCase()}`,
    ): Promise<{ ok: boolean; payload: Uint8Array } | null> =>
      enqueueMsp(async () => {
        const reqFrame = buildMspV2Request(cmd, payload);
        if (logPacket) appendLog('TX', reqFrame, tag);

        const writer = serialWriterRef.current;
        const reader = serialReaderRef.current;
        if (!writer || !reader) {
          throw new Error('Serial port closed');
        }

        const deadline = Date.now() + WEBSERIAL_TIMEOUT_MS;

        // Write request frame with deadline
        {
          const remaining = deadline - Date.now();
          if (remaining <= 0) {
            throw new SerialTimeoutError(`WebSerial write timeout for ${tag}`);
          }
          let writeTimer: ReturnType<typeof setTimeout> | null = null;
          const writePromise = writer.write(reqFrame);
          writePromise.catch(() => {});
          try {
            await Promise.race([
              writePromise,
              new Promise<never>((_, reject) => {
                writeTimer = setTimeout(
                  () => reject(new SerialTimeoutError(`WebSerial write timeout for ${tag}`)),
                  remaining,
                );
              }),
            ]);
          } finally {
            if (writeTimer !== null) clearTimeout(writeTimer);
          }
        }

        // Assemble chunked MSPv2 frames from persistent serialRxBufRef until matching cmd or timeout
        while (true) {
          if (serialRxBufRef.current.length > 0) {
            const cur = serialRxBufRef.current;
            const { frame, consumed } = extractMspV2Frame(cur);
            if (consumed > 0) {
              const rawFrame = frame ? cur.slice(consumed - (9 + frame.payload.length), consumed) : null;
              serialRxBufRef.current = cur.slice(consumed);
              if (frame) {
                if (frame.cmd === cmd) {
                  if (logPacket && rawFrame) appendLog('RX', rawFrame, tag);
                  return { ok: frame.ok, payload: frame.payload };
                }
                // Stale or mismatched frame: discard and keep scanning
                continue;
              }
            }
          }

          if (serialReaderRef.current !== reader) {
            throw new Error('Serial port closed');
          }

          const remaining = deadline - Date.now();
          if (remaining <= 0) {
            throw new SerialTimeoutError(`WebSerial timeout waiting for ${tag}`);
          }

          if (!pendingSerialReadRef.current) {
            const p = reader.read();
            p.catch(() => {});
            pendingSerialReadRef.current = p;
          }
          const readPromise = pendingSerialReadRef.current;
          let readTimer: ReturnType<typeof setTimeout> | null = null;
          let result: ReadableStreamReadResult<Uint8Array>;
          try {
            result = await Promise.race([
              readPromise,
              new Promise<never>((_, reject) => {
                readTimer = setTimeout(
                  () => reject(new SerialTimeoutError(`WebSerial timeout waiting for ${tag}`)),
                  remaining,
                );
              }),
            ]);
          } catch (err) {
            if (!(err instanceof SerialTimeoutError) && pendingSerialReadRef.current === readPromise) {
              pendingSerialReadRef.current = null;
            }
            throw err;
          } finally {
            if (readTimer !== null) clearTimeout(readTimer);
          }

          if (pendingSerialReadRef.current === readPromise) {
            pendingSerialReadRef.current = null;
          }
          if (result.done) {
            throw new Error('Serial port closed');
          }
          if (result.value && result.value.length > 0) {
            serialRxBufRef.current = concatBytes(serialRxBufRef.current, result.value);
            if (serialRxBufRef.current.length > 16384) {
              serialRxBufRef.current = serialRxBufRef.current.slice(serialRxBufRef.current.length - 4096);
            }
          }
        }
      }),
    [appendLog, enqueueMsp],
  );

  return {
    mspLog,
    serialWriterRef,
    serialReaderRef,
    serialPortRef,
    serialRxBufRef,
    pendingSerialReadRef,
    closeSerialPort,
    sendMspV2,
  };
}

export type SendMspV2 = ReturnType<typeof useMspTransport>['sendMspV2'];
