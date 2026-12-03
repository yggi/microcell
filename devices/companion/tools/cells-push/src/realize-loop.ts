import {
  codeShifts,
  compileSource,
  eventsBetween,
  isPieceFile,
  plan,
  readPiece,
  resolveSeed,
  spanOf,
  type CompileResult,
  type FreeSpec,
} from '@yggi/cells';
import {
  channelTable,
  legatoNotes,
  mainMeter,
  midiNote,
  router,
  routesOf,
  ticksBetween,
} from '@yggi/cells/midi';

export type BusId = 0 | 1 | 2 | 3; // 0=BusA_Sam, 1=BusB_Mixer, 2=BusC_Ext, 3=BusA_And_C
export type SwapMode = 'immediate' | 'bar' | 'loop';

export const MAX_FIRMWARE_EVENTS = 4096;
export const MAX_FIRMWARE_INITS = 64;
export const PPQN = 24;
const BEND_CENTRE = 8192;

export interface ParamBindingRule {
  /** Existing mc::ParamRegistry ID (e.g. "sam.rev_lvl", "circuit.mfilter", "clock.bpm"). */
  id?: string;
  /** Dynamic MIDI CC binding if not targeting an existing registry ID. */
  label?: string;
  bus?: BusId;
  ch?: number;
  cc?: number;
  midiCc?: number;
  min?: number;
  max?: number;
}

export interface MappingConfig {
  /** Map MIDI card output slot (1-based) -> BusId. Default: 1->A(0), 2->C(2), 3->B(1), 4->A+C(3). */
  portBus?: Record<number, BusId>;
  /** Override BusId by MIDI channel (1..16). */
  channelBus?: Record<number, BusId>;
  /** Initial GM programs by channel (1..16) -> 0..127. */
  programs?: Record<number, number>;
  /** Optional raw init tuples [bus, status, d1, d2]. */
  init?: [number, number, number, number][];
  /** Bind cells free() expressions ("cell.key" or "cell.param" or "param") to ParamRegistry IDs or MIDI CCs. */
  params?: Record<string, ParamBindingRule>;
}

export interface RealizeOptions {
  name?: string;
  fallbackName?: string;
  bars?: number;
  seconds?: number;
  swap?: SwapMode;
  applyBpm?: boolean;
  save?: boolean;
  mapping?: MappingConfig;
}

export interface WireFreeBinding {
  id?: string;
  label?: string;
  bus?: number;
  ch?: number;
  cc?: number;
  midiCc?: number;
  min?: number;
  max?: number;
  val: number;
}

export interface WireLoopPayload {
  v: 1;
  name: string;
  bpm: number;
  ppqn: number;
  barTicks: number;
  loopTicks: number;
  swap: SwapMode;
  applyBpm: boolean;
  save: boolean;
  init: [number, number, number, number][];
  events: [number, number, number, number, number][];
  frees: WireFreeBinding[];
}

export interface DiscoveredFree {
  cell: string;
  key: string;
  param?: string;
  value: number;
  unit: string;
  lo: number;
  hi: number;
  mappedTo?: string;
}

export interface RealizeReport {
  payload: WireLoopPayload;
  spanSeconds: number;
  spanWhy: string;
  bars: number;
  droppedNotes: number;
  truncatedEvents: number;
  quantWarnCount: number;
  maxQuantErrMs: number;
  routesUsed: { bus: BusId; ch: number; noteCount: number }[];
  frees: DiscoveredFree[];
  diagnostics: { severity: string; line: number; message: string }[];
}

export function parseBusName(tok: string): BusId {
  const s = tok.trim().toUpperCase();
  if (s === '0' || s === 'A' || s === 'SAM' || s === 'BUSA') return 0;
  if (s === '1' || s === 'B' || s === 'L6' || s === 'L6M' || s === 'MIXER' || s === 'BUSB') return 1;
  if (s === '2' || s === 'C' || s === 'EXT' || s === 'BUSC') return 2;
  if (s === '3' || s === 'AC' || s === 'A+C' || s === 'BOTH') return 3;
  throw new Error(`Unknown bus '${tok}' (use A, B, C, or A+C)`);
}

export function busLabel(bus: BusId): string {
  return ['Bus A (SAM)', 'Bus B (L6M)', 'Bus C (Ext)', 'Bus A+C'][bus] ?? 'Bus A (SAM)';
}

function defaultBusForPort(port: number): BusId {
  if (port === 2) return 2; // Slot 2 -> Bus C (External)
  if (port === 3) return 1; // Slot 3 -> Bus B (L6max)
  if (port === 4) return 3; // Slot 4 -> Bus A+C (Layered)
  return 0;                 // Slot 1 (default) -> Bus A (SAM2695)
}

function resolveBus(port: number, ch: number, mapping?: MappingConfig): BusId {
  if (mapping?.channelBus && mapping.channelBus[ch] !== undefined) {
    return mapping.channelBus[ch]!;
  }
  if (mapping?.portBus && mapping.portBus[port] !== undefined) {
    return mapping.portBus[port]!;
  }
  return defaultBusForPort(port);
}

function clamp(v: number, lo: number, hi: number): number {
  return Math.max(lo, Math.min(hi, v));
}

function extractTempoAndBar(result: CompileResult, p: ReturnType<typeof plan>, spanSec: number): { bpm: number; barTicks: number } {
  let bpm = 120;
  let barTicks = 96; // Default 4/4 at 24 PPQN

  const meter = mainMeter(result);
  if (meter) {
    const cell = result.cells.get(meter.cell);
    if (cell?.meter && cell.meter.pulses > 0 && cell.meter.beats.length > 0) {
      // Number of beats in one bar -> pulses * PPQN
      barTicks = Math.max(24, Math.round(cell.meter.pulses * PPQN));
    }
    const probeSec = Math.min(Math.max(spanSec, 4), 16);
    const ticks = ticksBetween(p, 0, probeSec);
    if (ticks && ticks.at.length >= 2) {
      const sampleCount = Math.min(ticks.at.length - 1, barTicks);
      const dt = ticks.at[sampleCount]! - ticks.at[0]!;
      if (dt > 0.01) {
        const est = (sampleCount / PPQN) * (60 / dt);
        if (Number.isFinite(est) && est >= 30 && est <= 300) {
          bpm = clamp(Math.round(est), 40, 240);
        }
      }
    }
  } else {
    // Look for any free(..., unit='bpm') or explicit step rate fallback
    for (const c of result.cells.values()) {
      for (const f of c.frees) {
        if (f.key === 'step' && f.unit === 'bpm' && Number.isFinite(f.value)) {
          bpm = clamp(Math.round(f.value), 40, 240);
          break;
        }
      }
    }
  }

  return { bpm, barTicks };
}

function scaleToRange(val: number, srcLo: number, srcHi: number, dstLo: number, dstHi: number): number {
  if (!Number.isFinite(val)) return dstLo;
  if (srcHi <= srcLo) return clamp(Math.round(val), dstLo, dstHi);
  const norm = clamp((val - srcLo) / (srcHi - srcLo), 0, 1);
  return Math.round(dstLo + norm * (dstHi - dstLo));
}

function collectFreeBindings(result: CompileResult, mapping?: MappingConfig): {
  wireFrees: WireFreeBinding[];
  discovered: DiscoveredFree[];
} {
  const wireFrees: WireFreeBinding[] = [];
  const discovered: DiscoveredFree[] = [];
  const seenIds = new Set<string>();
  const rules = mapping?.params ?? {};

  for (const cell of result.cells.values()) {
    for (const f of cell.frees) {
      const item: DiscoveredFree = {
        cell: cell.name,
        key: f.key,
        param: f.param,
        value: f.value,
        unit: f.unit,
        lo: f.lo,
        hi: f.hi,
      };

      const lookupKeys = [
        f.param ? `${cell.name}.${f.param}` : `${cell.name}.${f.key}`,
        `${cell.name}.${f.key}`,
        f.param ?? f.key,
      ];

      let rule: ParamBindingRule | undefined;
      for (const k of lookupKeys) {
        if (rules[k]) {
          rule = rules[k];
          break;
        }
      }

      if (rule) {
        if (rule.id) {
          const dstMin = rule.min ?? 0;
          const dstMax = rule.max ?? (rule.id === 'clock.bpm' ? 240 : rule.id === 'clock.swing' ? 75 : 127);
          const mappedVal =
            rule.id === 'clock.bpm' && f.unit === 'bpm'
              ? clamp(Math.round(f.value), 40, 240)
              : scaleToRange(f.value, f.lo, f.hi, dstMin, dstMax);
          if (!seenIds.has(rule.id)) {
            seenIds.add(rule.id);
            wireFrees.push({ id: rule.id, val: mappedVal, ...(rule.midiCc !== undefined ? { midiCc: rule.midiCc } : {}) });
          }
          item.mappedTo = rule.id;
        } else if (rule.cc !== undefined) {
          const dstMin = rule.min ?? 0;
          const dstMax = rule.max ?? 127;
          const mappedVal = scaleToRange(f.value, f.lo, f.hi, dstMin, dstMax);
          const lbl = rule.label ?? `${cell.name} ${f.param ?? f.key}`.slice(0, 23);
          wireFrees.push({
            label: lbl,
            bus: rule.bus ?? 0,
            ch: rule.ch ?? 1,
            cc: rule.cc,
            min: dstMin,
            max: dstMax,
            val: mappedVal,
            ...(rule.midiCc !== undefined ? { midiCc: rule.midiCc } : {}),
          });
          item.mappedTo = `${busLabel(rule.bus ?? 0)} Ch${rule.ch ?? 1} CC${rule.cc}`;
        }
      } else if (f.key === 'step' && f.unit === 'bpm') {
        const bpmVal = clamp(Math.round(f.value), 40, 240);
        if (!seenIds.has('clock.bpm')) {
          seenIds.add('clock.bpm');
          wireFrees.push({ id: 'clock.bpm', val: bpmVal });
        }
        item.mappedTo = 'clock.bpm (auto)';
      } else if (f.param === 'swing') {
        const pct = clamp(Math.round(f.value * 100), 50, 75);
        if (!seenIds.has('clock.swing')) {
          seenIds.add('clock.swing');
          wireFrees.push({ id: 'clock.swing', val: pct });
        }
        item.mappedTo = 'clock.swing (auto)';
      }

      discovered.push(item);
    }
  }

  return { wireFrees, discovered };
}

interface PlacedNote {
  bus: BusId;
  ch: number;
  note: number;
  vel: number;
  onTick: number;
  offTick: number;
}

function eventOrder(status: number, d2: number): number {
  const t = status & 0xf0;
  if (t === 0x80 || (t === 0x90 && d2 === 0)) return 0;
  if (t === 0xc0) return 1;
  if (t === 0xb0) return 2;
  if (t === 0xe0) return 3;
  if (t === 0x90) return 4;
  return 5;
}

export function realizeCellsToLoop(rawSource: string, opts: RealizeOptions = {}): RealizeReport {
  let pieceText = rawSource;
  let pieceName = opts.name ?? opts.fallbackName ?? 'cells';

  if (isPieceFile(rawSource)) {
    const parsed = readPiece(rawSource);
    if ('problems' in parsed) {
      throw new Error(`Invalid piece file: ${parsed.problems.map((p) => `L${p.line}: ${p.message}`).join('; ')}`);
    }
    pieceText = parsed.text;
    const fmTitle = parsed.frontmatter?.title;
    if (!opts.name && typeof fmTitle === 'string' && fmTitle.trim()) {
      pieceName = fmTitle.trim();
    }
  }

  const result = compileSource(pieceText, undefined, { resolve: resolveSeed });
  const diagnostics = result.diagnostics.map((d) => ({
    severity: d.severity,
    line: d.span.line,
    message: d.message,
  }));

  if (!result.ok) {
    const errs = diagnostics.filter((d) => d.severity === 'error');
    throw new Error(`Compile failed:\n${errs.map((e) => `  L${e.line}: ${e.message}`).join('\n')}`);
  }

  const p = plan(result, codeShifts(result), result.off);

  // Determine natural span first (cap unbounded pieces to 16s unless --seconds/--bars given)
  const initialSpan = spanOf(result, p, {
    from: 0,
    ...(opts.seconds !== undefined ? { seconds: opts.seconds } : {}),
    longest: 120,
  });

  const { bpm, barTicks } = extractTempoAndBar(result, p, initialSpan.to);
  const ticksPerSec = (bpm * PPQN) / 60;

  let spanSec = initialSpan.to;
  let spanWhy: string = initialSpan.why;
  if (opts.bars !== undefined && opts.bars > 0) {
    spanSec = (opts.bars * barTicks) / ticksPerSec;
    spanWhy = `${opts.bars} bars`;
  } else if (opts.seconds === undefined && initialSpan.why === 'unbounded') {
    // Default 4 bars for unbounded pieces so they fit comfortably in the loop buffer
    spanSec = (4 * barTicks) / ticksPerSec;
    spanWhy = 'unbounded (4-bar default)';
  }

  const loopTicks = Math.max(1, Math.round(spanSec * ticksPerSec));
  const bars = Math.max(1, Math.round(loopTicks / barTicks));

  // Realize played events through yggi/cells's own MIDI router
  const playedEvents = eventsBetween(p, 0, spanSec, true, { until: spanSec })
    .flatMap(legatoNotes)
    .filter((e) => e.at < spanSec);

  const table = channelTable(result);
  const routeFn = router(result, table);

  let droppedNotes = 0;
  let quantWarnCount = 0;
  let maxQuantErrMs = 0;

  const toTick = (sec: number): number => {
    const exact = sec * ticksPerSec;
    const rounded = Math.round(exact);
    const errMs = (Math.abs(exact - rounded) / ticksPerSec) * 1000;
    if (errMs > maxQuantErrMs) maxQuantErrMs = errMs;
    if (errMs > 8.0) quantWarnCount++;
    return rounded;
  };

  const placedNotes: PlacedNote[] = [];
  const rawBends: { tick: number; bus: BusId; ch: number; val: number }[] = [];
  const lastBendByBusCh = new Map<string, number>();
  const routeNoteCounts = new Map<string, { bus: BusId; ch: number; noteCount: number }>();

  for (const e of [...playedEvents].sort((a, b) => a.at - b.at)) {
    for (const r of routesOf(routeFn(e))) {
      const m = midiNote(e, r);
      if (!m) {
        droppedNotes++;
        continue;
      }
      const bus = resolveBus(r.port ?? 1, m.channel, opts.mapping);
      const onTick = clamp(toTick(m.at), 0, loopTicks - 1);
      const rawOff = toTick(m.end);
      const offTick = Math.max(onTick + 1, rawOff);

      placedNotes.push({
        bus,
        ch: m.channel,
        note: m.note,
        vel: m.velocity,
        onTick,
        offTick,
      });

      const rcKey = `${bus}:${m.channel}`;
      const prevRc = routeNoteCounts.get(rcKey);
      if (prevRc) prevRc.noteCount++;
      else routeNoteCounts.set(rcKey, { bus, ch: m.channel, noteCount: 1 });

      const pushBend = (tSec: number, val: number) => {
        const prev = lastBendByBusCh.get(rcKey) ?? BEND_CENTRE;
        if (val === prev) return;
        lastBendByBusCh.set(rcKey, val);
        const bt = clamp(Math.round(tSec * ticksPerSec), 0, loopTicks - 1);
        rawBends.push({ tick: bt, bus, ch: m.channel, val });
      };
      pushBend(m.at, m.bend);
      for (const b of m.bends) {
        if (b.at < spanSec) pushBend(b.at, b.value);
      }
    }
  }

  // Overlap-trim identical (bus, ch, note) so retriggered keys never swallow Note-Ons
  const byKey = new Map<string, PlacedNote[]>();
  for (const n of placedNotes) {
    const k = `${n.bus}:${n.ch}:${n.note}`;
    const list = byKey.get(k);
    if (list) list.push(n);
    else byKey.set(k, [n]);
  }
  const cleanNotes: PlacedNote[] = [];
  for (const list of byKey.values()) {
    list.sort((a, b) => a.onTick - b.onTick);
    for (let i = 0; i < list.length; ++i) {
      const cur = list[i]!;
      const next = list[i + 1];
      if (next && cur.offTick > next.onTick) {
        cur.offTick = Math.max(cur.onTick + 1, next.onTick);
      }
      cleanNotes.push(cur);
    }
  }

  // Flatten into wire event tuples [tick, bus, status, d1, d2]
  const events: [number, number, number, number, number][] = [];
  for (const n of cleanNotes) {
    const chNib = (n.ch - 1) & 0x0f;
    events.push([n.onTick % loopTicks, n.bus, 0x90 | chNib, n.note & 0x7f, clamp(n.vel, 1, 127)]);
    // Wrap note-off cleanly inside [0, loopTicks-1]; clamp to loopTicks-1 if it would land on its own onTick
    let off = n.offTick % loopTicks;
    if (n.offTick >= loopTicks && off === n.onTick % loopTicks) {
      off = (n.onTick + loopTicks - 1) % loopTicks;
    }
    events.push([off, n.bus, 0x80 | chNib, n.note & 0x7f, 0]);
  }

  for (const b of rawBends) {
    const chNib = (b.ch - 1) & 0x0f;
    events.push([b.tick % loopTicks, b.bus, 0xe0 | chNib, b.val & 0x7f, (b.val >> 7) & 0x7f]);
  }

  // Sort deterministically: tick ascending, NoteOff < PC < CC < Bend < NoteOn
  events.sort((a, b) => {
    if (a[0] !== b[0]) return a[0] - b[0];
    const pa = eventOrder(a[2], a[4]);
    const pb = eventOrder(b[2], b[4]);
    if (pa !== pb) return pa - pb;
    if (a[1] !== b[1]) return a[1] - b[1];
    if (a[2] !== b[2]) return a[2] - b[2];
    return a[3] - b[3];
  });

  let truncatedEvents = 0;
  if (events.length > MAX_FIRMWARE_EVENTS) {
    truncatedEvents = events.length - MAX_FIRMWARE_EVENTS;
    events.length = MAX_FIRMWARE_EVENTS;
  }

  // Build init messages from mapping.programs + mapping.init
  const init: [number, number, number, number][] = [];
  if (opts.mapping?.programs) {
    for (const [chStr, prog] of Object.entries(opts.mapping.programs)) {
      const ch = clamp(Number(chStr), 1, 16);
      const bus = resolveBus(1, ch, opts.mapping);
      if (init.length < MAX_FIRMWARE_INITS) {
        init.push([bus, 0xc0 | ((ch - 1) & 0x0f), clamp(prog, 0, 127), 0]);
      }
    }
  }
  if (opts.mapping?.init) {
    for (const tuple of opts.mapping.init) {
      if (init.length < MAX_FIRMWARE_INITS) {
        init.push([tuple[0] & 3, tuple[1] & 0xff, tuple[2] & 0x7f, tuple[3] & 0x7f]);
      }
    }
  }

  const { wireFrees, discovered } = collectFreeBindings(result, opts.mapping);

  const payload: WireLoopPayload = {
    v: 1,
    name: pieceName.slice(0, 35),
    bpm,
    ppqn: PPQN,
    barTicks,
    loopTicks,
    swap: opts.swap ?? 'bar',
    applyBpm: opts.applyBpm ?? true,
    save: opts.save ?? false,
    init,
    events,
    frees: wireFrees,
  };

  return {
    payload,
    spanSeconds: spanSec,
    spanWhy,
    bars,
    droppedNotes,
    truncatedEvents,
    quantWarnCount,
    maxQuantErrMs,
    routesUsed: [...routeNoteCounts.values()].sort((a, b) => a.bus - b.bus || a.ch - b.ch),
    frees: discovered,
    diagnostics,
  };
}
