#!/usr/bin/env node
import { readFileSync, writeFileSync, watch } from 'node:fs';
import { basename, extname, resolve } from 'node:path';
import {
  busLabel,
  parseBusName,
  realizeCellsToLoop,
  type BusId,
  type MappingConfig,
  type ParamBindingRule,
  type SwapMode,
} from './realize-loop.ts';

interface CliArgs {
  file: string;
  host: string;
  mapFile?: string;
  busMapStr?: string;
  portMapStr?: string;
  progStr?: string;
  paramStr?: string;
  name?: string;
  bars?: number;
  seconds?: number;
  swap: SwapMode;
  applyBpm: boolean;
  save: boolean;
  watchMode: boolean;
  dryRun: boolean;
  outFile?: string;
  play: boolean;
}

function usage(): string {
  return `Usage: cells-push <piece.cells|piece.md> [options]

Options:
  --host <host>       Target host or IP (default: keycompanion.local)
  --bus-map <spec>    Channel->Bus map, e.g. "1:A,2:A,10:A,4:C,5:C"
  --port-map <spec>   MIDI card port->Bus map, e.g. "1:A,2:C,3:B"
  --prog <spec>       Initial GM programs, e.g. "1:33,2:4,3:81,10:0"
  --param <spec>      free() binding(s), e.g. "lead.lpf=circuit.mfilter,pad.lpf=A:1:74@21"
  --map-file <json>   JSON mapping file (portBus, channelBus, programs, init, params)
  --name <title>      Override displayed piece name
  --bars <n>          Force loop length in bars
  --seconds <s>       Force loop length in seconds
  --swap <mode>       Hot-swap boundary: bar (default), loop, or immediate
  --keep-bpm          Do not overwrite atom-companion's current BPM
  --save              Persist pushed loop to AtomS3R LittleFS flash
  --play              Start transport if stopped after pushing
  --watch             Watch file(s) and hot-push on every save
  --dry-run           Realize and print summary without sending HTTP request
  --out <file.json>   Write realized wire JSON to disk
  -h, --help          Show this help
`;
}

function parseArgs(argv: string[]): CliArgs {
  const args: CliArgs = {
    file: '',
    host: 'keycompanion.local',
    swap: 'bar',
    applyBpm: true,
    save: false,
    watchMode: false,
    dryRun: false,
    play: false,
  };

  for (let i = 0; i < argv.length; i++) {
    const a = argv[i]!;
    if (a === '-h' || a === '--help') {
      console.log(usage());
      process.exit(0);
    } else if (a === '--host') {
      args.host = argv[++i] ?? '';
    } else if (a === '--map-file') {
      args.mapFile = argv[++i];
    } else if (a === '--bus-map') {
      args.busMapStr = argv[++i];
    } else if (a === '--port-map') {
      args.portMapStr = argv[++i];
    } else if (a === '--prog') {
      args.progStr = argv[++i];
    } else if (a === '--param') {
      args.paramStr = argv[++i];
    } else if (a === '--name') {
      args.name = argv[++i];
    } else if (a === '--bars') {
      args.bars = Number(argv[++i]);
    } else if (a === '--seconds') {
      args.seconds = Number(argv[++i]);
    } else if (a === '--swap') {
      const m = argv[++i];
      if (m !== 'immediate' && m !== 'bar' && m !== 'loop') {
        throw new Error(`Invalid --swap '${m}' (expected immediate, bar, or loop)`);
      }
      args.swap = m;
    } else if (a === '--keep-bpm') {
      args.applyBpm = false;
    } else if (a === '--save') {
      args.save = true;
    } else if (a === '--play') {
      args.play = true;
    } else if (a === '--watch') {
      args.watchMode = true;
    } else if (a === '--dry-run') {
      args.dryRun = true;
    } else if (a === '--out') {
      args.outFile = argv[++i];
    } else if (!a.startsWith('-') && !args.file) {
      args.file = a;
    } else {
      throw new Error(`Unknown argument: ${a}`);
    }
  }

  if (!args.file) {
    console.error(usage());
    process.exit(1);
  }
  return args;
}

function parseParamRules(spec: string): Record<string, ParamBindingRule> {
  const out: Record<string, ParamBindingRule> = {};
  for (const part of spec.split(',').map((s) => s.trim()).filter(Boolean)) {
    const eq = part.indexOf('=');
    if (eq <= 0) throw new Error(`Bad --param entry '${part}' (expected key=target)`);
    const key = part.slice(0, eq).trim();
    const rhs = part.slice(eq + 1).trim();

    // Optional "@<midiCc>" suffix for Launchkey Custom Mode encoder CC binding
    const at = rhs.indexOf('@');
    const target = at >= 0 ? rhs.slice(0, at).trim() : rhs;
    const midiCc = at >= 0 ? Number(rhs.slice(at + 1).trim()) : undefined;

    if (target.includes(':')) {
      // Dynamic MIDI CC target: "A:1:74"
      const [busTok, chTok, ccTok] = target.split(':');
      out[key] = {
        bus: parseBusName(busTok ?? 'A'),
        ch: Number(chTok ?? 1),
        cc: Number(ccTok ?? 74),
        ...(midiCc !== undefined && Number.isFinite(midiCc) ? { midiCc } : {}),
      };
    } else {
      // Existing mc::ParamRegistry ID: "sam.rev_lvl", "circuit.mfilter", etc.
      out[key] = {
        id: target,
        ...(midiCc !== undefined && Number.isFinite(midiCc) ? { midiCc } : {}),
      };
    }
  }
  return out;
}

function loadMapping(args: CliArgs): MappingConfig {
  const mapping: MappingConfig = {
    portBus: {},
    channelBus: {},
    programs: {},
    init: [],
    params: {},
  };

  if (args.mapFile) {
    const raw = JSON.parse(readFileSync(resolve(args.mapFile), 'utf8')) as Record<string, unknown>;
    if (raw.portBus && typeof raw.portBus === 'object') {
      for (const [k, v] of Object.entries(raw.portBus as Record<string, string | number>)) {
        mapping.portBus![Number(k)] = parseBusName(String(v));
      }
    }
    if (raw.channelBus && typeof raw.channelBus === 'object') {
      for (const [k, v] of Object.entries(raw.channelBus as Record<string, string | number>)) {
        mapping.channelBus![Number(k)] = parseBusName(String(v));
      }
    }
    if (raw.programs && typeof raw.programs === 'object') {
      for (const [k, v] of Object.entries(raw.programs as Record<string, number>)) {
        mapping.programs![Number(k)] = Number(v);
      }
    }
    if (Array.isArray(raw.init)) {
      mapping.init = raw.init as [number, number, number, number][];
    }
    if (raw.params && typeof raw.params === 'object') {
      for (const [k, v] of Object.entries(raw.params as Record<string, ParamBindingRule & { bus?: string | BusId }>)) {
        mapping.params![k] = {
          ...v,
          ...(v.bus !== undefined ? { bus: parseBusName(String(v.bus)) } : {}),
        };
      }
    }
  }

  if (args.portMapStr) {
    for (const pair of args.portMapStr.split(',').map((s) => s.trim()).filter(Boolean)) {
      const [p, b] = pair.split(':');
      mapping.portBus![Number(p)] = parseBusName(b ?? 'A');
    }
  }
  if (args.busMapStr) {
    for (const pair of args.busMapStr.split(',').map((s) => s.trim()).filter(Boolean)) {
      const [c, b] = pair.split(':');
      mapping.channelBus![Number(c)] = parseBusName(b ?? 'A');
    }
  }
  if (args.progStr) {
    for (const pair of args.progStr.split(',').map((s) => s.trim()).filter(Boolean)) {
      const [c, pr] = pair.split(':');
      mapping.programs![Number(c)] = Number(pr);
    }
  }
  if (args.paramStr) {
    Object.assign(mapping.params!, parseParamRules(args.paramStr));
  }

  return mapping;
}

async function pushOnce(args: CliArgs): Promise<void> {
  const filePath = resolve(args.file);
  const raw = readFileSync(filePath, 'utf8');
  const fallbackName = basename(filePath, extname(filePath));
  const mapping = loadMapping(args);

  const report = realizeCellsToLoop(raw, {
    name: args.name,
    fallbackName,
    bars: args.bars,
    seconds: args.seconds,
    swap: args.swap,
    applyBpm: args.applyBpm,
    save: args.save,
    mapping,
  });

  const json = JSON.stringify(report.payload);
  const kb = (Buffer.byteLength(json, 'utf8') / 1024).toFixed(1);

  console.log(`\n[cells-push] "${report.payload.name}"`);
  console.log(
    `  Span: ${report.bars} bar(s) (${report.payload.loopTicks} ticks @ ${report.payload.bpm} BPM, ${report.spanSeconds.toFixed(2)}s, ${report.spanWhy})`,
  );
  console.log(
    `  MIDI: ${report.payload.events.length} events, ${report.payload.init.length} init msgs (${kb} KB JSON, swap=${report.payload.swap})`,
  );

  if (report.routesUsed.length) {
    const rLine = report.routesUsed.map((r) => `${busLabel(r.bus)} Ch${r.ch} (${r.noteCount}n)`).join(', ');
    console.log(`  Routes: ${rLine}`);
  }

  if (report.frees.length) {
    console.log('  free() controls:');
    for (const f of report.frees) {
      const tag = f.mappedTo ? ` -> ${f.mappedTo}` : ' (unmapped)';
      console.log(`    - ${f.cell}.${f.param ?? f.key} = ${f.value}${f.unit} [${f.lo}..${f.hi}]${tag}`);
    }
  }

  if (report.quantWarnCount > 0) {
    console.log(`  WARN: ${report.quantWarnCount} event(s) shifted >8 ms at 24 PPQN (max ${report.maxQuantErrMs.toFixed(1)} ms)`);
  }
  if (report.droppedNotes > 0) {
    console.log(`  WARN: ${report.droppedNotes} note(s) outside MIDI 0..127 dropped`);
  }
  if (report.truncatedEvents > 0) {
    console.log(`  WARN: ${report.truncatedEvents} event(s) truncated (firmware cap ${report.payload.events.length})`);
  }
  for (const d of report.diagnostics) {
    if (d.severity !== 'info') {
      console.log(`  [${d.severity.toUpperCase()}] L${d.line}: ${d.message}`);
    }
  }

  if (args.outFile) {
    writeFileSync(resolve(args.outFile), json, 'utf8');
    console.log(`  Wrote ${args.outFile}`);
  }

  if (args.dryRun) {
    console.log('  (dry-run: skipped HTTP push)');
    return;
  }

  const baseUrl = args.host.startsWith('http://') || args.host.startsWith('https://')
    ? args.host.replace(/\/$/, '')
    : `http://${args.host}`;

  // Use multipart FormData so AtomS3R streams directly into PSRAM with ~0 DRAM spike
  const form = new FormData();
  form.append('loop', new Blob([json], { type: 'application/json' }), `${fallbackName}.json`);

  const res = await fetch(`${baseUrl}/api/cells/loop`, {
    method: 'POST',
    body: form,
    signal: AbortSignal.timeout(15000),
  });
  const respText = await res.text();
  if (!res.ok) {
    throw new Error(`HTTP ${res.status} from ${baseUrl}/api/cells/loop: ${respText}`);
  }

  // Sync any explicit existing ParamRegistry IDs via /api/params as well (keeps Web UI/controllers in sync)
  const regFrees = report.payload.frees.filter((f) => f.id);
  for (const f of regFrees) {
    await fetch(`${baseUrl}/api/params`, {
      method: 'POST',
      body: new URLSearchParams({ id: f.id!, val: String(f.val) }),
      signal: AbortSignal.timeout(5000),
    }).catch(() => {});
  }

  if (args.play) {
    await fetch(`${baseUrl}/api/params`, {
      method: 'POST',
      body: new URLSearchParams({ id: 'clock.playing', val: '1' }),
      signal: AbortSignal.timeout(5000),
    }).catch(() => {});
  }

  console.log(`  Pushed OK -> ${baseUrl} (${respText})`);
}

async function main(): Promise<void> {
  const args = parseArgs(process.argv.slice(2));
  await pushOnce(args);

  if (args.watchMode) {
    const targets = [resolve(args.file)];
    if (args.mapFile) targets.push(resolve(args.mapFile));
    console.log(`\n[cells-push] Watching ${targets.map((t) => basename(t)).join(', ')} (Ctrl+C to stop)...`);

    let timer: ReturnType<typeof setTimeout> | null = null;
    const schedule = () => {
      if (timer) clearTimeout(timer);
      timer = setTimeout(async () => {
        try {
          await pushOnce(args);
        } catch (err) {
          console.error(`[cells-push] Error: ${(err as Error).message}`);
        }
      }, 150);
    };

    for (const target of targets) {
      watch(target, () => schedule());
    }
  }
}

main().catch((err) => {
  console.error(`[cells-push] ${(err as Error).message}`);
  process.exit(1);
});
