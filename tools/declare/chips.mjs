// What each chip's pins can do, from ESP-IDF v5.5's GPIO tables (docs/en/api-reference/peripherals/gpio/<chip>.inc:
// the pins there are, ADC, strapping, flash, USB), the S3's touch channels T1 to T14 being GPIO 1 to 14; UART0's are
// the boot ROM's log. Read, not measured.
const span = (a, b) => Array.from({ length: b - a + 1 }, (_, i) => a + i);

export const CHIPS = {
  esp32s3: {
    gpio: [...span(0, 21), ...span(26, 48)],
    flash: span(26, 32),
    usb: [19, 20],
    strapping: [0, 3, 45, 46],
    log: [43, 44],
    adc1: span(1, 10),
    adc2: span(11, 20),
    touch: span(1, 14),
  },
  esp32c3: {
    gpio: span(0, 21),
    flash: span(12, 17),
    usb: [18, 19],
    strapping: [2, 8, 9],
    log: [20, 21],
    adc1: span(0, 4),
    adc2: [5],
    touch: [],
  },
};

/**
 * What is wrong with a board's pins, as sentences. `pins` is name -> { gpio, note } (gpio a number or a list), `needs`
 * name -> 'analog' | 'touch' where an input asks more of a pin than being one. A pin that works but for a catch (it is
 * read at boot, the boot log comes out of it) needs a note that says why that is fine here.
 */
export function pinProblems(chipName, pins, needs = {}, { network = false, usb = true, headers } = {}) {
  const chip = CHIPS[chipName];
  const out = [];
  const taken = new Map();
  for (const [name, { gpio, note }] of Object.entries(pins)) {
    for (const g of [gpio].flat()) {
      const at = `${name} (GPIO ${g})`;
      if (!chip.gpio.includes(g)) { out.push(`${at}: ${chipName} has no such pin`); continue; }
      if (taken.has(g)) out.push(`${at}: taken by ${taken.get(g)}`);
      taken.set(g, name);
      if (chip.flash.includes(g)) out.push(`${at}: the flash's`);
      if (usb && chip.usb.includes(g)) out.push(`${at}: the USB port's`);
      if (headers && !headers.includes(g)) out.push(`${at}: the board doesn't bring it out`);
      if (needs[name] === 'touch' && !chip.touch.includes(g)) out.push(`${at}: can't be read by touch`);
      if (needs[name] === 'analog') {
        if (chip.adc2.includes(g) && network) out.push(`${at}: on ADC2, which can't be read while Wi-Fi runs`);
        else if (!chip.adc1.includes(g) && !chip.adc2.includes(g)) out.push(`${at}: can't be read as a voltage`);
      }
      if (!note && chip.strapping.includes(g)) out.push(`${at}: read at boot (a strapping pin): say in a note why that is fine`);
      if (!note && chip.log.includes(g)) out.push(`${at}: the boot log's (UART0): say in a note why that is fine`);
    }
  }
  return out;
}
