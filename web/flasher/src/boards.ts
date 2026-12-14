/**
 * Which build a device takes, from what it says of itself: its chip, its flash, its chip's revision.
 * A release names each target's chip and flash size; boards with the same chip are told apart by
 * flash (an S3 DevKitC has 8 MB, a Super Mini 4 MB), and an ESP32-P4 by its revision (v1.x tab5,
 * v3.x tab5x: an image for one does not boot on the other, devices/fifth/README.md).
 */
import type { Target } from './release';

export interface Facts {
  readonly chip?: string;
  readonly flashBytes?: number;
  /** major × 100 + minor. */
  readonly revision?: number;
}

const MB = 1024 * 1024;
export const flashBytes = (size: string): number | undefined => {
  const m = /^(\d+)MB$/i.exec(size);
  return m ? Number(m[1]) * MB : undefined;
};

/** A P4 target's revision family by its board's name: tab5x is v3.x, the rest v1.x. */
const p4Major = (t: Target) => (/x$/.test(t.board) ? 3 : 1);

export interface Fit {
  readonly target: Target;
  /** Why it fits, or why it may not. */
  readonly why: string;
  /** true when every fact the device gave agrees. */
  readonly sure: boolean;
}

/** Each target of a device ranked by how well it fits the facts: the first is the guess. */
export function fitBoards(targets: readonly Target[], f: Facts): Fit[] {
  const fits = targets.map((t): Fit & { score: number } => {
    const reasons: string[] = [];
    let score = 0;
    let sure = true;
    if (f.chip) {
      if (f.chip === t.chip) {
        score += 4;
        reasons.push(`its chip is an ${t.chip}`);
      } else {
        score -= 100;
        sure = false;
        reasons.push(`built for an ${t.chip}, the device is an ${f.chip}`);
      }
    } else sure = false;
    const want = flashBytes(t.flash_size);
    if (f.flashBytes && want) {
      if (f.flashBytes === want) {
        score += 2;
        reasons.push(`${t.flash_size} of flash`);
      } else if (f.flashBytes > want) {
        score += 1;
        sure = false;
        reasons.push(`made for ${t.flash_size}, the device has ${f.flashBytes / MB} MB (it would run, using less)`);
      } else {
        score -= 50;
        sure = false;
        reasons.push(`needs ${t.flash_size}, the device has only ${f.flashBytes / MB} MB`);
      }
    } else sure = false;
    if (t.chip === 'esp32p4' && f.revision !== undefined) {
      const major = Math.floor(f.revision / 100);
      if ((major >= 3 ? 3 : 1) === p4Major(t)) {
        score += 4;
        reasons.push(`chip revision v${major}.${f.revision % 100}`);
      } else {
        score -= 100;
        sure = false;
        reasons.push(`built for revision v${p4Major(t)}.x, the chip is v${major}.${f.revision % 100}: it would not boot`);
      }
    }
    return { target: t, why: reasons.join(', ') || 'nothing known about the board', sure, score };
  });
  return fits.sort((a, b) => b.score - a.score).map(({ score: _s, ...f }) => f);
}

/** Whether a fit would be wrong to flash (another chip, too little flash, the other P4 revision). */
export const unfit = (f: Fit, facts: Facts) =>
  (facts.chip !== undefined && facts.chip !== f.target.chip) ||
  (facts.flashBytes !== undefined && (flashBytes(f.target.flash_size) ?? 0) > facts.flashBytes) ||
  (f.target.chip === 'esp32p4' && facts.revision !== undefined && (facts.revision >= 300 ? 3 : 1) !== p4Major(f.target));
