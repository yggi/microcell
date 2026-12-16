# web/site

microcell's homepage, on Pages at `/`: a card for every device, and a page for each at `/devices/<device>/`. Nothing here is written by hand per device: every page is rendered from the device's own **`devices/<device>/device.md`**, joined with what the repository already knows of it.

It wears cell-phone's look: the picture chip's 8 × 8 VGA font for every title (read from `ppu/font8x8.h` and drawn as SVG at whole pixels), its master palette and hue names for every colour (`ppu/ppu.h`, `ui/hues.h`), neon cards on black, the status bar with its zigzag, Options' panel for the facts and the button bar along the bottom.

## A device's page: `device.md`

A markdown page with a frontmatter, as cell-universe keeps its library ([its format](https://github.com/yggi/cell-universe/blob/main/docs/format.md)): YAML between two lines `---` (in cells' subset: no comments, anchors or block scalars; quote a value holding `: `), then prose. The comments below explain; a page has none.

```yaml
---
device: chipcell            # its folder's name; joins targets.json and the manifest
name: ChipCell              # optional: else the name targets.json gives it
tagline: A four-voice retro chip synth that plays MIDI ...   # the card's line and the page's lead
role: synth                 # one word, on the card: synth, light, toy, handheld, brain ...
status: running             # built (builds, not run yet) | running (runs on hardware) | rig (played in the rig)
order: 2                    # its place on the home page
look:
  hue: rose                 # the card: a hue, "hue.row" (deep, strong, neon, pale) or "#rrggbb"
  ink: indigo               # what is drawn on it
icon:                       # 16 rows of 16: '#' ink.deep, '+' ink, 'o' white, '-' hue.deep, 'x' black, '.' clear
  - "................"
  - ...
facts:                      # the page's own lines in the facts panel, after the derived ones
  - label: Sound
    value: one GPIO as a 1-bit PDM stream
links:                      # buttons under the facts; relative ones resolve on GitHub beside the page
  - label: README
    href: README.md
---

The prose: the page's body. Headings are set in the font; relative links resolve on GitHub,
pictures beside device.md are copied with the page.
```

What is derived, never written: the identity model and the boards and chips (`tools/release/targets.json`), and from the manifest the firmware carries (`tools/release/release.py manifest --json`, compiled from the device's controls table) its engines with their factory programs, its snapshots and every control by group, with its range, default, CC and NRPN.

A device folder with no `device.md`, or one that doesn't check out, fails the build and names every problem.

```bash
npm ci
npm test                    # every device's page reads and renders (needs python3 and g++ for one test)
npm run build               # dist/: index.html, site.css, devices/<device>/index.html
node build.mjs --no-manifests   # without compiling the manifests
```

CI's `site` job builds it on every run; the `pages` job puts `dist/` at the root of Pages, beside `firmware/` and `flasher/`.
