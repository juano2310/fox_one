// Fox One USB installer: writes the firmware to a board with esptool-js and the browser's Web Serial API.
//
// The sequence follows ESP Web Tools' flash() (github.com/esphome/esp-web-tools, src/flash.ts, Apache-2.0):
// let esptool-js reset the chip into its bootloader and load the flasher stub, check the chip against the
// board that was chosen, download the parts, erase if asked, write them compressed, then reset through RTS.
// On top of that this page checks the flash size, every download against its SHA-256 and every written
// part against the MD5 the chip computes, and shows each step on the page instead of in a dialog.
// Fox One's firmware owns the USB port, so the board has to be started in download mode by hand first.
// The same code installs Tap Deck and Open Clock.
//
// ?simulate walks through an installation with no board and no Web Serial
// (&fail=connect, &fail=write or &fail=chip for the error screens).

const data = JSON.parse(document.getElementById('installer').textContent);
const params = new URLSearchParams(location.search);
const SIMULATE = params.has('simulate');

const $ = (id) => document.getElementById(id);
const box = $('flasher'), startBtn = $('flash-start'), title = $('flash-title'), detail = $('flash-detail');
const pctEl = $('flash-pct'), bar = $('flash-bar'), actions = $('flash-actions');
const logBox = $('flash-log-box'), logEl = $('flash-log');
const el = (tag, cls, text) => { const e = document.createElement(tag); if (cls) e.className = cls; if (text != null) e.textContent = text; return e; };

const MB = 1024 * 1024;
const sleep = (ms) => new Promise((r) => setTimeout(r, ms));
let running = false;
let slow = false;          // after a failed write, try again at 115200 baud


const modeInputs = [...document.querySelectorAll('input[name="mode"]')];
const board = data.board;          // what the latest release holds: chip, flash size and parts

// ---- what the page shows -------------------------------------------------------------
function setProgress(p) {
  const v = Math.max(0, Math.min(100, p));
  bar.style.setProperty('--p', `${v}%`);
  bar.setAttribute('aria-valuenow', String(Math.round(v)));
}

/** Shows one state of the installer. `text` may be a string or nodes. */
function show(state, heading, text, { pct = null, buttons = [] } = {}) {
  box.dataset.state = state;
  title.textContent = heading;
  if (typeof text === 'string') detail.textContent = text;
  else detail.replaceChildren(...(text || []));
  pctEl.textContent = pct == null ? '' : `${Math.floor(pct)}%`;
  if (pct != null) setProgress(pct);
  else if (state === 'busy') bar.removeAttribute('aria-valuenow');   // no amount to give while it connects, downloads or erases
  // Said once per step for a screen reader; the running numbers below the title are not read out.
  $('flash-say').textContent = state === 'idle' ? '' : `${heading} ${detail.textContent}`;
  actions.replaceChildren(...buttons);
  startBtn.hidden = state !== 'idle';
}
function button(label, onClick, primary = false) {
  const b = el('button', `rd-button${primary ? ' rd-button--filled' : ''}`, label);
  b.type = 'button';
  b.addEventListener('click', onClick);
  return b;
}
function link(label, href) {
  const a = el('a', 'rd-button', label);
  a.href = href;
  return a;
}
const para = (text) => el('span', '', text);
function list(items) {
  const ol = el('ol', 'flash__steps');
  for (const item of items) ol.append(el('li', '', item));
  return ol;
}
const bootHold = ['Hold BOOT, with a paperclip in its pinhole.', 'Press RESET, then let go of BOOT.'];
const bootSteps = () => list([
  ...bootHold,
  'Press Install again, and choose "USB JTAG/serial debug unit" in the list.',
]);

// ---- log -------------------------------------------------------------------------------
const lines = [];
let open = false;   // the last line was written without a line break (esptool-js writes "Connecting" and then dots)
function log(text) {
  open = false;
  lines.push(text);
  if (lines.length > 600) lines.splice(0, lines.length - 600);
  logEl.textContent = lines.join('\n');
  logEl.scrollTop = logEl.scrollHeight;
}
function append(s) {
  lines[lines.length - 1] += s;
  logEl.textContent = lines.join('\n');
}
const terminal = {
  clean() {},
  writeLine(s) { if (open) append(String(s)); else log(String(s)); open = false; },
  write(s) { if (open) append(String(s)); else log(String(s)); open = true; },
};
$('flash-log-copy').addEventListener('click', async (e) => {
  try {
    await navigator.clipboard.writeText(lines.join('\n'));
    e.target.textContent = 'Copied';
  } catch (err) {
    e.target.textContent = 'Select the text to copy it';
  }
});

// ---- checksums ---------------------------------------------------------------------------
const MD5_S = [7, 12, 17, 22, 5, 9, 14, 20, 4, 11, 16, 23, 6, 10, 15, 21];
const MD5_K = Int32Array.from({ length: 64 }, (_, i) => Math.floor(Math.abs(Math.sin(i + 1)) * 4294967296));

/** MD5 of a byte array as hex: esptool-js compares it with the chip's own. */
export function md5Hex(bytes) {
  const len = bytes.length;
  const buf = new Uint8Array((((len + 8) >>> 6) + 1) << 6);
  buf.set(bytes);
  buf[len] = 0x80;
  const view = new DataView(buf.buffer);
  view.setUint32(buf.length - 8, (len * 8) >>> 0, true);
  view.setUint32(buf.length - 4, Math.floor(len / 0x20000000), true);
  let a0 = 0x67452301, b0 = 0xefcdab89 | 0, c0 = 0x98badcfe | 0, d0 = 0x10325476;
  const M = new Int32Array(16);
  for (let off = 0; off < buf.length; off += 64) {
    for (let i = 0; i < 16; i++) M[i] = view.getInt32(off + i * 4, true);
    let A = a0, B = b0, C = c0, D = d0;
    for (let i = 0; i < 64; i++) {
      let F, g;
      if (i < 16) { F = (B & C) | (~B & D); g = i; }
      else if (i < 32) { F = (D & B) | (~D & C); g = (5 * i + 1) & 15; }
      else if (i < 48) { F = B ^ C ^ D; g = (3 * i + 5) & 15; }
      else { F = C ^ (B | ~D); g = (7 * i) & 15; }
      F = (F + A + MD5_K[i] + M[g]) | 0;
      A = D; D = C; C = B;
      const s = MD5_S[((i >> 4) << 2) | (i & 3)];
      B = (B + ((F << s) | (F >>> (32 - s)))) | 0;
    }
    a0 = (a0 + A) | 0; b0 = (b0 + B) | 0; c0 = (c0 + C) | 0; d0 = (d0 + D) | 0;
  }
  const out = new DataView(new ArrayBuffer(16));
  [a0, b0, c0, d0].forEach((v, i) => out.setInt32(i * 4, v, true));
  return Array.from(new Uint8Array(out.buffer), (x) => x.toString(16).padStart(2, '0')).join('');
}

async function sha256Hex(bytes) {
  const d = await crypto.subtle.digest('SHA-256', bytes);
  return Array.from(new Uint8Array(d), (x) => x.toString(16).padStart(2, '0')).join('');
}

// ---- errors --------------------------------------------------------------------------------
/** A failure this page understands and can explain. */
class Problem extends Error {
  constructor(heading, text, { retry = true, boot = false } = {}) {
    super(heading);
    this.heading = heading;
    this.text = text;
    this.retry = retry;
    this.boot = boot;
  }
}

function explain(err, phase) {
  if (err instanceof Problem) return err;
  const msg = String(err?.message || err);
  if (/open serial port|already open|NetworkError|InvalidStateError|Access denied/i.test(msg) && phase === 'connect') {
    return new Problem('The port is busy.',
      'Another program has the board\'s port open. Close serial monitors and other tabs connected to it, then try again.');
  }
  if (/device has been lost|disconnected/i.test(msg)) {
    return new Problem('The board was disconnected.',
      'The connection went away part of the way. Check the cable, use a port on the computer rather than a hub, and try again.');
  }
  switch (phase) {
    case 'connect':
      return new Problem('The board did not answer.',
        'Its bootloader did not reply. Start the board in download mode by hand and try again:', { boot: true });
    case 'download':
      return new Problem('The firmware could not be downloaded.',
        /404/.test(msg)
          ? 'This site was updated to a newer release a moment ago. Load the page again and try once more.'
          : `Downloading it from this site failed (${msg}). Check the connection and try again.`);
    case 'erase':
      return new Problem('Erasing stopped.', `The board stopped answering while its flash was erased (${msg}). Try again.`);
    case 'write':
      if (/MD5/i.test(msg)) {
        return new Problem('What was written does not match.',
          'The board read back something different from what was sent. Try again with "Erase everything first".');
      }
      return new Problem('Writing stopped part of the way.',
        'Nothing is damaged, and the board can always be written again. Try again; a loose cable or a USB hub is the usual cause.');
    default:
      return new Problem('Something went wrong.', msg);
  }
}

// ---- esptool-js, or a stand-in for ?simulate ---------------------------------------------------
async function loadEsptool() {
  if (SIMULATE) return simulated();
  return import(new URL(data.esptool, document.baseURI).href);
}

function simulated() {
  const fail = params.get('fail');
  const chip = fail === 'chip' ? 'ESP32-C3' : board.chip;
  class Transport {
    constructor(port) { this.port = port; }
    async setRTS() {}
    async disconnect() {}
  }
  class ESPLoader {
    constructor(o) {
      this.t = o.terminal;
      this.chip = { CHIP_NAME: chip };
      this.DETECTED_FLASH_SIZES = { 0x17: '8MB' };
    }
    async main() {
      this.t.writeLine('esptool.js (simulated)');
      this.t.write('Connecting...');
      await sleep(1400);
      if (fail === 'connect') throw new Error('Failed to connect with the device');
      this.t.writeLine('');
      this.t.writeLine(`Chip is ${chip}`);
      return chip;
    }
    async readFlashId() { return 0x174020; }
    async eraseFlash() { this.t.writeLine('Erasing flash (this may take a while)...'); await sleep(2000); }
    async writeFlash(o) {
      for (let i = 0; i < o.fileArray.length; i++) {
        const size = o.fileArray[i].data.length;
        const total = Math.max(1, Math.round(size / 3));
        const steps = Math.max(2, Math.round(size / 60000));
        for (let s = 1; s <= steps; s++) {
          await sleep(45);
          if (fail === 'write' && i === o.fileArray.length - 1 && s > steps / 2) throw new Error('Timed out waiting for packet header');
          o.reportProgress?.(i, Math.round((total * s) / steps), total);
        }
        this.t.writeLine(`Wrote ${size} bytes at 0x${o.fileArray[i].address.toString(16)}`);
        if (o.calculateMD5Hash) this.t.writeLine(`File md5: ${o.calculateMD5Hash(o.fileArray[i].data)}`);
        await sleep(160);
      }
    }
    async after() { this.t.writeLine('Hard resetting via RTS pin...'); }
  }
  return { Transport, ESPLoader };
}

async function choosePort() {
  if (SIMULATE) return { getInfo: () => ({ usbVendorId: 0x303a, usbProductId: 0x1001 }) };
  return navigator.serial.requestPort();
}

// ---- the installation ----------------------------------------------------------------------------
function sizeText(n) {
  return n >= MB ? `${(n / MB).toFixed(1)} MB` : `${Math.max(1, Math.round(n / 1024))} KB`;
}

async function download(onProgress) {
  const total = board.parts.reduce((n, p) => n + p.size, 0);
  let got = 0;
  const files = [];
  for (const part of board.parts) {
    const res = await fetch(new URL(part.path, document.baseURI), { cache: 'no-cache' });
    if (!res.ok) throw new Error(`${part.path}: ${res.status}`);
    const chunks = [];
    const reader = res.body.getReader();
    for (;;) {
      const { done, value } = await reader.read();
      if (done) break;
      chunks.push(value);
      got += value.length;
      onProgress(got, total);
    }
    const bytes = new Uint8Array(chunks.reduce((n, c) => n + c.length, 0));
    let at = 0;
    for (const c of chunks) { bytes.set(c, at); at += c.length; }
    if ((await sha256Hex(bytes)) !== part.sha256) {
      throw new Problem('The download is damaged.', `${part.path} does not match its checksum. Load the page again and try once more.`);
    }
    files.push({ data: bytes, address: part.offset, title: part.title });
  }
  return files;
}

async function flashSizeBytes(loader) {
  try {
    const id = await loader.readFlashId();
    const name = loader.DETECTED_FLASH_SIZES?.[(id >> 16) & 0xff];
    const m = /^(\d+)(KB|MB)$/.exec(name || '');
    return m ? Number(m[1]) * (m[2] === 'MB' ? MB : 1024) : 0;
  } catch (e) {
    return 0;   // unknown: do not stand in the way
  }
}

function lock(on) {
  startBtn.disabled = on;
  for (const i of modeInputs) i.disabled = on;
}

async function install() {
  if (running || !data.available) return;
  const erase = modeInputs.find((i) => i.checked)?.value === 'erase';
  let port;
  try {
    port = await choosePort();
  } catch (err) {
    if (err?.name === 'NotFoundError') {
      show('idle', 'No port chosen.',
        [para('If Fox One was not in the list, start it in download mode:'), bootSteps()]);
    } else {
      show('error', 'The browser would not open the port.', String(err?.message || err), { buttons: [button('Try again', install, true)] });
    }
    return;
  }

  running = true;
  lines.length = 0;
  logEl.textContent = '';
  logBox.hidden = false;
  logBox.open = false;
  lock(true);
  setProgress(0);
  $('flash-status').scrollIntoView({ behavior: matchMedia('(prefers-reduced-motion: reduce)').matches ? 'auto' : 'smooth', block: 'nearest' });

  let phase = 'connect';
  let transport, loader;
  const slowHint = setTimeout(() => {
    if (phase === 'connect') show('busy', 'Still connecting.', [para('If nothing happens, start the board in download mode:'), bootSteps()]);
  }, 9000);
  try {
    show('busy', 'Connecting to the board.', 'Waiting for its bootloader to answer.');
    const { ESPLoader, Transport } = await loadEsptool();
    const info = port.getInfo?.() || {};
    // A chip's own USB port ignores the baud rate; a USB-to-serial chip is sped up, unless the last attempt failed.
    const nativeUsb = info.usbVendorId === 0x303a;
    const baudrate = slow || nativeUsb ? 115200 : 460800;
    transport = new Transport(port, false);
    loader = new ESPLoader({ transport, baudrate, terminal, debugLogging: false });
    await loader.main();

    phase = 'check';
    clearTimeout(slowHint);
    const family = loader.chip.CHIP_NAME;
    if (family !== board.chip) {
      throw new Problem(`This board has an ${family}, not an ${board.chip}.`, 'It is not a Fox One. Nothing was written to it.', { retry: false });
    }
    const flash = await flashSizeBytes(loader);
    if (flash && flash < board.flash) {
      throw new Problem(`This board has ${sizeText(flash)} of flash.`,
        `The firmware needs ${sizeText(board.flash)}. Nothing was written to this board.`, { retry: false });
    }
    log(`Flash size: ${flash ? sizeText(flash) : 'unknown'}`);

    phase = 'download';
    show('busy', 'Downloading the firmware.', `Found an ${family}${flash ? ` with ${sizeText(flash)} of flash` : ''}.`);
    const files = await download((got, total) => { detail.textContent = `${sizeText(got)} of ${sizeText(total)}`; });

    if (erase) {
      phase = 'erase';
      show('busy', 'Erasing the flash.', 'Wiping the whole chip first. This takes up to a minute.');
      await loader.eraseFlash();
    }

    phase = 'write';
    const sizes = files.map((f) => f.data.length);
    const total = sizes.reduce((a, b) => a + b, 0);
    const before = sizes.map((_, i) => sizes.slice(0, i).reduce((a, b) => a + b, 0));
    const t0 = performance.now();
    let lastPct = -1;
    show('writing', 'Writing the firmware.', files[0].title, { pct: 0 });
    await loader.writeFlash({
      fileArray: files.map(({ data: d, address }) => ({ data: d, address })),
      flashSize: 'keep',
      flashMode: 'keep',
      flashFreq: 'keep',
      eraseAll: false,
      compress: true,
      calculateMD5Hash: md5Hex,
      reportProgress: (i, written, totalCompressed) => {
        const done = before[i] + (written / totalCompressed) * sizes[i];
        const pct = Math.min(99.4, (done / total) * 100);
        const secs = (performance.now() - t0) / 1000;
        let text = `${files[i].title}, ${sizeText(done)} of ${sizeText(total)}`;
        if (written === totalCompressed) text = `Checking: ${files[i].title.toLowerCase()}`;
        else if (secs > 4 && done > 0) {
          const left = Math.max(1, Math.round((secs / done) * (total - done)));
          text += `, about ${left < 60 ? `${left} s` : `${Math.round(left / 60)} min`} left`;
        }
        detail.textContent = text;
        if (Math.floor(pct) !== lastPct) {
          lastPct = Math.floor(pct);
          pctEl.textContent = `${lastPct}%`;
          setProgress(pct);
        }
      },
    });

    phase = 'reset';
    show('writing', 'Restarting the board.', 'Everything was written and checked.', { pct: 100 });
    // Everything is on the board now; a reset that fails is not a failed install.
    try {
      await transport.setRTS(true);
      await sleep(100);
      await loader.after();
    } catch (e) {
      log(`Reset: ${e?.message || e}`);
    }
    try { await transport.disconnect(); } catch (e) { /* the port may already be gone */ }
    slow = false;

    show('done', `Fox One ${data.version} is installed.`,
      erase ? 'Press RESET to start it. It has a new pairing code, which it prints on its USB serial port when it starts. Remove Fox One from the phone\'s Bluetooth settings, then link it again in the app.'
            : 'Press RESET to start it. The phones it was paired with still are. A new Fox One prints its pairing code on its USB serial port when it starts.',
      { pct: 100, buttons: [button('Install on another board', reset)] });
  } catch (err) {
    clearTimeout(slowHint);
    log(`Error: ${err?.stack || err}`);
    console.error(err);
    if (transport) {
      try { await transport.setRTS(true); await sleep(100); await loader?.after(); } catch (e) { /* best effort */ }
      try { await transport.disconnect(); } catch (e) { /* already closed */ }
    }
    const p = explain(err, phase);
    slow = true;      // the next attempt talks to a USB-to-serial chip at 115200 baud, which copes better with poor cables
    const pct = phase === 'write' ? Number(bar.getAttribute('aria-valuenow')) : 0;
    const buttons = [];
    if (p.retry) buttons.push(button('Try again', install, true));
    buttons.push(button('Start over', reset));
    show('error', p.heading, p.boot ? [para(p.text), bootSteps()] : p.text, { pct: pct || null, buttons });
    if (!pct) setProgress(0);
  } finally {
    running = false;
    lock(false);
  }
}

function reset() {
  setProgress(0);
  idle();
}

function idle() {
  if (!data.available) {
    show('none', 'No firmware to install yet.', 'No release has been published to this site, or the installer could not be put together when the site was built.');
    lock(true);
  } else {
    show('idle', `Ready to install ${data.version}.`, [para('Start Fox One in download mode:'), list([
      'Plug it into this computer with a data cable.',
      ...bootHold,
      'Press Install, and choose "USB JTAG/serial debug unit" in the list.',
    ])]);
    startBtn.disabled = false;
  }
}

// ---- start -----------------------------------------------------------------------------------------
addEventListener('beforeunload', (e) => {
  if (running) { e.preventDefault(); e.returnValue = ''; }
});
box.addEventListener('submit', (e) => e.preventDefault());

const supported = 'serial' in navigator && window.isSecureContext;
if (!supported && !SIMULATE) {
  for (const part of document.querySelectorAll('[data-when-supported]')) part.hidden = true;
  box.dataset.state = 'unsupported';
  if (!window.isSecureContext) {
    title.textContent = 'This page has to be opened over HTTPS.';
    detail.textContent = 'Web Serial only works on a secure page. Open the https:// address of this site, or http://localhost when previewing it.';
  } else if (/Android|iPhone|iPad|iPod/i.test(navigator.userAgent)) {
    title.textContent = 'Install from a computer.';
    detail.textContent = 'A phone cannot write firmware over USB from a web page. Open this page in Chrome or Edge on a computer.';
  } else {
    title.textContent = 'Open this page in Chrome or Edge.';
    detail.textContent = 'This browser cannot reach a board over USB. Chrome and Edge on Windows, macOS, Linux and ChromeOS can.';
  }
} else {
  idle();
  startBtn.addEventListener('click', install);
}
