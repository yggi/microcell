/**
 * The standalone flasher page (index.html), as seven steps:
 *   1 the browser: a secure page, Web MIDI with SysEx, Web Serial, the releases;
 *   2 the device: asked over MIDI first (hello, status, about), else by its serial port in download mode;
 *   3 what it is and the firmware it can take, with versions and what each is;
 *   4 what will be overwritten, confirmed;
 *   5 the flash, a progress bar and its log;
 *   6 its restart checked, then its host name and Wi-Fi set over the cable and tested;
 *   7 whether it is on the network, and a link to its own page.
 */
import { DEVICES, deviceById, deviceByPortName, downloadModeOf, type DeviceInfo } from './devices';
import { browserEnv, canGoOn, checks, midiPermission } from './caps';
import { fitBoards, unfit, type Facts, type Fit } from './boards';
import { identify, type Found } from './discover';
import { updateAndKeep } from './flow';
import { MidiLink, midiAccess, ports, waitForReturn, type Port } from './midi';
import { confirmation, size, type Method } from './plan';
import { Releases, fileOf, sha256, unhex, type Index, type Release, type Target } from './release';
import { SERIAL_VENDORS, SerialSession, chipId, planFullFlash, type SerialFacts } from './serial';
import { net as askNet, pageLinks, setNet, waitJoined } from './setup';
import { Updater } from './update';
import { validHost, type Net } from './wire';

// ------------------------------------------------------------------ the page's parts

const $ = <T extends HTMLElement = HTMLElement>(id: string) => document.getElementById(id) as T;

function h<K extends keyof HTMLElementTagNameMap>(tag: K, attrs: Record<string, string | boolean | undefined> = {}, ...kids: (Node | string | null | undefined | false)[]): HTMLElementTagNameMap[K] {
  const e = document.createElement(tag);
  for (const [k, v] of Object.entries(attrs)) {
    if (v === undefined || v === false) continue;
    if (k === 'class') e.className = String(v);
    else e.setAttribute(k, v === true ? '' : v);
  }
  for (const k of kids) if (k !== null && k !== undefined && k !== false) e.append(k);
  return e;
}

const stamp = () => new Date().toLocaleTimeString([], { hour12: false });
function log(line: string) {
  $('log').textContent += `${stamp()}  ${line}\n`;
}
/** A line of the flash itself, in step 5's log too. */
function flashLog(line: string) {
  log(line);
  const pre = $('flash-log');
  pre.textContent += `${line}\n`;
  pre.scrollTop = pre.scrollHeight;
}
const message = (e: unknown) => (e instanceof Error ? e.message : String(e));

const MARK = { ok: '✓', ask: '?', warn: '!', fail: '✗' } as const;
function checkRow(state: keyof typeof MARK, label: string, detail: string) {
  return h('li', { class: state }, h('span', { class: 'mark', 'aria-hidden': 'true' }, MARK[state]), h('span', { class: 'label' }, label), h('span', { class: 'detail' }, detail));
}

// ------------------------------------------------------------------ what the flasher knows

/** The device being flashed, however it was found. */
interface Device {
  readonly via: 'midi' | 'serial';
  /** Its id (`chipcell`), where known. */
  id?: string;
  readonly where: string;
  readonly version?: string;
  readonly pending?: boolean;
  readonly found?: Found<Port>;
  readonly serial?: SerialFacts;
  readonly facts: Facts;
  readonly mac?: string;
  /** Its firmware takes updates over MIDI (`46` answered). */
  readonly canUpdate: boolean;
  readonly slotSize?: number;
}

interface Choice {
  readonly release: Release & { dir: string };
  readonly target: Target;
}

const releases = new Releases(new URL('../firmware/', location.href).href);
const env = browserEnv();
const S = {
  step: 1,
  reached: 1,
  busy: false,
  access: null as MIDIAccess | null,
  index: undefined as Index | Error | undefined,
  cache: new Map<string, Release & { dir: string }>(),
  found: [] as Found<Port>[],
  dev: null as Device | null,
  fits: [] as Fit[],
  board: '',
  choice: null as Choice | null,
  method: 'update' as Method,
  session: null as { port: SerialPort; s: SerialSession } | null,
  flashed: null as { version: string; kept: boolean; via: Method } | null,
  after: null as Found<Port> | null,
  net: null as Net | null,
};

const infoOf = (d: Device | null): DeviceInfo | undefined => deviceById(d?.id);
const nameOf = (d: Device | null) => infoOf(d)?.name ?? d?.id ?? 'the device';

// ------------------------------------------------------------------ steps

function go(step: number) {
  if (step > S.reached || S.busy) return;
  S.step = step;
  for (const sec of document.querySelectorAll<HTMLElement>('section.step')) sec.classList.toggle('current', Number(sec.dataset.step) === step);
  for (const li of document.querySelectorAll<HTMLElement>('#steps li')) {
    const n = Number(li.dataset.step);
    li.classList.toggle('current', n === step);
    li.classList.toggle('done', n < S.reached && n !== step);
    li.querySelector('button')!.disabled = n > S.reached || S.busy;
    li.querySelector('button')!.setAttribute('aria-current', n === step ? 'step' : 'false');
  }
  ENTER[step]?.();
  document.querySelector<HTMLElement>('section.step.current h2')?.focus?.();
}
function advance(step: number) {
  S.reached = Math.max(S.reached, step);
  go(step);
}
/** Later steps forgotten when an earlier choice changes. */
function rewind(to: number) {
  S.reached = Math.min(S.reached, to);
}
function setBusy(b: boolean) {
  S.busy = b;
  for (const li of document.querySelectorAll<HTMLElement>('#steps li')) li.querySelector('button')!.disabled = b || Number(li.dataset.step) > S.reached;
  for (const btn of document.querySelectorAll<HTMLButtonElement>('section.step .back')) btn.disabled = b;
}

const ENTER: Record<number, () => void> = {
  1: () => void checkBrowser(),
  2: renderFind,
  3: () => void enterFirmware().catch(fail(3)),
  4: renderConfirm,
  5: () => undefined,
  6: () => void enterRestart().catch(fail(6)),
  7: () => void enterOpen().catch(fail(7)),
};

const fail = (step: number) => (e: unknown) => {
  log(`✗ ${message(e)}`);
  const where = { 2: 'serial-state', 3: 'board-why', 5: 'phase', 6: 'restart', 7: 'connectivity' }[step];
  if (where) $(where).textContent = message(e);
};

// ------------------------------------------------------------------ 1: the browser

async function checkBrowser() {
  const midi = env.hasMidi ? await midiPermission() : undefined;
  if (midi === 'granted' && !S.access) await openMidi().catch(() => undefined);
  if (S.index === undefined || S.index instanceof Error) {
    renderCaps(midi);
    try {
      S.index = await releases.index();
    } catch (e) {
      S.index = e instanceof Error ? e : new Error(String(e));
    }
  }
  renderCaps(midi);
}

function published(): number | Error | undefined {
  if (!S.index || S.index instanceof Error) return S.index;
  return S.index.releases.length + (S.index.next ? 1 : 0);
}

function renderCaps(midi: PermissionState | undefined) {
  const cs = checks({ ...env, midiPermission: midi }, published(), !!S.access);
  $('caps').replaceChildren(...cs.map((c) => checkRow(c.state, c.label, c.detail)));
  $('allow-midi').hidden = cs.find((c) => c.id === 'midi')?.state !== 'ask';
  $<HTMLButtonElement>('to-2').disabled = !canGoOn(cs);
}

async function openMidi() {
  S.access = await midiAccess();
  log('MIDI is open, with SysEx.');
  S.access.addEventListener('statechange', () => {
    if (S.step === 2 && !S.busy) {
      clearTimeout(settle);
      settle = setTimeout(() => void look(), 1000);
    }
  });
}
let settle: ReturnType<typeof setTimeout> | undefined;

// ------------------------------------------------------------------ 2: the device

function renderFind() {
  const midi = !!S.access;
  $('midi-find').hidden = !midi;
  $<HTMLButtonElement>('serial-pick').disabled = !env.hasSerial || S.busy;
  $<HTMLButtonElement>('serial-any').disabled = !env.hasSerial || S.busy;
  if (!env.hasSerial) $('serial-state').textContent = 'This browser has no Web Serial: use Chrome or Edge on a computer to find a device by its serial port.';
  if (!midi) ($<HTMLDetailsElement>('serial-find').open = true);
  else if (!S.found.length && !S.busy && S.step === 2) void look();
  renderFound();
}

function describe(f: Found<Port>): string {
  const info = deviceById(f.status?.device ?? f.hello?.device ?? f.guess);
  const name = info?.name ?? f.hello?.device ?? f.guess ?? f.name;
  if (f.status) return `${name} ${f.status.version}${f.status.pending ? ', new and waiting to be kept' : ''}`;
  if (f.hello) return `${name} ${f.hello.version}, ${info?.updates === false ? 'flashed whole over USB' : 'from before updates over MIDI'}`;
  if (info?.usb === 'ports') return `${name}, known by its ports’ names: flashed whole over USB`;
  return `${name}? It doesn’t answer: older firmware still`;
}

function renderFound() {
  const box = $('found');
  if (!S.found.length) {
    box.replaceChildren();
  } else {
    box.replaceChildren(
      ...S.found.map((f, i) => {
        const input = h('input', { type: 'radio', name: 'found', value: String(i), checked: S.dev?.found === f });
        input.addEventListener('change', () => chooseFound(f));
        return h('label', { class: 'choice' }, input, h('span', { class: 'title' }, describe(f)), h('span', { class: 'sub' }, `on “${f.name}”`));
      }),
    );
  }
  $<HTMLButtonElement>('to-3').disabled = !S.dev || S.busy;
}

async function look() {
  if (!S.access || S.busy) return;
  setBusy(true);
  const list = $('ports');
  const ps = ports(S.access);
  list.replaceChildren(...(ps.length ? ps.map((p) => checkRow('ask', p.name, 'asking…')) : [checkRow('warn', 'No MIDI ports', 'Is it plugged in? A device in download mode has none: find it by serial below.')]));
  const next: Found<Port>[] = [];
  const names = Object.fromEntries(DEVICES.map((d) => [d.name, d.id]));
  try {
    for (const [i, p] of ps.entries()) {
      const f = await identify(p, p.name, new MidiLink(p), names).catch(() => null);
      list.children[i]?.replaceWith(
        f ? checkRow(f.status ? 'ok' : 'warn', p.name, describe(f)) : checkRow('fail', p.name, 'not a microcell device (or not its configuration port)'),
      );
      if (f) next.push(f);
    }
  } finally {
    setBusy(false);
  }
  // a device answering is preferred to a guess by its port's name; its configuration port to the others
  // one entry a device: its ports come configuration port first, so the first found of each is kept
  const seen = new Set<string>();
  S.found = next
    .sort((a, b) => Number(!!b.status) - Number(!!a.status) || Number(!!b.hello) - Number(!!a.hello))
    .filter((f) => {
      const k = `${f.status?.device ?? f.hello?.device ?? f.guess}|${f.name.replace(/\s+config$/i, '')}`;
      if (seen.has(k)) return false;
      seen.add(k);
      return true;
    });
  const keep = S.dev?.via === 'midi' ? S.found.find((f) => f.name === S.dev?.where.replace(/^“|”.*$/g, '')) : undefined;
  if (S.found.length && S.dev?.via !== 'serial') chooseFound(keep ?? S.found[0]);
  if (!S.found.length) {
    log(`No microcell device answered on ${ps.length} MIDI port${ps.length === 1 ? '' : 's'}.`);
    if (env.hasSerial) $<HTMLDetailsElement>('serial-find').open = true;
  }
  renderFound();
}

function chooseFound(f: Found<Port>) {
  const id = f.status?.device ?? f.hello?.device ?? f.guess;
  if (S.dev?.found !== f) rewind(2);
  S.dev = {
    via: 'midi',
    id,
    where: `“${f.name}”`,
    version: f.status?.version ?? f.hello?.version,
    pending: f.status?.pending,
    found: f,
    facts: f.about ? { chip: f.about.chip, flashBytes: f.about.flashBytes, revision: f.about.revision } : {},
    mac: f.about?.mac,
    canUpdate: !!f.status,
    slotSize: f.status?.slotSize,
  };
  log(`Chose ${describe(f)} on ${f.name}.`);
  renderFound();
}

async function findBySerial(filtered: boolean) {
  if (!navigator.serial) return;
  let port: SerialPort;
  try {
    port = await navigator.serial.requestPort(filtered ? { filters: SERIAL_VENDORS.map((usbVendorId) => ({ usbVendorId })) } : {});
  } catch {
    $('serial-state').textContent = 'No serial port chosen. Is the device in download mode (step 1 above)?';
    return;
  }
  setBusy(true);
  const bar = $<HTMLProgressElement>('serial-progress');
  try {
    await S.session?.s.close();
    S.session = null;
    $('serial-state').textContent = 'Connecting to its ROM…';
    const s = await SerialSession.open(port, log);
    S.session = { port, s };
    $('serial-state').textContent = `Connected: ${s.description}. Reading its flash to see which firmware it runs…`;
    bar.hidden = false;
    const facts = await s.identify((done, total) => (bar.value = done / total));
    const info = deviceById(facts.device);
    const u = port.getInfo();
    rewind(2);
    S.dev = {
      via: 'serial',
      id: facts.device,
      where: `serial port ${(u.usbVendorId ?? 0).toString(16).padStart(4, '0')}:${(u.usbProductId ?? 0).toString(16).padStart(4, '0')}`,
      serial: facts,
      facts: { chip: facts.chip, flashBytes: facts.flashBytes, revision: facts.revision },
      mac: facts.mac,
      canUpdate: false,
    };
    S.found = [];
    $('serial-state').textContent = info
      ? `Found ${info.name} on ${facts.description}${facts.running ? `, running from ${facts.running.label}` : ''}.`
      : `Found ${facts.description}; its firmware doesn’t say which microcell device it is. Choose it in the next step.`;
    log($('serial-state').textContent!);
  } catch (e) {
    $('serial-state').textContent = `Couldn’t read it: ${message(e)}. Put it in download mode again, then choose its port.`;
    log(`✗ serial: ${message(e)}`);
    await S.session?.s.close();
    S.session = null;
  } finally {
    bar.hidden = true;
    setBusy(false);
    renderFound();
  }
}

// ------------------------------------------------------------------ 3: the device and its firmware

/** Every published release (and next) that has a build of `device`, newest first, read once. */
async function releasesOf(device: string): Promise<(Release & { dir: string })[]> {
  const idx = S.index;
  if (!idx || idx instanceof Error) return [];
  const paths = [...idx.releases.filter((r) => r.targets.some((t) => t.startsWith(`${device}/`))).map((r) => r.path), ...(idx.next ? [idx.next.path] : [])];
  const out: (Release & { dir: string })[] = [];
  for (const p of paths) {
    let r = S.cache.get(p);
    if (!r) {
      r = await releases.release(p);
      S.cache.set(p, r);
    }
    if (r.targets.some((t) => t.device === device)) out.push(r);
  }
  return out;
}

const compare = (a: string, b: string) => {
  const n = (v: string) => v.split(/[.-]/).map((x) => (/^\d+$/.test(x) ? Number(x) : x));
  const [x, y] = [n(a), n(b)];
  for (let i = 0; i < Math.max(x.length, y.length); i++) {
    if (x[i] === y[i]) continue;
    if (x[i] === undefined) return 1; // 0.1.0 > 0.1.0-next.3
    if (y[i] === undefined) return -1;
    return typeof x[i] === 'number' && typeof y[i] === 'number' ? (x[i] as number) - (y[i] as number) : String(x[i]).localeCompare(String(y[i]));
  }
  return 0;
};

async function enterFirmware() {
  const d = S.dev;
  if (!d) return;
  renderDeviceCard();
  $('pending').hidden = !d.pending;
  $('pending-text').textContent = d.pending ? `${nameOf(d)} runs ${d.version}, new and still waiting for its checks. Keep it, or leave it and it goes back to what it ran before.` : '';

  const pick = $<HTMLSelectElement>('device-pick');
  $('device-pick-wrap').hidden = !!infoOf(d);
  if (!infoOf(d)) {
    const fitting = DEVICES.filter((x) => !d.facts.chip || x.chips.includes(d.facts.chip));
    pick.replaceChildren(new Option('Choose…', ''), ...fitting.map((x) => new Option(x.name, x.id)));
    pick.value = d.id ?? '';
    if (!d.id) {
      $('firmware').replaceChildren();
      $('board').replaceChildren();
      $('board-why').textContent = 'Choose which device this is first.';
      $<HTMLButtonElement>('to-4').disabled = true;
      return;
    }
  }
  const rs = await releasesOf(d.id!);
  const boards = new Map<string, Target>();
  for (const r of rs) for (const t of r.targets) if (t.device === d.id && !boards.has(t.board)) boards.set(t.board, t);
  S.fits = fitBoards([...boards.values()], d.facts);
  const sel = $<HTMLSelectElement>('board');
  sel.replaceChildren(...S.fits.map((f) => new Option(`${f.target.board} (${f.target.chip}, ${f.target.flash_size})${unfit(f, d.facts) ? ' — doesn’t fit' : ''}`, f.target.board)));
  if (!S.fits.length) {
    $('board-why').textContent = `No firmware for ${nameOf(d)} is published yet.`;
    $('firmware').replaceChildren();
    $<HTMLButtonElement>('to-4').disabled = true;
    return;
  }
  if (!S.fits.some((f) => f.target.board === S.board)) S.board = S.fits[0].target.board;
  sel.value = S.board;
  renderFirmware(rs);
}

function renderDeviceCard() {
  const d = S.dev!;
  const info = infoOf(d);
  const rows: [string, string | undefined][] = [
    ['Running', d.version ?? (d.via === 'serial' ? (d.serial?.running ? `firmware in ${d.serial.running.label} (its version is told over MIDI only)` : 'nothing recognisable') : undefined)],
    ['Found', d.via === 'midi' ? `${d.where} over USB MIDI` : d.where],
    ['Chip', d.serial?.description ?? (d.facts.chip ? `${d.facts.chip}${d.facts.revision !== undefined ? `, revision v${Math.floor(d.facts.revision / 100)}.${d.facts.revision % 100}` : ''}` : undefined)],
    ['Flash', d.facts.flashBytes ? `${d.facts.flashBytes / 1024 / 1024} MB` : undefined],
    ['MAC', d.mac],
    ['Network', d.found?.net ? netWords(d.found.net) : undefined],
    ['Updates', d.canUpdate ? 'over MIDI, with rollback' : 'by a full flash over USB serial'],
  ];
  $('device-card').replaceChildren(
    h('div', { class: 'name' }, info?.name ?? d.id ?? 'Unknown device'),
    h('div', { class: 'info' }, info?.blurb ?? ''),
    h('dl', {}, ...rows.filter(([, v]) => v).flatMap(([k, v]) => [h('dt', {}, k), h('dd', {}, v!)])),
  );
}

function renderFirmware(rs: (Release & { dir: string })[]) {
  const d = S.dev!;
  const fit = S.fits.find((f) => f.target.board === S.board);
  $('board-why').textContent = fit ? `${fit.sure ? 'Matches' : 'Best guess'}: ${fit.why}.${unfit(fit, d.facts) ? ' This build doesn’t fit this device.' : ''}` : '';
  const items = rs
    .map((r) => ({ r, t: r.targets.find((t) => t.device === d.id && t.board === S.board) }))
    .filter((x): x is { r: Release & { dir: string }; t: Target } => !!x.t);
  if (!items.length) {
    $('firmware').replaceChildren(h('p', { class: 'info' }, `Nothing is published for ${nameOf(d)} on ${S.board}.`));
    $<HTMLButtonElement>('to-4').disabled = true;
    return;
  }
  if (!S.choice || !items.some((x) => x.r === S.choice!.release && x.t === S.choice!.target)) S.choice = { release: items[0].r, target: items[0].t };
  $('firmware').replaceChildren(
    ...items.map(({ r, t }) => {
      const input = h('input', { type: 'radio', name: 'fw', checked: S.choice!.release === r });
      input.addEventListener('change', () => {
        S.choice = { release: r, target: t };
        rewind(3);
      });
      const rel = d.version ? compare(r.version, d.version) : NaN;
      const badge = d.version === r.version ? h('span', { class: 'badge running' }, 'running now') : rel > 0 ? h('span', { class: 'badge newer' }, 'newer') : rel < 0 ? h('span', { class: 'badge' }, 'older') : null;
      const kind = r.channel === 'release' ? 'Release' : 'Development build of main';
      const notes = (r.notes ?? '').split(/\n\s*\n/)[0].replace(/^#+\s*/gm, '').trim();
      const app = t.files.find((f) => f.role === 'app');
      return h(
        'label',
        { class: 'choice' },
        input,
        h('span', { class: 'title' }, `${t.name} ${r.version}`, badge),
        h('span', { class: 'sub' }, `${kind}, ${r.date.slice(0, 10)}, built from ${r.commit.slice(0, 7)}; app ${app ? size(app.size) : '?'}${t.app?.headroom !== undefined ? `, ${size(t.app.headroom)} to spare` : ''}.`),
        h('span', { class: 'sub' }, notes || infoOf(d)?.blurb || ''),
      );
    }),
  );
  $<HTMLButtonElement>('to-4').disabled = false;
}

async function keepRunning() {
  const f = S.dev?.found;
  if (!f) return;
  const u = new Updater(new MidiLink(f.port));
  try {
    await u.confirm();
    log('Confirmed: the running firmware is kept once its own checks pass.');
    $('pending-text').textContent = 'Confirmed: it is kept once its own checks pass (about 10 s).';
    $('keep').hidden = true;
  } finally {
    u.close();
  }
}

// ------------------------------------------------------------------ 4: confirm

function renderConfirm() {
  const d = S.dev;
  const c = S.choice;
  if (!d || !c) return;
  const canUpdate = d.canUpdate && !!S.access;
  $('force-full-wrap').hidden = !canUpdate || !env.hasSerial;
  if (!canUpdate) S.method = 'full';
  else S.method = $<HTMLInputElement>('force-full').checked ? 'full' : 'update';
  const conf = confirmation(S.method, c.release.version, c.release.channel, c.target, {
    name: nameOf(d),
    where: d.where,
    version: d.version,
    chip: d.serial?.description ?? d.facts.chip,
    flashBytes: d.facts.flashBytes,
    table: d.serial?.table,
    slotSize: d.slotSize,
  });
  const fit = S.fits.find((f) => f.target === c.target);
  const warnings = [...conf.warnings];
  if (fit && unfit(fit, d.facts)) warnings.unshift(`This build doesn’t fit the device: ${fit.why}.`);
  if (S.method === 'full' && !env.hasSerial) warnings.unshift('A full flash needs Web Serial: Chrome or Edge on a computer.');
  if (S.method === 'full' && d.via === 'midi')
    warnings.push(
      d.canUpdate
        ? 'The device will be rebooted into download mode, and you choose its serial port.'
        : infoOf(d)?.usb === 'ports'
          ? `You choose its serial port, and it is reset into download mode through it. If that doesn’t connect: ${downloadModeOf(infoOf(d))}.`
          : `You put the device into download mode by hand (${downloadModeOf(infoOf(d))}), then choose its serial port.`,
    );
  if (S.method === 'full' && c.target.chip === 'esp32p4' && d.facts.revision === undefined)
    warnings.push('tab5 is for a Tab5 (ESP32-P4 v1.x), tab5x for a Tab5X (v3.x): an image for one doesn’t boot on the other. The chip’s revision is checked before anything is written.');
  $('headline').textContent = conf.headline;
  $('warnings').replaceChildren(...warnings.map((w) => h('li', {}, w)));
  $('overwrites').querySelector('tbody')!.replaceChildren(
    ...conf.rows.map((r) => h('tr', {}, h('td', {}, r.what), h('td', {}, r.where), h('td', { class: `fate ${r.fate.split(' ')[0]}` }, r.fate), h('td', {}, r.note))),
  );
  const box = $<HTMLInputElement>('understood');
  box.checked = false;
  $<HTMLButtonElement>('go').disabled = true;
  $<HTMLButtonElement>('go').textContent = S.method === 'update' ? `Update to ${c.release.version}` : `Flash ${c.release.version} over USB`;
  box.onchange = () => ($<HTMLButtonElement>('go').disabled = !box.checked || (S.method === 'full' && !env.hasSerial) || (!!fit && unfit(fit, d.facts)));
}

// ------------------------------------------------------------------ 5: the flash

function progress(fraction: number) {
  const f = Math.max(0, Math.min(1, fraction));
  $<HTMLProgressElement>('progress').value = f;
  $('percent').textContent = `${Math.floor(f * 100)} %`;
}
const phase = (words: string) => {
  $('phase').textContent = words;
  flashLog(words);
};

async function start() {
  const d = S.dev!;
  const c = S.choice!;
  advance(5);
  $('flash-log').textContent = '';
  $('nvs').hidden = true;
  $('retry').hidden = true;
  $('to-6').hidden = true;
  $('serial-needed').hidden = true;
  progress(0);
  S.flashed = null;
  rewind(5);
  if (S.method === 'update') return runUpdate(d, c);
  if (S.session) return runFull(c);
  // the serial port is chosen by the person, after the device is in download mode
  if (d.found?.status) {
    phase('Rebooting it into download mode…');
    const u = new Updater(new MidiLink(d.found.port));
    try {
      await u.bootloader();
      flashLog('It is in download mode: its MIDI ports went away and a serial port took their place.');
    } catch (e) {
      flashLog(`It didn’t reboot into download mode (${message(e)}): do it by hand.`);
    } finally {
      u.close();
    }
  }
  const how = downloadModeOf(infoOf(d));
  $('serial-needed-text').textContent = d.found?.status
    ? `Choose its serial port to flash. If none is listed, ${how}.`
    : infoOf(d)?.usb === 'ports'
      ? `Choose its serial port: it is reset into download mode through it. If that doesn’t connect, ${how}, and choose the port again.`
      : `Put it in download mode: ${how}. Then choose its serial port.`;
  $('phase').textContent = 'Waiting for its serial port';
  $('serial-needed').hidden = false;
}

async function chooseSerialAndFlash(filtered: boolean) {
  let port: SerialPort;
  try {
    port = await navigator.serial.requestPort(filtered ? { filters: SERIAL_VENDORS.map((usbVendorId) => ({ usbVendorId })) } : {});
  } catch {
    $('phase').textContent = 'No serial port chosen. Is it in download mode?';
    return;
  }
  setBusy(true);
  try {
    phase('Connecting to its ROM…');
    S.session = { port, s: await SerialSession.open(port, flashLog) };
    $('serial-needed').hidden = true;
  } catch (e) {
    phase(`Couldn’t connect: ${message(e)}. Put it in download mode again and choose its port.`);
    setBusy(false);
    return;
  }
  setBusy(false);
  await runFull(S.choice!);
}

async function runUpdate(d: Device, c: Choice) {
  const access = S.access!;
  const f = d.found!;
  setBusy(true);
  try {
    const app = fileOf(c.target, 'app');
    phase(`Downloading ${c.target.name} ${c.release.version} and checking its hash and signature…`);
    const bytes = await releases.file(c.release, app);
    let port = f.port;
    let sending = false;
    await updateAndKeep(
      new MidiLink(port),
      async () => new MidiLink((port = await waitForReturn(access, f.name))),
      { bytes, sha256: await sha256(bytes), signature: unhex(app.signature!.ecdsa_p256), model: c.target.model },
      c.release.version,
      {
        say: (l) => {
          phase(l);
          if (/rebooting/i.test(l)) progress(0.92);
          if (/confirmed/i.test(l)) progress(0.96);
        },
        progress: (sent, total) => {
          if (!sending) flashLog(`Sending ${size(total)} in 98-byte messages…`);
          sending = true;
          progress((sent / total) * 0.9);
        },
      },
    );
    progress(1);
    S.flashed = { version: c.release.version, kept: true, via: 'update' };
    phase(`Done: ${c.target.name} ${c.release.version} is running and kept.`);
    $('to-6').hidden = false;
    S.reached = 6;
  } catch (e) {
    phase(`✗ ${message(e)}`);
    $('retry').hidden = false;
  } finally {
    setBusy(false);
  }
}

async function runFull(c: Choice) {
  const sess = S.session!;
  setBusy(true);
  try {
    const t = c.target;
    const data: Record<string, Uint8Array> = {};
    for (const f of t.files) {
      phase(`Downloading ${f.role} (${size(f.size)}) and checking it…`);
      data[f.role] = await releases.file(c.release, f);
    }
    const plan = planFullFlash(t, data);
    // an image for one ESP32-P4 revision doesn't boot on the other (devices/fifth/README.md)
    const rev = t.chip === 'esp32p4' ? await sess.s.revision() : undefined;
    const fit = fitBoards([t], { chip: chipId(sess.s.description), revision: rev })[0];
    if (unfit(fit, { chip: chipId(sess.s.description), revision: rev })) throw new Error(`${fit.why}. Go back and choose the build that fits.`);
    const total = plan.files.reduce((n, f) => n + f.data.length, 0);
    const before = new Map<string, number>();
    let at = 0;
    for (const f of plan.files) {
      before.set(f.role, at);
      at += f.data.length;
    }
    phase('Reading its settings and partition table before writing…');
    let last = '';
    const r = await sess.s.flash(plan, {
      log: flashLog,
      progress: (role, written, size) => {
        if (role !== last) {
          phase(`Writing ${role}…`);
          last = role;
        }
        const len = plan.files.find((f) => f.role === role)!.data.length;
        progress(((before.get(role) ?? 0) + (written / size) * len) / total);
      },
    });
    if (r.nvs) {
      const a = $<HTMLAnchorElement>('nvs');
      a.href = URL.createObjectURL(new Blob([r.nvs as BlobPart]));
      a.download = `${t.device}-settings-before-${c.release.version}.bin`;
      a.hidden = false;
    }
    phase('Written and checked (MD5). Restarting it…');
    await sess.s.restart();
    await sess.s.close();
    S.session = null;
    progress(1);
    S.flashed = { version: c.release.version, kept: false, via: 'full' };
    phase(`Done: ${t.name} ${c.release.version} written${r.tableChanged ? ', with its new partition table' : ''}. It is restarting; if it doesn’t, tap RESET.`);
    $('to-6').hidden = false;
    S.reached = 6;
  } catch (e) {
    phase(`✗ ${message(e)}`);
    flashLog('Nothing is lost: the ROM’s download mode stays, so flashing again works. Put it in download mode and retry.');
    await sess.s.close();
    S.session = null;
    $('retry').hidden = false;
  } finally {
    setBusy(false);
  }
}

// ------------------------------------------------------------------ 6: restart, host name, Wi-Fi

const sleep = (ms: number) => new Promise((r) => setTimeout(r, ms));

/** The device back on MIDI after its restart: its hello, and setup where it takes it. */
async function findAgain(device: string, timeout: number): Promise<Found<Port> | null> {
  if (!S.access) return null;
  const names = Object.fromEntries(DEVICES.map((d) => [d.name, d.id]));
  for (const end = Date.now() + timeout; Date.now() < end; ) {
    for (const p of ports(S.access)) {
      const f = await identify(p, p.name, new MidiLink(p), names).catch(() => null);
      if (f?.hello?.device === device) return f;
    }
    await sleep(1500);
  }
  return null;
}

/** A port named like the device back after its restart (a device that names its ports but doesn't speak the protocol). */
async function portsAgain(device: string, timeout: number): Promise<string | null> {
  if (!S.access) return null;
  for (const end = Date.now() + timeout; Date.now() < end; ) {
    const p = ports(S.access).find((p) => deviceByPortName(p.name)?.id === device && p.input.state === 'connected');
    if (p) return p.name;
    await sleep(1000);
  }
  return null;
}

function netWords(n: Net): string {
  switch (n.state) {
    case 'joined':
      return `on “${n.joined}” as ${n.host}.local, ${n.ip}${n.rssi ? `, signal ${n.rssi} dBm` : ''}`;
    case 'joining':
      return `joining “${n.network}”…`;
    case 'setup-network':
      return `couldn’t join${n.network ? ` “${n.network}”` : ' (no network set)'}; it opened its own network “${n.joined}” (${n.ip})`;
    default:
      return 'Wi-Fi off';
  }
}

async function enterRestart() {
  const d = S.dev!;
  const c = S.choice;
  const id = c?.target.device ?? d.id;
  if (!id) return;
  const status = $('restart');
  if (S.flashed?.via === 'update') status.textContent = `✓ It restarted into ${S.flashed.version}, passed its checks and is kept.`;
  else if (S.flashed) status.textContent = 'Waiting for it to come back over MIDI…';
  else status.textContent = 'Looking for it over MIDI…';
  $('wifi').hidden = true;
  $('wifi-elsewhere').hidden = true;
  if (!S.access) {
    status.textContent = `${S.flashed ? 'Written. ' : ''}Without Web MIDI this page can’t see it restart or set its Wi-Fi.`;
    return wifiElsewhere(id);
  }
  const info = deviceById(id);
  if (info?.usb === 'none') {
    status.textContent = S.flashed
      ? `Written. ${info.name} has no USB MIDI, so this page can’t see it restart: its screen shows it.`
      : `${info.name} has no USB MIDI, so this page can’t talk to it.`;
    return wifiElsewhere(id);
  }
  if (info?.usb === 'ports') {
    setBusy(true);
    try {
      const back = await portsAgain(id, S.flashed?.via === 'full' ? 40000 : 8000);
      status.textContent = back
        ? `✓ It restarted: its MIDI ports (“${back}”) are back.${S.flashed ? ` Its screen shows ${S.flashed.version}.` : ''}`
        : 'It hasn’t come back over MIDI yet. Restart it (its power button), then “Look for it again”.';
    } finally {
      setBusy(false);
    }
    return wifiElsewhere(id);
  }
  setBusy(true);
  try {
    S.after = await findAgain(id, S.flashed?.via === 'full' ? 40000 : 8000);
  } finally {
    setBusy(false);
  }
  const f = S.after;
  if (!f) {
    const usbMidi = (S.dev?.facts.chip ?? c?.target.chip) !== 'esp32c3';
    status.textContent = usbMidi
      ? 'It hasn’t come back over MIDI yet. Tap its RESET button, then “Look for it again”.'
      : 'It restarted, but this board has no USB MIDI, so this page can’t see it. Set it up on its own page.';
    return wifiElsewhere(id);
  }
  if (S.flashed?.via === 'full') {
    const ok = f.hello?.version === S.flashed.version;
    status.textContent = ok ? `✓ It restarted and runs ${S.flashed.version}.` : `It came back running ${f.hello?.version}, not ${S.flashed.version}.`;
    log(status.textContent);
  } else if (!S.flashed) status.textContent = `Found it: ${describe(f)}.`;
  if (!f.about) return wifiElsewhere(id, `Its firmware (${f.hello?.version}) can’t be set up over the cable yet.`);
  S.net = f.net ?? null;
  $('wifi').hidden = false;
  const host = $<HTMLInputElement>('host');
  const ssid = $<HTMLInputElement>('ssid');
  const fallback = deviceById(id)?.host ?? id.replace(/_/g, '-');
  host.value = S.net?.host ?? fallback;
  host.placeholder = fallback;
  ssid.value = S.net?.network ?? '';
  $('join-state').textContent = S.net ? `Now: ${netWords(S.net)}.` : '';
}

function wifiElsewhere(id: string, why = '') {
  const info = deviceById(id);
  const p = $('wifi-elsewhere');
  p.hidden = false;
  p.textContent = info?.setupNetwork
    ? `${why ? `${why} ` : ''}To set its Wi-Fi, join the network “${info.setupNetwork}” it opens when it can’t join one, and open http://192.168.4.1/.`
    : `${info?.name ?? id}’s firmware has no Wi-Fi to set up yet.`;
}

async function join() {
  const f = S.after;
  if (!f) return;
  const host = $<HTMLInputElement>('host').value.trim().toLowerCase();
  const ssid = $<HTMLInputElement>('ssid').value.trim();
  const pass = $<HTMLInputElement>('pass').value;
  const st = $('join-state');
  if (host && !validHost(host)) {
    st.textContent = 'A host name is a–z, 0–9 and “-”, up to 31, not starting or ending with “-”.';
    return;
  }
  setBusy(true);
  $<HTMLButtonElement>('join').disabled = true;
  try {
    const link = new MidiLink(f.port);
    await setNet(link, host === S.net?.host ? '' : host, ssid === S.net?.network && !pass ? '' : ssid, pass);
    log(`Set ${host}.local${ssid ? ` on “${ssid}”` : ''}.`);
    st.textContent = 'Saved. Joining…';
    await sleep(800);
    const n = await waitJoined(link, { state: (n) => (st.textContent = `It is ${netWords(n)}.`) });
    S.net = n;
    if (n?.state === 'joined') st.textContent = `✓ It is ${netWords(n)}.`;
    else if (n) st.textContent = `✗ It is ${netWords(n)}. Check the network’s name and password.`;
    else st.textContent = 'It didn’t say how it went.';
    log(st.textContent);
  } catch (e) {
    st.textContent = `✗ ${message(e)}`;
  } finally {
    $<HTMLButtonElement>('join').disabled = false;
    $<HTMLInputElement>('pass').value = '';
    setBusy(false);
  }
}

// ------------------------------------------------------------------ 7: open it

async function enterOpen() {
  const id = S.choice?.target.device ?? S.dev?.id ?? '';
  const info = deviceById(id);
  const conn = $('connectivity');
  const links = $('links');
  const note = $('local-note');
  if (S.after) {
    const n = await askNet(new MidiLink(S.after.port)).catch(() => null);
    if (n) S.net = n;
  }
  const n = S.net;
  links.replaceChildren();
  if (!n) {
    if (!info?.host) {
      conn.textContent = `${info?.name ?? 'It'} has no page of its own yet: it is used from its own screen and over MIDI.`;
      note.textContent = '';
      return;
    }
    conn.textContent = `This page can’t ask ${info.name} about its network.`;
    links.replaceChildren(h('a', { href: `http://${info.host}.local/`, target: '_blank', rel: 'noopener' }, `${info.host}.local`));
    note.textContent = `Once it is on your Wi-Fi, its page is at http://${info.host}.local/, unless it was given another host name.`;
    return;
  }
  if (n.state === 'joined') {
    conn.textContent = `✓ ${info?.name ?? 'It'} says it is ${netWords(n)}.`;
    const [first, ...rest] = pageLinks(n);
    links.replaceChildren(
      ...(first ? [h('a', { href: first.href, target: '_blank', rel: 'noopener', class: 'primary' }, `Open ${first.label}`)] : []),
      ...rest.map((l) => h('a', { href: l.href, target: '_blank', rel: 'noopener' }, l.label)),
    );
    note.textContent =
      'Its page opens in a new tab over plain http on your network. This page can’t test that link itself (a page on https may not reach http devices), so the check above is the device’s own word. If the name doesn’t open, your computer may not resolve .local names: use the address.';
    if (location.protocol === 'http:' && first) {
      fetch(new URL('api/manifest', first.href), { mode: 'no-cors' })
        .then(() => (note.textContent = `✓ This computer reached ${first.label}.`))
        .catch(() => (note.textContent = `✗ This computer couldn’t reach ${first.label}: try the address.`));
    }
  } else if (n.state === 'setup-network') {
    conn.textContent = `It is not on your Wi-Fi: it ${netWords(n)}.`;
    links.replaceChildren(h('a', { href: `http://${n.ip || '192.168.4.1'}/`, target: '_blank', rel: 'noopener' }, `Its setup page (after joining “${n.joined}”)`));
    note.textContent = 'Go back a step to set the network again, or join its own network and set it there.';
  } else {
    conn.textContent = `It is ${netWords(n)}.`;
    note.textContent = n.state === 'joining' ? 'Check again in a few seconds.' : 'Set its Wi-Fi in the step before.';
  }
}

// ------------------------------------------------------------------ wiring

const guard = (f: () => Promise<void> | void) => () => {
  Promise.resolve()
    .then(f)
    .catch((e) => log(`✗ ${message(e)}`));
};

for (const li of document.querySelectorAll<HTMLElement>('#steps li')) li.querySelector('button')!.onclick = () => go(Number(li.dataset.step));
for (const b of document.querySelectorAll<HTMLButtonElement>('section.step .back')) b.onclick = () => go(Number(b.dataset.to));
$('allow-midi').onclick = guard(async () => {
  try {
    await openMidi();
  } catch (e) {
    log(`✗ MIDI: ${message(e)}`);
  }
  await checkBrowser();
});
$('recheck').onclick = guard(checkBrowser);
$('to-2').onclick = () => advance(2);
$('look').onclick = guard(look);
$('serial-pick').onclick = guard(() => findBySerial(true));
$('serial-any').onclick = guard(() => findBySerial(false));
$('to-3').onclick = () => advance(3);
$('keep').onclick = guard(keepRunning);
$<HTMLSelectElement>('device-pick').onchange = guard(async () => {
  if (S.dev) S.dev.id = $<HTMLSelectElement>('device-pick').value || undefined;
  S.choice = null;
  rewind(3);
  await enterFirmware();
});
$<HTMLSelectElement>('board').onchange = guard(async () => {
  S.board = $<HTMLSelectElement>('board').value;
  S.choice = null;
  rewind(3);
  if (S.dev?.id) renderFirmware(await releasesOf(S.dev.id));
});
$('to-4').onclick = () => advance(4);
$<HTMLInputElement>('force-full').onchange = renderConfirm;
$('go').onclick = guard(start);
$('serial-go').onclick = guard(() => chooseSerialAndFlash(true));
$('serial-go-any').onclick = guard(() => chooseSerialAndFlash(false));
$('retry').onclick = () => {
  S.reached = 4;
  go(4);
};
$('to-6').onclick = () => advance(6);
$('look-after').onclick = guard(enterRestart);
$('join').onclick = guard(join);
$('to-7').onclick = () => advance(7);
$('check-net').onclick = guard(enterOpen);
$('again').onclick = () => {
  S.dev = null;
  S.choice = null;
  S.found = [];
  S.flashed = null;
  S.after = null;
  S.net = null;
  S.reached = 2;
  go(2);
};

go(1);
