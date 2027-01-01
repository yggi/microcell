// What is written from a device's plain form: its tables and its board as C++ headers, its platformio.ini, and its
// builds in tools/release/targets.json; and for a device with a piece of cells its piece and its one source file. Each reads the plain form alone.
import { g6 } from './manifest.mjs';

const WROTE = (id) => `Written from ${id}'s declaration by tools/declare (npm run write); never edit by hand.`;
const PLATFORM = (v) => `https://github.com/pioarduino/platform-espressif32/releases/download/${v}/platform-espressif32.zip`;

const quote = (s) => JSON.stringify(String(s));
const upper = (s) => s.replace(/[^a-zA-Z0-9]+/g, '_').toUpperCase();
const hex = (n) => `0x${n.toString(16).toUpperCase().padStart(3, '0')}`;
const number = (v) => { const s = g6(v); return /[.e]/.test(s) ? `${s}f` : s; };
const list = (v) => [v].flat().join(', ');

/** A pin's macro: AUDIO_A_PIN, or PAD_PINS where it is several. */
export const pinMacro = (name, pin) => `${upper(name)}_PIN${Array.isArray(pin.gpio) ? 'S' : ''}`;
export const declName = (form) => upper(form.device.id);
export const versionMacro = (form) => `${upper(form.device.id)}_VERSION`;

/** src/declared.h: pins, controls, inputs, routes and the identity. Pure: the native tests and the manifest compile it. */
export function declaredHeader(form) {
  const { device: d } = form;
  const scopes = ['device', ...form.engines.map((e) => e.id)];
  // An engine's scope is the last word of its id where that tells them apart (chip_melody: MELODY)
  const last = form.engines.map((e) => e.id.split('_').pop());
  const scopeName = (s) => (s === 'device' ? 'DEVICE' : upper(new Set(last).size === last.length ? s.split('_').pop() : s));
  const options = new Map(); // the same list once
  const optionsName = (c) => {
    const key = JSON.stringify(c.options);
    if (!options.has(key)) options.set(key, { name: `OPT_${upper(c.id)}`, options: c.options });
    return options.get(key).name;
  };
  const flags = (c) => ['preset', 'persist', 'reboot', 'hidden'].filter((f) => c[f]).map((f) => `mc::CTL_${f.toUpperCase()}`).join(' | ') || '0';
  const TYPE = { float: 'Float', int: 'Int', bool: 'Bool', enum: 'Enum', trigger: 'Trigger' };
  const first = form.boards[0];
  const row = (c) => {
    const def = typeof c.def === 'object' ? pinMacro(c.def.pin, first.pins[c.def.pin]) : number(c.def);
    const nrpn = c.scope === 'device' ? `N_${upper(c.id)}` : hex(c.nrpn);
    return `  {${quote(c.id)}, ${quote(c.label)}, ${quote(c.group)}, ${scopeName(c.scope)}, mc::CtlType::${TYPE[c.type]}, ${number(c.lo)}, ${number(c.hi)}, ${def}, ${nrpn}, ` +
      `${c.cc ?? 'mc::CTL_NO_CC'}, ${flags(c)}, ${c.options ? `${optionsName(c)}, ${c.options.length}` : 'nullptr, 0'}, ${quote(c.unit ?? '')}},`;
  };
  const rows = form.controls.map(row);
  const own = form.controls.filter((c) => c.scope === 'device');
  const route = (r) => {
    const n = r.control ? hex(form.controls.find((c) => c.id === r.control).nrpn) : r.number === 'signal' ? 'mc::route::NOTE_FROM_SIGNAL' : (r.number ?? 0);
    return `  {${form.inputs.findIndex((i) => i.id === r.source)}, mc::route::T_${r.target.toUpperCase()}, ${n}, ${r.channel ?? 1}, ${number(r.lo)}, ${number(r.hi)}},  // ${r.source}`;
  };
  const defines = [
    ...Object.entries(first.pins).map(([name, p]) => [pinMacro(name, p), list(p.gpio), p.note]),
    ...Object.entries(first.define).map(([k, v]) => [k, v]),
  ];
  const out = [
    '#pragma once',
    `// ${WROTE(d.id)}`,
    `// ${d.label}'s pins, controls${form.inputs.length ? ', inputs, default routes' : ''} and identity. Pure.`,
    '#include <microcell/controls.h>',
    '',
    `// The first board's (${first.board}); platformio.ini says each board's own.`,
    ...defines.flatMap(([k, v, note]) => [`#ifndef ${k}`, `#define ${k} ${v}${note ? `  // ${note}` : ''}`, '#endif']),
    `#ifndef ${versionMacro(form)}`,
    `#define ${versionMacro(form)} ${quote(d.version)}  // a release sets it (docs/releases.md)`,
    '#endif',
    '',
    `namespace ${d.namespace} {`,
    '',
    `enum Scope : uint8_t { ${scopes.map((s, i) => `${scopeName(s)} = ${i}`).join(', ')} };`,
    '',
    '// The device\'s own controls by their addresses, pinned: never renumbered or used again.',
    'enum DeviceNrpn : uint16_t {',
    ...own.map((c) => `  N_${upper(c.id)} = ${hex(c.nrpn)},`),
    '};',
    '',
    ...[...options.values()].map((o) => `static const char* const ${o.name}[] = {${o.options.map(quote).join(', ')}};`),
    '',
    'static const mc::Control CONTROLS[] = {',
    ...rows,
    '};',
    'static constexpr uint16_t CONTROL_COUNT = sizeof(CONTROLS) / sizeof(CONTROLS[0]);',
    '',
  ];
  for (const e of form.engines) out.push(`static const char* const FACTORY_${upper(e.id)}[] = {${e.factory.map(quote).join(', ')}};`);
  if (form.engines.length)
    out.push('static const mc::EngineDecl ENGINES[] = {', ...form.engines.map((e) => `  {${quote(e.id)}, ${quote(e.label)}, ${e.bank}, ${e.factory.length}, FACTORY_${upper(e.id)}},`), '};', '');
  if (form.inputs.length)
    out.push(
      'static const mc::route::InputDecl INPUTS[] = {',
      ...form.inputs.map((i) => `  {${quote(i.id)}, ${quote(i.label)}, mc::route::KIND_${i.kind.toUpperCase()}},`),
      '};',
      'static constexpr uint8_t INPUT_DECL_COUNT = sizeof(INPUTS) / sizeof(INPUTS[0]);',
      '',
    );
  if (form.routes.length)
    out.push('static const mc::route::Route ROUTES[] = {', ...form.routes.map(route), '};', 'static constexpr uint8_t ROUTE_COUNT = sizeof(ROUTES) / sizeof(ROUTES[0]);', '');
  out.push(
    `static constexpr uint8_t SNAPSHOTS = ${form.snapshots};`,
    '',
    `static const mc::DeviceDecl ${declName(form)} = {`,
    `  ${quote(d.id)}, ${quote(d.label)}, ${versionMacro(form)}, ${d.model},`,
    `  CONTROLS, CONTROL_COUNT, ${form.engines.length ? `ENGINES, ${form.engines.length}` : 'nullptr, 0'}, {0, SNAPSHOTS, true},`,
    ...(form.inputs.length ? [`  INPUTS, INPUT_DECL_COUNT, ${form.routes.length ? 'ROUTES, ROUTE_COUNT' : 'nullptr, 0'},`] : []),
    '};',
    '',
    `}  // namespace ${d.namespace}`,
    '',
  );
  return out.join('\n');
}

/** What a device with a piece runs on, for its build: the cells library as a board builds it, and core 1 the sound's alone. */
const RUNTIME = [
  '; the cells library in floats, its frame\'s code in IRAM, its tables where the runtime puts them (microcell/rt/place.h)',
  '-mtext-section-literals',
  '-DMC_CELLS_REAL=float',
  '-DMC_CELLS_FAST=1',
  '-DMC_CELLS_HOT_MALLOC=mc_device_hot_malloc',
  '-DMC_CELLS_HOT_FREE=mc_device_hot_free',
  '-DMC_CELLS_HOT_CODE=IRAM_ATTR',
  '; no network: the log is its ring buffer alone',
  '-DMC_LOG_UDP=0',
  '; core 1 is the audio task\'s: a task that names no core runs on core 0, TinyUSB\'s among them',
  '-DARDUINO_RUNNING_CORE=0',
  '-DARDUINO_EVENT_RUNNING_CORE=0',
  '-Wl,--wrap=xTaskCreatePinnedToCore',
  '; every allocation counted by core, and the audio task\'s served from its arena (microcell/rt/memory.h)',
  '-Wl,--wrap=malloc,--wrap=free,--wrap=calloc,--wrap=realloc',
  '-Wl,--wrap=_malloc_r,--wrap=_free_r,--wrap=_calloc_r,--wrap=_realloc_r',
];

const bytes = (name, { core, code }) => {
  const b = [...Buffer.from(code, 'base64')];
  const rows = Array.from({ length: Math.ceil(b.length / 24) }, (_, i) => `  ${b.slice(24 * i, 24 * i + 24).join(', ')},`);
  return [...core.map((l) => `//   ${l}`), `static constexpr uint8_t ${name}[] = {`, ...rows, '};', ''];
};

/** src/piece.h: a device's piece as its runtime takes it (microcell/device/spec.h). Pure: the native tests play it. */
export function pieceHeader(form) {
  const { device: d, play: p, usb } = form;
  const pins = form.boards[0].pins;
  const WHAT = { tempo: 'Tempo', volume: 'Volume', knob: 'Knob', instrument: 'Instrument', processor: 'Processor' };
  const settings = form.controls.map((c) => {
    const s = p.sets[c.id];
    return `  {mc::device::Sets::${WHAT[s.what]}${s.what === 'knob' ? `, ${quote(s.cell)}` : s.at !== undefined ? `, "", ${s.at}` : ''}},  // ${c.id}`;
  });
  const at = (input) => form.inputs.findIndex((i) => i.id === input || i.id === `${input}.1`);
  const keys = p.keys[0];
  const pots = form.drivers.filter((x) => x.is === 'analog');
  const pin = (name) => (pins[name] ? pinMacro(name, pins[name]) : '-1');
  return [
    '#pragma once',
    `// ${WROTE(d.id)}`,
    `// ${d.label}'s piece of cells, as yggi/cells ${p.cells} writes it in bytecode, and what its pins do with it. Pure.`,
    '#include <microcell/device/spec.h>',
    '',
    '#include "declared.h"',
    '',
    `namespace ${d.namespace} {`,
    '',
    '// The instrument, by its core:',
    ...bytes('INSTRUMENT', p.instrument),
    ...(p.processor ? ['// What its keys pass before it:', ...bytes('PROCESSOR', p.processor)] : []),
    '// What each control sets, in their order',
    'static constexpr mc::device::Setting SETTINGS[] = {',
    ...settings,
    '};',
    'static_assert(sizeof(SETTINGS) / sizeof(SETTINGS[0]) == CONTROL_COUNT, "a setting for every control");',
    '',
    ...(keys
      ? [
          `static constexpr uint8_t PADS[] = {${pinMacro(keys.input, pins[keys.input])}};`,
          `static constexpr mc::device::Step PLAYS[] = {${keys.plays.map((s) => `{${s.length}, {${s.join(', ')}}}`).join(', ')}};`,
          '',
        ]
      : []),
    ...(pots.length ? [`static constexpr mc::device::Pot POTS[] = {${pots.map((x) => `{${pinMacro(x.pins[0], pins[x.pins[0]])}, ${at(x.id)}}`).join(', ')}};`, ''] : []),
    `static const char* const USB_PORTS[] = {${usb.ports.map(quote).join(', ')}};`,
    '',
    'static const mc::device::Spec SPEC = {',
    `  ${declName(form)}, ${quote(d.id)}, ${quote(usb.maker)}, USB_PORTS, SETTINGS, ${number(p.bpm)}, ${quote(p.voice)},`,
    `  {INSTRUMENT, sizeof(INSTRUMENT)}, ${p.processor ? '{PROCESSOR, sizeof(PROCESSOR)}' : '{}'},`,
    `  ${keys ? `{PADS, PLAYS, ${keys.plays.length}, ${at(keys.input)}, ${keys.key}}` : '{}'},`,
    `  ${pots.length ? `POTS, ${pots.length}` : 'nullptr, 0'},`,
    `  ${pin('i2s_data')}, ${pin('i2s_bit_clock')}, ${pin('i2s_word_clock')}, ${pin('amp_gain')}, ${pin('led')},`,
    '};',
    '',
    `}  // namespace ${d.namespace}`,
    '',
  ].join('\n');
}

/** src/device.cpp: the firmware's one source file. */
export const deviceSource = ({ device: d }) => [
  `// ${WROTE(d.id)}`,
  `// ${d.label}'s firmware: its declaration, run by the library.`,
  '#include <microcell/device/run.h>',
  '',
  '#include "piece.h"',
  '',
  `MC_DEVICE(${d.namespace}::SPEC, ${quote(d.id)}, ${d.model})`,
  '',
].join('\n');

/** src/declared_board.h: its names in NVS, on USB and on the network. */
export function boardHeader(form) {
  const { device: d, usb, network: n } = form;
  return [
    '#pragma once',
    `// ${WROTE(d.id)}`,
    ...(n ? ['#include <microcell/net_shell.h>'] : []),
    '#include <cstdint>',
    '',
    `namespace board::${d.id} {`,
    '',
    `constexpr const char* NVS_APP_NS       = ${quote(d.id)};`,
    ...(n ? ['constexpr const char* NVS_WIFI_NS      = "wifi";'] : []),
    `constexpr const char* USB_PRODUCT_NAME = ${quote(usb.name)};`,
    `constexpr const char* USB_MANUFACTURER = ${quote(usb.maker)};`,
    '// USB-MIDI cables: the first for music (and control on the management channel, when that is on), the last the',
    '// configuration port (the control protocol on every channel).',
    `constexpr uint8_t     CONFIG_CABLE     = ${usb.ports.length - 1};`,
    `inline const char* const USB_CABLE_NAMES[] = {${usb.ports.map(quote).join(', ')}};`,
    ...(n
      ? [
          '',
          'inline const mc::NetShellConfig NET_CONFIG = {',
          `  ${quote(n.access_point)},  // apSsid`,
          `  ${quote(n.password)},  // apPass`,
          `  ${quote(n.host)},  // defaultHost (${n.host}.local)`,
          '  9000,  // staTimeoutMs',
          '  6144,  // taskStack',
          '  1,  // taskPrio (below the realtime tasks)',
          '  0,  // taskCore (Core 0)',
          `  ${!n.power_save}  // disableWifiPowerSave`,
          '};',
        ]
      : []),
    '',
    `}  // namespace board::${d.id}`,
    '',
  ].join('\n');
}

/** platformio.ini: an env a board, those for updates over Wi-Fi, for proving rollback, and for the native tests. */
export function platformioIni(form) {
  const { device: d, build: b, network: n } = form;
  const out = [`; ${WROTE(d.id)}`, ...d.about.split('\n').filter(Boolean).map((l) => `; ${l}`), ''];
  const section = (name, lines) => out.push(`[${name}]`, ...lines, '');
  section('platformio', [`default_envs = ${form.boards[0].env}`]);
  section('env', [
    `platform = ${PLATFORM(b.platform)}`,
    'framework = arduino',
    'lib_extra_dirs = ../../lib',
    '; Pinned: changed only by a full flash over USB, never by an update (docs/releases.md)',
    `board_build.partitions = ${b.partitions}`,
    'monitor_speed = 115200',
    ...(b.libraries.length ? ['lib_deps =', ...b.libraries.map((l) => `    ${l}`)] : []),
    'build_flags =',
    `    -O${b.optimize}`,
    '    -DCORE_DEBUG_LEVEL=1',
  ]);
  for (const x of form.boards) {
    const device = x.usb === 'device';
    out.push(`; ${x.board}`);
    section(`env:${x.env}`, [
      `board = ${x.platformio}`,
      ...(x.flash ? [`board_upload.flash_size = ${x.flash}`, `board_upload.maximum_size = ${parseInt(x.flash) * 1024 * 1024}`] : []),
      ...(device ? ['build_unflags =', '    -DARDUINO_USB_MODE=1', '    -DARDUINO_USB_CDC_ON_BOOT=1', ...(form.play ? ['    -DARDUINO_RUNNING_CORE=1', '    -DARDUINO_EVENT_RUNNING_CORE=1'] : [])] : ['lib_ignore = USB']),
      'build_flags =',
      '    ${env.build_flags}',
      `    -DARDUINO_USB_MODE=${device ? 0 : 1}`,
      `    -DARDUINO_USB_CDC_ON_BOOT=${device ? 0 : 1}`,
      `    -DMC_ENABLE_USB_DEVICE_MIDI=${device ? 1 : 0}`,
      ...Object.entries(x.pins).map(([name, p]) => `    -D${pinMacro(name, p)}=${[p.gpio].flat().join(',')}`),
      ...Object.entries(x.define).map(([k, v]) => `    -D${k}=${v}`),
      ...(form.play ? RUNTIME.map((l) => `    ${l}`) : []),
    ]);
  }
  const main = form.boards[0];
  if (b.rollback_tests) {
    out.push(
      '; Builds that must be rolled back, to prove rollback on a unit (docs/releases.md): flash a good build first, then send',
      '; one as an update. stall never reports setup; crash aborts 5 s after boot.',
    );
    for (const [name, n] of [['stall', 1], ['crash', 2]])
      section(`env:selftest-${name}`, [`extends = env:${main.env}`, 'build_flags =', `    \${env:${main.env}.build_flags}`, `    -DMC_OTA_SELFTEST=${n}`]);
  }
  // The first board of each chip, updated over Wi-Fi: the S3's plain, another chip's with its name after it
  const chips = form.boards.filter((x, i) => form.boards.findIndex((y) => y.chip === x.chip) === i);
  const suffix = (x) => (x === main ? '' : `-${x.chip.replace(/^esp32/, '')}`);
  if (n?.updates.includes('http')) {
    out.push(`; Updates over Wi-Fi (${n.host}.local), as the web page's "Upload & flash"`);
    for (const x of chips)
      section(`env:ota${suffix(x)}`, [`extends = env:${x.env}`, 'upload_protocol = custom', `upload_command = curl --fail --progress-bar -F "update=@$SOURCE" http://${n.host}.local/update`]);
  }
  if (n?.updates.includes('espota')) {
    out.push('; ArduinoOTA');
    for (const x of chips) section(`env:espota${suffix(x)}`, [`extends = env:${x.env}`, 'upload_protocol = espota', `upload_port = ${n.host}.local`]);
  }
  if (b.native_tests) {
    out.push('; The pure parts tested on the computer');
    section('env:native', ['platform = native', 'framework =', 'build_src_filter = -<*>', 'test_build_src = no', 'build_flags =', '  -std=c++17', '  -Wall', '  -Wextra']);
  }
  return `${out.join('\n').trimEnd()}\n`;
}

/** tools/release/targets.json with this device's builds as declared, where they were (a new device's at the end). */
export function withTargets(data, form) {
  const mine = form.boards.map((b) => ({
    device: form.device.id, name: form.device.label, model: form.device.model, env: b.env, board: b.board, chip: b.chip,
    controls: form.play ? 'src/declared.h' : 'src/controls.h', decl: `${form.device.namespace}::${declName(form)}`, version_macro: versionMacro(form),
  }));
  const at = data.targets.findIndex((t) => t.device === form.device.id);
  const rest = data.targets.filter((t) => t.device !== form.device.id);
  const i = at < 0 ? rest.length : at;
  return { ...data, targets: [...rest.slice(0, i), ...mine, ...rest.slice(i)] };
}
