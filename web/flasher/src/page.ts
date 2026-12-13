/** The standalone flasher page (index.html): pick a release, connect a device, update or flash it whole. */
import { updateAndKeep } from './flow';
import { MidiLink, midiAccess, ports, waitForReturn, type Port } from './midi';
import { Releases, fileOf, sha256, targetsFor, unhex, type Release, type Target } from './release';
import { fullFlash, planFullFlash } from './serial';
import { Updater } from './update';
import type { Status } from './wire';

const $ = <T extends HTMLElement>(id: string) => document.getElementById(id) as T;
const log = (line: string) => {
  $('log').textContent += `${line}\n`;
};
const fail = (e: unknown) => log(`✗ ${e instanceof Error ? e.message : String(e)}`);

const releases = new Releases(new URL('../firmware/', location.href).href);
let release: (Release & { dir: string }) | null = null;
let access: MIDIAccess | null = null;
let port: Port | null = null;
let status: Status | null = null;

async function loadReleases() {
  const index = await releases.index();
  const sel = $<HTMLSelectElement>('release');
  const options = [
    ...index.releases.map((r) => ({ label: `${r.version} (${r.date.slice(0, 10)})`, path: r.path })),
    ...(index.next ? [{ label: `next: ${index.next.version} (${index.next.commit.slice(0, 7)}, development)`, path: index.next.path }] : []),
  ];
  if (!options.length) throw new Error('No releases yet.');
  sel.replaceChildren(...options.map((o) => new Option(o.label, o.path)));
  sel.onchange = () => chooseRelease(sel.value).catch(fail);
  await chooseRelease(options[0].path);
}

async function chooseRelease(path: string) {
  release = await releases.release(path);
  $('release-info').textContent = `${release.version}: ${release.targets.length} builds, from ${release.commit.slice(0, 7)}.`;
  refreshBoards();
  refresh();
}

function refreshBoards() {
  const sel = $<HTMLSelectElement>('board');
  const ts = release ? (status ? targetsFor(release, status.model) : [...release.targets]) : [];
  sel.replaceChildren(...ts.map((t) => new Option(`${t.name} on ${t.board} (${t.chip}, ${t.flash_size})`, `${t.device}/${t.board}`)));
}

function chosenTarget(): Target {
  const [device, board] = $<HTMLSelectElement>('board').value.split('/');
  const t = release?.targets.find((t) => t.device === device && t.board === board);
  if (!t) throw new Error('Choose a release and a board first.');
  return t;
}

function refresh() {
  const ready = !!(release && port && status);
  $<HTMLButtonElement>('update').disabled = !ready || !!status?.pending;
  $<HTMLButtonElement>('confirm').disabled = !status?.pending;
  $<HTMLButtonElement>('bootloader').disabled = !port;
}

async function connect() {
  access = await midiAccess();
  const sel = $<HTMLSelectElement>('port');
  const list = ports(access);
  if (!list.length) throw new Error('No MIDI ports with both an input and an output. Is the device plugged in?');
  sel.replaceChildren(...list.map((p) => new Option(p.name, p.name)));
  sel.disabled = false;
  sel.onchange = () => choosePort(sel.value).catch(fail);
  await choosePort(list[0].name);
}

async function choosePort(name: string) {
  port = ports(access!).find((p) => p.name === name) ?? null;
  status = null;
  if (!port) return;
  const u = new Updater(new MidiLink(port));
  try {
    status = await u.status();
    $('device-info').textContent =
      `${status.device} ${status.version}, model ${status.model}, spare slot ${(status.slotSize / 1024).toFixed(0)} KB` +
      (status.pending ? ' · running a new firmware that awaits its checks' : '');
  } catch (e) {
    $('device-info').textContent = `${name} does not answer: is it the configuration port of a microcell device with updates?`;
    throw e;
  } finally {
    u.close();
    refreshBoards();
    refresh();
  }
}

async function update() {
  if (!release || !port || !status || !access) return;
  const [t] = targetsFor(release, status.model);
  if (!t) throw new Error(`${release.version} has no build for model ${status.model}.`);
  const f = fileOf(t, 'app');
  log(`Fetching ${f.path}…`);
  const bytes = await releases.file(release, f); // its hash and signature checked
  const bar = $<HTMLProgressElement>('progress');
  bar.hidden = false;
  const name = port.name;
  const a = access;
  const kept = await updateAndKeep(
    new MidiLink(port),
    async () => new MidiLink((port = await waitForReturn(a, name))),
    { bytes, sha256: await sha256(bytes), signature: unhex(f.signature!.ecdsa_p256), model: t.model },
    release.version,
    { say: log, progress: (sent, total) => (bar.value = sent / total) },
  );
  status = kept;
  await choosePort(name);
}

async function confirm() {
  if (!port) return;
  const u = new Updater(new MidiLink(port));
  try {
    await u.confirm();
    log('Confirmed: the running firmware is kept once its own checks pass.');
  } finally {
    u.close();
  }
  setTimeout(() => choosePort(port!.name).catch(fail), 12000);
}

async function bootloader() {
  if (!port) return;
  const u = new Updater(new MidiLink(port));
  try {
    await u.bootloader();
    log('The device is rebooting into download mode: now “Connect serial and flash”.');
  } finally {
    u.close();
  }
}

async function flash() {
  if (!navigator.serial) throw new Error('This browser has no Web Serial (use Chrome or Edge on a computer).');
  if (!release) throw new Error('Choose a release first.');
  const t = chosenTarget();
  const data: Record<string, Uint8Array> = {};
  for (const f of t.files) data[f.role] = await releases.file(release, f);
  const plan = planFullFlash(t, data);
  const serial = await navigator.serial.requestPort();
  const bar = $<HTMLProgressElement>('progress');
  bar.hidden = false;
  const r = await fullFlash(serial, plan, { log, progress: (_role, w, total) => (bar.value = w / total) });
  if (r.nvs) {
    const a = $<HTMLAnchorElement>('nvs');
    a.href = URL.createObjectURL(new Blob([r.nvs as BlobPart]));
    a.download = `${t.device}-nvs-before-${release.version}.bin`;
    a.hidden = false;
  }
  log(`Flashed ${t.device} ${release.version} on ${r.chip}${r.tableChanged ? ' (with a new partition table)' : ''}; it is restarting.`);
}

const guard = (f: () => Promise<void>) => () => f().catch(fail);
$('connect').onclick = guard(connect);
$('update').onclick = guard(update);
$('confirm').onclick = guard(confirm);
$('bootloader').onclick = guard(bootloader);
$('flash').onclick = guard(flash);
loadReleases().catch(fail);
