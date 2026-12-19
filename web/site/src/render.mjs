// The homepage and a page for each device, as HTML strings, from the devices readDevices() gives.
// Everything drawn is the picture chip's: titles in its font, colours from its palette.
import { Marked } from 'marked';
import { colour, pixelIcon, pixelText, pixelWords } from './chip.mjs';
import { STATUSES } from './read.mjs';

export const esc = (s) =>
  String(s ?? '').replace(/[&<>"']/g, (c) => ({ '&': '&amp;', '<': '&lt;', '>': '&gt;', '"': '&quot;', "'": '&#39;' })[c]);

const slug = (s) => String(s).toLowerCase().replace(/[^a-z0-9]+/g, '-').replace(/^-|-$/g, '');

/** The palette as CSS variables, --<hue>-<row>, so the stylesheet names cell-phone's colours. */
export function paletteCss(pal) {
  const vars = [];
  pal.rows.forEach((row, r) =>
    pal.names.forEach((name, c) => {
      if (name) vars.push(`--${name}-${row}:${pal.master[r * 16 + c]}`);
    }),
  );
  return `:root{${vars.join(';')}}`;
}

/** A device's colours: its card (hue), the ink drawn on it, and their shades. */
function looks(pal, d) {
  const hue = d.look.hue;
  const ink = d.look.ink;
  const base = (spec) => (spec.startsWith('#') ? null : spec.split('.')[0]);
  const shade = (spec, row) => (base(spec) ? colour(pal, `${base(spec)}.${row}`) : colour(pal, spec));
  return {
    hue: colour(pal, hue),
    hueDeep: shade(hue, 'deep'),
    huePale: shade(hue, 'pale'),
    ink: colour(pal, ink),
    inkDeep: shade(ink, 'deep'),
  };
}

const style = (l) => `--hue:${l.hue};--hue-deep:${l.hueDeep};--hue-pale:${l.huePale};--ink:${l.ink};--ink-deep:${l.inkDeep}`;

function icon(pal, d, cls) {
  const l = looks(pal, d);
  return pixelIcon(d.icon, { '#': l.inkDeep, '+': l.ink, o: colour(pal, 'grey.pale'), '-': l.hueDeep, x: '#000000' }, cls);
}

function meter(status) {
  const s = STATUSES[status];
  const cells = [1, 2, 3].map((i) => `<i class="${i <= s.level ? 'on' : ''}"></i>`).join('');
  return `<span class="meter" title="${esc(s.label)}">${cells}</span>`;
}

function statusBar(font, { count, here }) {
  return `<header class="status">
  <a class="brand" href="${here}">${pixelText(font, 'MICROCELL')}</a>
  <span>${pixelText(font, `${count} DEVICES`)}</span>
  <span class="battery" aria-hidden="true"><i></i></span>
</header>
<div class="zig" aria-hidden="true"></div>`;
}

function bar(font, buttons) {
  return `<nav class="bar">${buttons
    .map((b) => (b ? `<a href="${esc(b.href)}"${b.rel ? ` rel="${b.rel}"` : ''}>${pixelText(font, b.label)}</a>` : '<span></span>'))
    .join('')}</nav>`;
}

function page({ title, description, css, depth, body }) {
  const up = '../'.repeat(depth);
  return `<!doctype html>
<html lang="en">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width, initial-scale=1">
<title>${esc(title)}</title>
<meta name="description" content="${esc(description)}">
<meta name="theme-color" content="#000000">
<link rel="stylesheet" href="${up}site.css?v=${css}">
</head>
<body>
${body}
</body>
</html>
`;
}

/** Pictures this small are pixel art, drawn at whole pixels when they are scaled up. */
const pixelArt = (shot) => shot.width <= 480 && shot.height <= 480;

/** A screenshot as an <img>, its size given so the page doesn't move as it loads. */
function shot(s, prefix, { cls = '', lazy = true } = {}) {
  const c = [cls, pixelArt(s) ? 'pixel' : ''].filter(Boolean).join(' ');
  return `<img src="${esc(prefix + s.src)}" alt="${esc(s.caption)}" width="${s.width}" height="${s.height}"${c ? ` class="${c}"` : ''}${lazy ? ' loading="lazy"' : ''}>`;
}

/** A card's screen: its device's screenshots stacked, the first showing; ROTATE turns them. */
function cardScreen(d) {
  if (!d.screenshots.length) return '';
  const prefix = `devices/${d.device}/`;
  return `<span class="screen" aria-hidden="true">${d.screenshots.map((s, i) => shot(s, prefix, { cls: i ? '' : 'on', lazy: i > 0 })).join('')}</span>`;
}

/**
 * The home's cards turn their screenshots, one every few seconds, each card a beat after the one
 * before so they don't all change at once; not while a card is pointed at, the page is hidden or
 * the reader asks for less motion. Without it each card shows its first.
 */
export const ROTATE = `<script>
(() => {
  if (matchMedia('(prefers-reduced-motion: reduce)').matches) return;
  const every = 3200;
  document.querySelectorAll('.card .screen').forEach((screen, k) => {
    const shots = [...screen.querySelectorAll('img')];
    if (shots.length < 2) return;
    const card = screen.closest('.card');
    let i = 0, held = false;
    card.addEventListener('pointerenter', () => (held = true));
    card.addEventListener('pointerleave', () => (held = false));
    card.addEventListener('focus', () => (held = true));
    card.addEventListener('blur', () => (held = false));
    setTimeout(() => setInterval(() => {
      if (held || document.hidden) return;
      shots[i].classList.remove('on');
      i = (i + 1) % shots.length;
      shots[i].classList.add('on');
    }, every), (k * 700) % every);
  });
})();
</script>`;

/**
 * A device page's gallery: its screenshots side by side in a strip that scrolls a picture at a
 * time (by a swipe, the arrows or a thumbnail), the caption under each. Without a script it is
 * still the strip, scrolled by hand.
 */
function gallery(ctx, d) {
  const shots = d.screenshots;
  if (!shots.length) return '';
  const many = shots.length > 1;
  return `<section class="gallery" aria-label="Screenshots">
  <h2>${pixelText(ctx.font, 'SCREENS')}<span class="n">${shots.length}</span></h2>
  <div class="stage">
    <div class="strip" tabindex="0">
${shots.map((s, i) => `      <figure id="screen-${i + 1}">${shot(s, '', { lazy: i > 0 })}${s.caption ? `<figcaption>${esc(s.caption)}</figcaption>` : ''}</figure>`).join('\n')}
    </div>
${many ? `    <button class="step prev" type="button" aria-label="Previous screenshot">${pixelText(ctx.font, '<')}</button>
    <button class="step next" type="button" aria-label="Next screenshot">${pixelText(ctx.font, '>')}</button>` : ''}
  </div>
${many ? `  <ol class="thumbs">${shots.map((s, i) => `<li><a href="#screen-${i + 1}"${i ? '' : ' aria-current="true"'}>${shot(s, '', { lazy: true })}</a></li>`).join('')}</ol>` : ''}
</section>`;
}

/** The gallery's arrows and thumbnails scroll its strip, and the thumbnail of what shows is marked. */
export const GALLERY = `<script>
(() => {
  const g = document.querySelector('.gallery');
  if (!g) return;
  const strip = g.querySelector('.strip');
  const figures = [...strip.querySelectorAll('figure')];
  const thumbs = [...g.querySelectorAll('.thumbs a')];
  const at = () => Math.round(strip.scrollLeft / strip.clientWidth);
  const go = (i) => strip.scrollTo({ left: ((i + figures.length) % figures.length) * strip.clientWidth, behavior: 'smooth' });
  g.querySelector('.prev')?.addEventListener('click', () => go(at() - 1));
  g.querySelector('.next')?.addEventListener('click', () => go(at() + 1));
  thumbs.forEach((t, i) => t.addEventListener('click', (e) => { e.preventDefault(); go(i); }));
  strip.addEventListener('keydown', (e) => {
    if (e.key === 'ArrowLeft' || e.key === 'ArrowRight') { e.preventDefault(); go(at() + (e.key === 'ArrowLeft' ? -1 : 1)); }
  });
  strip.addEventListener('scroll', () => {
    const i = at();
    thumbs.forEach((t, j) => (j === i ? t.setAttribute('aria-current', 'true') : t.removeAttribute('aria-current')));
  }, { passive: true });
})();
</script>`;

/** The homepage: the family in a block, then a card a device, as cell-phone's home is a card an app. */
export function renderHome(ctx) {
  const { font, pal, devices, repo, cssHash } = ctx;
  const cards = devices
    .map(
      (d) => `<li><a class="card" href="devices/${esc(d.device)}/" style="${style(looks(pal, d))}">
  ${icon(pal, d, 'icon')}
  <span class="name">${pixelWords(font, d.name.toUpperCase())}</span>
  ${cardScreen(d)}<span class="tag">${esc(d.tagline)}</span>
  <span class="foot">${meter(d.status)}<span class="role">${pixelText(font, d.role.toUpperCase())}</span></span>
</a></li>`,
    )
    .join('\n');
  const body = `${statusBar(font, { count: devices.length, here: './' })}
<main class="home">
  <section class="sim">
    <h1>${pixelText(font, 'MICROCELL')}</h1>
    <p>Firmware for musical microcontrollers: synths, lights, controllers and toys on ESP32s, built from one library and spoken to over MIDI. Part of the <a href="https://github.com/yggi/cells">cells</a> family, managed by <a href="https://yggi.github.io/cell-universe/">cell-universe</a>.</p>
  </section>
  <ul class="grid">
${cards}
  </ul>
  <p class="tip">${pixelText(font, 'TAP A DEVICE TO OPEN IT')}</p>
</main>
${bar(font, [{ label: 'FLASHER', href: 'flasher/' }, { label: 'SOURCE', href: repo, rel: 'external' }, { label: 'RELEASES', href: `${repo}/releases`, rel: 'external' }])}
${devices.some((d) => d.screenshots.length > 1) ? ROTATE : ''}`;
  return page({ title: 'microcell', description: 'Firmware for musical microcontrollers: every device of the microcell family.', css: cssHash, depth: 0, body });
}

/** Markdown to HTML: headings in the font, links and pictures beside the page resolved. */
function markdown(ctx, d, text) {
  const { font, repo, branch } = ctx;
  const base = `${repo}/blob/${branch}/devices/${d.device}/`;
  const pictures = [];
  const md = new Marked({
    gfm: true,
    renderer: {
      heading({ tokens, depth, text: raw }) {
        const plain = tokens.map((t) => t.text ?? t.raw ?? '').join('') || raw;
        if (depth > 3) return `<h${depth}>${this.parser.parseInline(tokens)}</h${depth}>`;
        return `<h${depth + 1} id="${slug(plain)}">${pixelWords(font, plain.toUpperCase())}</h${depth + 1}>`;
      },
      link({ href, title, tokens }) {
        const external = /^[a-z][a-z0-9+.-]*:/i.test(href);
        const url = external || href.startsWith('#') ? href : new URL(href, base).href;
        return `<a href="${esc(url)}"${title ? ` title="${esc(title)}"` : ''}>${this.parser.parseInline(tokens)}</a>`;
      },
      image({ href, title, text }) {
        const external = /^[a-z][a-z0-9+.-]*:/i.test(href) || href.startsWith('/');
        if (!external) {
          if (href.split('/').includes('..')) throw new Error(`devices/${d.device}/device.md: a picture must sit beside the page: ${href}`);
          pictures.push(href);
        }
        return `<img src="${esc(href)}" alt="${esc(text)}"${title ? ` title="${esc(title)}"` : ''} loading="lazy">`;
      },
    },
  });
  return { html: md.parse(text), pictures };
}

function range(c) {
  if (c.type === 'enum' && c.options) return c.options.join(', ');
  if (c.type === 'bool') return 'on / off';
  if (c.type === 'trigger') return 'trigger';
  const u = c.unit ? ` ${c.unit}` : '';
  return c.lo !== undefined && c.hi !== undefined ? `${c.lo} to ${c.hi}${u}` : c.type;
}

function controls(ctx, m) {
  if (!m || !m.controls.length) return '';
  const groups = new Map();
  for (const c of m.controls) {
    if (!groups.has(c.group)) groups.set(c.group, []);
    groups.get(c.group).push(c);
  }
  const blocks = [...groups]
    .map(
      ([g, cs]) => `<details>
  <summary>${pixelText(ctx.font, g.toUpperCase())}<span class="n">${cs.length}</span></summary>
  <table>
    <thead><tr><th>Control</th><th>Takes</th><th>Default</th><th>CC</th><th>NRPN</th></tr></thead>
    <tbody>
${cs.map((c) => `      <tr><td>${esc(c.label)}<code>${esc(c.id)}</code></td><td>${esc(range(c))}</td><td>${esc(c.type === 'enum' && c.options ? c.options[c.def] ?? c.def : c.def)}</td><td>${c.cc ?? ''}</td><td>${c.nrpn ?? ''}</td></tr>`).join('\n')}
    </tbody>
  </table>
</details>`,
    )
    .join('\n');
  return `<section class="controls">
  <h2>${pixelText(ctx.font, 'CONTROLS')}</h2>
  <p class="lead">${m.controls.length} controls in ${groups.size} groups, declared once in the firmware's controls table: its web page, cell-universe and the MIDI control protocol all read them from its manifest.</p>
${blocks}
</section>`;
}

function engines(ctx, m) {
  if (!m || !m.engines?.length) return '';
  const cards = m.engines
    .map(
      (e) => `<div class="engine">
  <h3>${pixelText(ctx.font, e.label.toUpperCase())}<code>${esc(e.id)}</code></h3>
  <p class="lead">bank ${e.bank}, ${e.factory.length} factory programs</p>
  <ol>${e.factory.map((f) => `<li>${esc(f)}</li>`).join('')}</ol>
</div>`,
    )
    .join('\n');
  return `<section class="engines">
  <h2>${pixelText(ctx.font, 'ENGINES')}</h2>
  <div class="engine-row">
${cards}
  </div>
</section>`;
}

/** What the repository knows of a device, then what its page adds: the options panel. */
export function facts(d) {
  const rows = [];
  rows.push({ label: 'Role', value: d.role });
  rows.push({ label: 'Status', value: STATUSES[d.status].label.toLowerCase() });
  if (d.model) rows.push({ label: 'Identity', value: `microcell, model ${d.model}` });
  if (d.builds.length) rows.push({ label: d.builds.length > 1 ? 'Boards' : 'Board', value: d.builds.map((b) => `${b.board} (${b.chip})`).join(', ') });
  const m = d.manifest;
  if (m) {
    if (m.engines?.length) rows.push({ label: 'Engines', value: m.engines.map((e) => e.id).join(', ') });
    if (m.snapshots?.slots) rows.push({ label: 'Snapshots', value: `${m.snapshots.slots}${m.snapshots.storable ? ', storable' : ''}` });
    rows.push({ label: 'Controls', value: String(m.controls.length) });
  }
  return [...rows, ...(d.facts ?? [])];
}

/** A device's page: its header in its colours, its prose beside its facts, then its engines and controls. */
export function renderDevice(ctx, d) {
  const { font, pal, devices, repo, branch, cssHash } = ctx;
  const l = looks(pal, d);
  const { html, pictures } = markdown(ctx, d, d.body);
  const links = (d.links ?? []).map((k) => {
    const external = /^[a-z][a-z0-9+.-]*:/i.test(k.href);
    return { label: k.label, href: external ? k.href : new URL(k.href, `${repo}/blob/${branch}/devices/${d.device}/`).href };
  });
  const i = devices.indexOf(d);
  const next = devices[(i + 1) % devices.length];
  const body = `${statusBar(font, { count: devices.length, here: '../../' })}
<main class="device" style="${style(l)}">
  <header class="head">
    ${icon(pal, d, 'icon')}
    <div>
      <h1>${pixelWords(font, d.name.toUpperCase())}</h1>
      <p class="tag">${esc(d.tagline)}</p>
      <p class="state">${meter(d.status)}${pixelText(font, STATUSES[d.status].label)}</p>
    </div>
  </header>
${gallery(ctx, d)}
  <div class="cols">
    <article class="prose">
${html}
    </article>
    <aside class="panel">
      <p class="title"><span class="chip">${pixelText(font, 'FACTS')}</span></p>
      <dl>
${facts(d).map((f) => `        <div><dt>${pixelText(font, f.label.toUpperCase())}</dt><dd>${esc(f.value)}</dd></div>`).join('\n')}
      </dl>
${links.length ? `      <ul class="links">${links.map((k) => `<li><a href="${esc(k.href)}">${pixelText(font, `${k.label.toUpperCase()} >`)}</a></li>`).join('')}</ul>` : ''}
    </aside>
  </div>
${engines(ctx, d.manifest)}
${controls(ctx, d.manifest)}
  <p class="tip"><a href="../${esc(next.device)}/">${pixelText(font, `NEXT: ${next.name.toUpperCase()} >`)}</a></p>
</main>
${bar(font, [{ label: '< HOME', href: '../../' }, { label: 'SOURCE', href: `${repo}/tree/${branch}/devices/${d.device}`, rel: 'external' }, d.builds.length ? { label: 'FLASH', href: '../../flasher/' } : null])}
${d.screenshots.length > 1 ? GALLERY : ''}`;
  return {
    html: page({ title: `${d.name} · microcell`, description: d.tagline, css: cssHash, depth: 2, body }),
    pictures: [...new Set([...pictures, ...d.screenshots.map((s) => s.src)])],
  };
}
