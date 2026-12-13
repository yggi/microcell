/**
 * An update over SysEx (docs/control-protocol.md, "Updates"): a signed app streamed to a device's
 * configuration port, a window of chunks in flight, resent from where the device says. Transport-free:
 * a Link is anything that sends a SysEx message and hands back the ones that arrive.
 */
import { CHUNK, CMD, REASONS, WINDOW, begin, data, end, frame, parse, type Reply, type Status } from './wire';

export interface Link {
  send(message: Uint8Array): void;
  /** Calls `fn` with each message that arrives; returns what stops it. */
  listen(fn: (message: Uint8Array) => void): () => void;
}

export class UpdateError extends Error {
  constructor(
    message: string,
    readonly reason?: number,
  ) {
    super(message);
  }
}

export interface Image {
  readonly bytes: Uint8Array;
  readonly sha256: Uint8Array;
  /** ECDSA P-256 over the SHA-256, r || s. */
  readonly signature: Uint8Array;
  readonly model: number;
}

export interface Timing {
  /** How long to wait for an answer before resending (ms). */
  readonly reply: number;
  /** How long `end` may take (the device validates the image). */
  readonly finish: number;
  /** Resends of one window before giving up. */
  readonly retries: number;
}

const DEFAULT_TIMING: Timing = { reply: 3000, finish: 30000, retries: 5 };

export class Updater {
  private queue: Reply[] = [];
  private wake: (() => void) | null = null;
  private stop: () => void;

  constructor(
    private readonly link: Link,
    private readonly timing: Timing = DEFAULT_TIMING,
  ) {
    this.stop = link.listen((m) => {
      const r = parse(m);
      if (!r) return;
      this.queue.push(r);
      this.wake?.();
    });
  }

  close(): void {
    this.stop();
  }

  async status(): Promise<Status> {
    this.drain();
    this.link.send(frame(CMD.STATUS_REQ));
    const r = await this.expect((r) => r.kind === 'status' || (r.kind === 'nak' && r.cmd === CMD.STATUS_REQ), this.timing.reply);
    if (r.kind === 'nak') throw nakError(r.reason);
    if (r.kind !== 'status') throw new UpdateError('no status');
    return r.status;
  }

  /** Streams an image; resolves once the device took it and is rebooting into it. */
  async update(image: Image, progress?: (sent: number, total: number) => void): Promise<void> {
    const chunks = Math.ceil(image.bytes.length / CHUNK);
    this.drain();
    this.link.send(begin(image.bytes.length, image.model, image.sha256));
    await this.acked(CMD.BEGIN, this.timing.finish);

    let next = 0; // the lowest chunk the device has not acknowledged
    let sent = 0; // chunks sent so far, from `next`
    let tries = 0;
    let rewound = -1; // the chunk last resent from: later NAKs for the same gap are the old window's
    const chunk = (s: number) => image.bytes.subarray(s * CHUNK, Math.min(image.bytes.length, (s + 1) * CHUNK));
    try {
      while (next < chunks) {
        while (sent < chunks && sent < next + WINDOW) this.link.send(data(sent, chunk(sent++)));
        let r: Reply;
        try {
          r = await this.expect((r) => r.kind === 'data-ack' || (r.kind === 'nak' && r.cmd === CMD.DATA), this.timing.reply);
        } catch {
          if (++tries > this.timing.retries) throw new UpdateError(`no answer to chunk ${next} of ${chunks}`);
          sent = next; // resend the window
          continue;
        }
        if (r.kind === 'data-ack') {
          if (r.next > next) {
            next = r.next;
            tries = 0;
            rewound = -1;
            progress?.(Math.min(next * CHUNK, image.bytes.length), image.bytes.length);
          }
        } else if (r.kind === 'nak' && r.reason === 8 && r.expected !== undefined) {
          if (r.expected === rewound) continue; // the rest of the window that hit the gap
          if (++tries > this.timing.retries) throw new UpdateError(`chunk ${r.expected} refused again and again`);
          next = r.expected;
          sent = next;
          rewound = next;
        } else if (r.kind === 'nak') {
          throw nakError(r.reason);
        }
      }
      this.link.send(end(image.signature));
      await this.acked(CMD.END, this.timing.finish);
    } catch (e) {
      // Replies come in order: once the abort is acknowledged, every answer to the chunks still in
      // flight has arrived, and the next call starts clean.
      this.link.send(frame(CMD.ABORT));
      await this.acked(CMD.ABORT, this.timing.reply).catch(() => undefined);
      this.drain();
      throw e;
    }
  }

  /** Keeps the app the device just booted (it rolls back without this, 60 s after its boot). */
  async confirm(): Promise<void> {
    this.drain();
    this.link.send(frame(CMD.CONFIRM));
    await this.acked(CMD.CONFIRM, this.timing.reply);
  }

  async abort(): Promise<void> {
    this.drain();
    this.link.send(frame(CMD.ABORT));
    await this.acked(CMD.ABORT, this.timing.reply);
  }

  /** Reboots the device into the ROM's download mode, for a full flash over USB serial. */
  async bootloader(): Promise<void> {
    this.drain();
    this.link.send(frame(CMD.BOOTLOADER));
    await this.acked(CMD.BOOTLOADER, this.timing.reply);
  }

  private async acked(cmd: number, timeout: number): Promise<void> {
    const r = await this.expect((r) => (r.kind === 'ack' || r.kind === 'nak') && r.cmd === cmd, timeout);
    if (r.kind === 'nak') throw nakError(r.reason);
  }

  private drain(): void {
    this.queue = [];
  }

  private async expect(match: (r: Reply) => boolean, timeout: number): Promise<Reply> {
    const deadline = Date.now() + timeout;
    for (;;) {
      const i = this.queue.findIndex(match);
      if (i >= 0) return this.queue.splice(i, 1)[0];
      const left = deadline - Date.now();
      if (left <= 0) throw new UpdateError('the device did not answer');
      await new Promise<void>((resolve) => {
        const t = setTimeout(resolve, left);
        this.wake = () => {
          clearTimeout(t);
          resolve();
        };
      });
      this.wake = null;
    }
  }
}

function nakError(reason: number): UpdateError {
  return new UpdateError(REASONS[reason] ?? `refused (${reason})`, reason);
}
