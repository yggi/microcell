/**
 * The standalone flasher page (index.html): finds microcell devices over MIDI by itself, picks the
 * release and the device's builds, and offers an update over MIDI where its firmware takes one;
 * else, or when nothing answers, a guided full flash over USB serial.
 */
import { deviceOf, identify, offerFor, type Found } from './discover';
import { updateAndKeep } from './flow';
import { MidiLink, midiAccess, ports, waitForReturn, type Port } from './midi';
import { Releases, fileOf, sha256, unhex, type Release, type Target } from './release';
import { fullFlash, planFullFlash } from './serial';
import { Updater } from './update';

const $ = <T extends HTMLElement>(id: string) => document.getElementById(id) as T;
const log = (line: string) => {
  $('log').textContent += `${line}\n`;
};
const fail = (e: unknown) => {
  const message = e instanceof Error ? e.message : String(e);
  log(`✗ ${message}`);
  $('offer').textContent = message;
};

/** USB vendors a microcell board's serial port comes from: Espressif's own USB, Silicon Labs, WCH, FTDI. */
const SERIAL_VENDORS = [0x303a, 0x10c4, 0x1a86, 0x0403];

const releases = new Releases(new URL('../firmware/', location.href).href);
let release: (Release & { dir: string }) | null = null;
let access: MIDIAccess | null = null;
let found: Found<Port>[] = [];
let chosen: Found<Port> | undefined;
let busy = false;

/** Each device's name in the releases, to its id: what a port's name is read as. */
const deviceNames = (): Record<string, string> => Object.fromEntries((release?.targets ?? []).map((t) => [t.name, t.device]));

async function loadReleases() {
  const index = await releases.index();
  const sel = $<HTMLSelectElement>('release');
  const options = [
    ...index.releases.map((r) => ({ label: `${r.version} (${r.date.slice(0, 10)})`, path: r.path })),
    ...(index.next ? [{ label: `latest build of main: ${index.next.version} (${index.next.commit.slice(0, 7)})`, path: index.next.path }] : []),
  ];
  if (!options.length) throw new Error('No firmware is published yet.');
  sel.replaceChildren(...options.map((o) => new Option(o.label, o.path)));
  sel.onchange = () => chooseRelease(sel.value).catch(fail);
  await chooseRelease(options[0].path);
}

async function chooseRelease(path: string) {
  release = await releases.release(path);
  $('release-info').textContent = `${release.version}, built from ${release.commit.slice(0, 7)} on ${release.date.slice(0, 10)}${release.channel === 'release' ? '' : ' (a development build)'}.`;
  render();
}

/** The builds the chosen device takes: its own where it is known, else every one. */
function targets(): Target[] {
  const all = release?.targets ?? [];
  const id = chosen && deviceOf(chosen);
  const own = id ? all.filter((t) => t.device === id) : [];
  return own.length ? own : [...all];
}

function chosenTarget(): Target {
  const [device, board] = $<HTMLSelectElement>('board').value.split('/');
  const t = release?.targets.find((t) => t.device === device && t.board === board);
  if (!t) throw new Error('Choose a release and a board first.');
  return t;
}

/** A device's name as its releases say it (`ChromaField`), else its id. */
const nameOf = (f: Found): string => {
  const id = deviceOf(f);
  return release?.targets.find((t) => t.device === id)?.name ?? id ?? f.name;
};

function render() {
  const board = $<HTMLSelectElement>('board');
  const was = board.value;
  const ts = targets();
  board.replaceChildren(...ts.map((t) => new Option(`${t.name} on ${t.board} (${t.chip}, ${t.flash_size})`, `${t.device}/${t.board}`)));
  if (ts.some((t) => `${t.device}/${t.board}` === was)) board.value = was;

  const pick = $<HTMLSelectElement>('pick');
  $('pick-wrap').hidden = found.length < 2;
  pick.replaceChildren(...found.map((f, i) => new Option(`${nameOf(f)} on ${f.name}`, String(i))));
  if (chosen) pick.value = String(found.indexOf(chosen));

  $('device').textContent = chosen
    ? `${nameOf(chosen)} on “${chosen.name}”${chosen.status ? ` · spare slot ${(chosen.status.slotSize / 1024).toFixed(0)} KB` : ''}`
    : access
      ? `No microcell device answered on ${ports(access).length} MIDI port${ports(access).length === 1 ? '' : 's'}.`
      : 'MIDI is not open yet.';

  const offer = offerFor(chosen, release?.version);
  $('offer').textContent = offer.words;
  const update = $<HTMLButtonElement>('update');
  update.hidden = offer.kind !== 'update';
  update.textContent = `Update to ${release?.version ?? '…'}`;
  update.disabled = busy || !release;
  $<HTMLButtonElement>('confirm').hidden = offer.kind !== 'keep';
  $<HTMLButtonElement>('confirm').disabled = busy;
  if (offer.kind === 'full') $<HTMLDetailsElement>('full').open = true;
  // a device whose firmware takes updates reboots into download mode by itself (48); others by hand
  $('bootloader').hidden = !chosen?.status;
  $('by-hand').hidden = !!chosen?.status;
  $<HTMLButtonElement>('flash').disabled = busy;
}

/** Every port asked who it is; the first microcell device found is chosen. */
async function look() {
  if (busy) return;
  busy = true;
  try {
    access ??= await midiAccess();
    $('device').textContent = 'Looking for microcell devices over MIDI…';
    const names = deviceNames();
    const next: Found<Port>[] = [];
    for (const p of ports(access)) {
      const link = new MidiLink(p);
      const f = await identify(p, p.name, link, names).catch(() => null);
      if (f) next.push(f);
    }
    // a device answering is preferred to a guess by its port's name
    found = next.sort((a, b) => Number(!!b.hello) - Number(!!a.hello));
    const keep = chosen && found.find((f) => f.name === chosen!.name);
    chosen = keep ?? found[0];
    if (chosen) log(`Found ${nameOf(chosen)} on ${chosen.name}${chosen.status ? `, running ${chosen.status.version}` : chosen.hello ? `, running ${chosen.hello.version} (no updates over MIDI)` : ' (not answering)'}.`);
  } finally {
    busy = false;
    render();
  }
}

/** Looked again when ports come or go, unless something is running. */
let settle: ReturnType<typeof setTimeout> | undefined;
function watch() {
  access?.addEventListener('statechange', () => {
    clearTimeout(settle);
    settle = setTimeout(() => look().catch(fail), 1000);
  });
}

async function update() {
  if (!release || !chosen?.status || !access) return;
  const t = chosenTarget();
  const f = fileOf(t, 'app');
  busy = true;
  render();
  try {
    log(`Fetching ${f.path}…`);
    const bytes = await releases.file(release, f); // its hash and signature checked
    const bar = $<HTMLProgressElement>('progress');
    bar.hidden = false;
    const name = chosen.name;
    const a = access;
    let port = chosen.port;
    await updateAndKeep(
      new MidiLink(port),
      async () => new MidiLink((port = await waitForReturn(a, name))),
      { bytes, sha256: await sha256(bytes), signature: unhex(f.signature!.ecdsa_p256), model: t.model },
      release.version,
      {
        say: (l) => {
          $('offer').textContent = l;
          log(l);
        },
        progress: (sent, total) => (bar.value = sent / total) },
    );
  } finally {
    busy = false;
  }
  await look();
}

async function confirm() {
  if (!chosen) return;
  const u = new Updater(new MidiLink(chosen.port));
  try {
    await u.confirm();
    log('Confirmed: the running firmware is kept once its own checks pass.');
  } finally {
    u.close();
  }
  setTimeout(() => look().catch(fail), 12000);
}

async function bootloader() {
  if (!chosen) return;
  const u = new Updater(new MidiLink(chosen.port));
  try {
    await u.bootloader();
    log('It is rebooting into download mode: now choose its serial port.');
  } finally {
    u.close();
  }
}

async function flash(filtered: boolean) {
  if (!navigator.serial) throw new Error('This browser has no Web Serial: use Chrome or Edge on a computer.');
  if (!release) throw new Error('Choose a release first.');
  const t = chosenTarget();
  let serial: SerialPort;
  try {
    serial = await navigator.serial.requestPort(filtered ? { filters: SERIAL_VENDORS.map((usbVendorId) => ({ usbVendorId })) } : {});
  } catch {
    throw new Error('No serial port chosen. Is the device in download mode (step 1)?');
  }
  busy = true;
  render();
  try {
    const data: Record<string, Uint8Array> = {};
    for (const f of t.files) data[f.role] = await releases.file(release, f);
    const plan = planFullFlash(t, data);
    const bar = $<HTMLProgressElement>('progress');
    bar.hidden = false;
    const r = await fullFlash(serial, plan, { log, progress: (_role, w, total) => (bar.value = w / total) });
    if (r.nvs) {
      const a = $<HTMLAnchorElement>('nvs');
      a.href = URL.createObjectURL(new Blob([r.nvs as BlobPart]));
      a.download = `${t.device}-nvs-before-${release.version}.bin`;
      a.hidden = false;
    }
    const done = `Flashed ${t.name} ${release.version} on ${r.chip}${r.tableChanged ? ', with its new partition table' : ''}. It is restarting; if it doesn't, tap RESET.`;
    log(done);
    $('offer').textContent = done;
  } finally {
    busy = false;
  }
  setTimeout(() => look().catch(fail), 4000);
}

const guard = (f: () => Promise<void>) => () => f().catch(fail);
$('look').onclick = guard(look);
$('update').onclick = guard(update);
$('confirm').onclick = guard(confirm);
$('bootloader').onclick = guard(bootloader);
$('flash').onclick = guard(() => flash(true));
$('any-port').onclick = guard(() => flash(false));
$<HTMLSelectElement>('pick').onchange = () => {
  chosen = found[Number($<HTMLSelectElement>('pick').value)];
  render();
};

loadReleases()
  .then(() => look())
  .then(watch)
  .catch(fail);
