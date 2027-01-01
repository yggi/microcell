// The manifest a device says over SysEx, from its plain form: byte for byte what controls.h's appendManifest writes
// (test/ compiles that and compares), so a host or a page knows a device before it is built.

/** C's %.6g of a float. */
export function g6(x) {
  const v = Math.fround(x);
  if (v === 0) return '0';
  const e = Number(v.toExponential(5).split('e')[1]);
  if (e < -4 || e >= 6) {
    const [m, x10] = v.toExponential(5).split('e');
    const n = Number(x10);
    return `${m.replace(/\.?0+$/, '')}e${n < 0 ? '-' : '+'}${String(Math.abs(n)).padStart(2, '0')}`;
  }
  const s = v.toFixed(5 - e);
  return s.includes('.') ? s.replace(/\.?0+$/, '') : s;
}

const str = (s) => `"${[...String(s)].filter((c) => c >= ' ' && c < '\x80').map((c) => (c === '"' || c === '\\' ? `\\${c}` : c)).join('')}"`;

export const valueOf = (def, board) => (typeof def === 'object' ? [board.pins[def.pin].gpio].flat()[0] : def);

export function manifest(form, board = form.boards[0], version = form.device.version) {
  const d = form.device;
  const control = (c) =>
    `{"id":${str(c.id)},"label":${str(c.label)},"group":${str(c.group)},"scope":${str(c.scope)},"type":"${c.type}"` +
    `,"lo":${g6(c.lo)},"hi":${g6(c.hi)},"def":${g6(valueOf(c.def, board))},"nrpn":${c.nrpn}` +
    (c.cc !== undefined ? `,"cc":${c.cc}` : '') +
    (c.unit ? `,"unit":${str(c.unit)}` : '') +
    ['preset', 'persist', 'reboot', 'hidden'].map((f) => (c[f] ? `,"${f}":true` : '')).join('') +
    (c.options ? `,"options":[${c.options.map(str)}]` : '') +
    '}';
  const route = (r) =>
    `{"source":${str(r.source)},"target":"${r.target}"` +
    (r.control ? `,"control":${str(r.control)}` : `,"channel":${r.channel}`) +
    (r.target === 'bend' || r.target === 'channel_pressure' ? '' : `,"number":${r.control ? form.controls.find((c) => c.id === r.control).nrpn : r.number === 'signal' ? '"signal"' : r.number}`) +
    `,"lo":${g6(r.lo)},"hi":${g6(r.hi)}}`;
  return (
    `{"protocol":1,"device":${str(d.id)},"label":${str(d.label)},"version":${str(version)}` +
    `,"snapshots":{"bank":0,"slots":${form.snapshots},"storable":true}` +
    `,"engines":[${form.engines.map((e) => `{"id":${str(e.id)},"label":${str(e.label)},"bank":${e.bank},"factory":[${e.factory.map(str)}]}`)}]` +
    `,"controls":[${form.controls.map(control)}]` +
    (form.inputs.length ? `,"inputs":[${form.inputs.map((i) => `{"id":${str(i.id)},"label":${str(i.label)},"kind":"${i.kind}"}`)}]` : '') +
    (form.routes.length ? `,"routes":[${form.routes.map(route)}]` : '') +
    '}'
  );
}
