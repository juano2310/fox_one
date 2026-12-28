// The Fox One site. No libraries. Everything here adds to a page that already works without it.
(() => {
  'use strict';
  const root = document.documentElement;
  const $ = (sel, from = document) => from.querySelector(sel);
  const $$ = (sel, from = document) => [...from.querySelectorAll(sel)];
  const el = (tag, cls, text) => { const e = document.createElement(tag); if (cls) e.className = cls; if (text != null) e.textContent = text; return e; };
  const wait = (ms) => new Promise((done) => setTimeout(done, ms));
  const clamp = (x) => (x < 0 ? 0 : x > 1 ? 1 : x);
  const moving = () => root.classList.contains('motion');
  const decoded = (host) => { const img = $('img', host); return img && img.decode ? img.decode().catch(() => {}) : Promise.resolve(); };

  // ---- Nav: mark the section that is under the middle of the window
  const links = new Map($$('.rd-sitenav__links a').map((a) => [a.getAttribute('href').slice(1), a]));
  if ('IntersectionObserver' in window && links.size) {
    const seen = new Set();
    const spy = new IntersectionObserver((entries) => {
      for (const e of entries) e.isIntersecting ? seen.add(e.target) : seen.delete(e.target);
      const on = new Set([...seen].map((s) => s.dataset.nav || s.id));
      let current = null;
      for (const id of links.keys()) if (on.has(id)) current = id;
      for (const [id, a] of links) id === current ? a.setAttribute('aria-current', 'true') : a.removeAttribute('aria-current');
    }, { rootMargin: '-45% 0px -50% 0px' });
    // a nav entry covers its own section and the ones that belong to it
    const under = { wingman: 'demo', spec: 'hardware', status: 'hardware' };
    for (const s of $$('main section[id]')) { if (under[s.id]) s.dataset.nav = under[s.id]; if (links.has(s.dataset.nav || s.id)) spy.observe(s); }
  }

  // ---- The copper drawing comes as a file; put it in the page itself so it can plot
  const copper = $('#copper');
  const inlineCopper = () => {
    const img = copper && $('img', copper);
    if (!img || !window.fetch || !window.DOMParser) return;
    fetch(img.getAttribute('src')).then((r) => (r.ok ? r.text() : Promise.reject())).then((text) => {
      const svg = new DOMParser().parseFromString(text, 'image/svg+xml').documentElement;
      if (svg.nodeName !== 'svg') return;
      for (const s of [...svg.querySelectorAll('style, script')]) s.remove();     // the page's own drawing styles take over
      img.replaceWith(document.importNode(svg, true));
    }).catch(() => {});
  };

  // ---- The two lights of one picture. The firmware's notification service blinks the status light:
  //      once for 200 ms when something worked, three times for 80 ms when it did not.
  const lights = (host) => {
    const layer = (name) => $(`.led[data-led="${name}"]`, host);
    const set = (name, on) => { const l = layer(name); if (l) l.dataset.state = on ? (on === 'slow' ? 'slow' : 'on') : 'off'; };
    const blink = async (name, times, ms) => {
      for (let i = 0; i < times; i++) { set(name, true); await wait(ms); set(name, false); if (i < times - 1) await wait(ms); }
    };
    return { set, blink, success: () => blink('status', 1, 200), error: () => blink('status', 3, 80) };
  };

  // ---- The bands drawn over the face of one picture. One shows at a time.
  const zones = (host) => {
    const all = $$('.zone', host);
    return { show: (band) => { for (const z of all) z.classList.toggle('is-on', z.dataset.band === band); } };
  };

  // ---- The film: how far the reader has scrolled is how far it has run. The frames arrive coarse first, so it
  //      can be scrubbed at once; the nearest one that is here is drawn. The phone's screen is live, laid on the
  //      four corners the renderer wrote down for each frame.
  const film = $('#film');
  if (film && moving()) {
    const view = $('#film-view'), canvas = $('#film-canvas'), screen = $('#film-screen'), hint = $('#film-hint');
    const ctx = canvas.getContext('2d', { alpha: false });
    const caps = $$('.film__cap', film).map((n) => ({ n, from: +n.dataset.from, to: +n.dataset.to }));
    const small = innerWidth < 900, dir = `img/film/${small ? 840 : 1680}/`;
    if (small) { canvas.width = 840; canvas.height = 525; }
    let info = null, frames = [], at = 0, shown = -1, raf = 0, box = null;
    const want = () => { const r = film.getBoundingClientRect(); return clamp(-r.top / Math.max(1, r.height - innerHeight)); };
    const measure = () => { box = { w: view.offsetWidth, h: view.offsetHeight }; shown = -1; run(); };

    // The matrix that lays a w by h box on four points (upper left, then clockwise)
    const lay = (w, h, q) => {
      const [x0, y0, x1, y1, x2, y2, x3, y3] = q;
      const dx1 = x1 - x2, dx2 = x3 - x2, dy1 = y1 - y2, dy2 = y3 - y2, sx = x0 - x1 + x2 - x3, sy = y0 - y1 + y2 - y3;
      const d = dx1 * dy2 - dx2 * dy1, g = (sx * dy2 - dx2 * sy) / d, k = (dx1 * sy - sx * dy1) / d;
      const a = x1 - x0 + g * x1, b = x3 - x0 + k * x3, e = y1 - y0 + g * y1, f = y3 - y0 + k * y3;
      return `matrix3d(${[a / w, e / w, 0, g / w, b / h, f / h, 0, k / h, 0, 0, 1, 0, x0, y0, 0, 1].map((v) => +v.toFixed(8)).join()})`;
    };
    const draw = () => {
      const last = info.n - 1, exact = at * last;
      let i = Math.round(exact);
      for (let d = 0; d <= last && !(frames[i] && frames[i].ok); d++) i = [Math.round(exact) - d, Math.round(exact) + d].find((k) => frames[k] && frames[k].ok) ?? i;
      if (!(frames[i] && frames[i].ok) || i === shown) return;
      shown = i;
      ctx.drawImage(frames[i], 0, 0, canvas.width, canvas.height);
      view.classList.add('is-live');
      const q = info.quads[i], faces = q[8] > 0.04 && i / last > info.snap;
      screen.style.visibility = faces ? 'visible' : 'hidden';
      if (faces) screen.style.transform = lay(360, 777, q.slice(0, 8).map((v, k) => v * (k % 2 ? box.h : box.w)));
    };
    const say = () => {
      for (const c of caps) { c.n.classList.toggle('is-on', at >= c.from && at < c.to); c.n.classList.toggle('is-past', at >= c.to); }
      hint.style.opacity = at < 0.02 ? 1 : 0;
      show.live(at > 0.72);
    };
    const step = () => {
      raf = 0;
      const to = want();
      at += (to - at) * 0.16;
      if (Math.abs(to - at) < 0.0004) at = to;
      if (info) draw();
      say();
      if (at !== to) run();
    };
    const run = () => { if (!raf) raf = requestAnimationFrame(step); };

    // What the phone shows: the app opens NFC, waits for a card and reads it
    const row = (n, t, hit) => `<div class="rd-index-row${hit ? ' hit' : ''}"><span class="rd-index-row__num">0${n}</span><span class="rd-index-row__main"><span class="rd-index-row__title">${t}</span></span><span class="rd-index-row__arrow">\u2192</span></div>`;
    const bar = '<div class="rd-topbar"><span class="rd-action">\u2039 Back</span><span class="rd-action">Close</span></div>';
    screen.innerHTML = `<div class="ui is-on"><div class="rd-topbar"><span class="rd-lockup"><img class="lockup__mark" src="img/mark.webp" width="28" height="28" alt=""><span class="rd-lockup__name">Fox One</span></span><span class="rd-status rd-status--ok">Linked</span></div><p class="rd-display">Fox One</p><span class="rd-section-label">Applications</span>${row(1, 'Sub-GHz')}${row(2, 'NFC', 1)}${row(3, '125 kHz RFID')}${row(4, 'Infrared')}${row(5, 'iButton')}${row(6, 'Zigbee / Thread')}${row(7, 'Files')}</div>`
      + `<div class="ui">${bar}<p class="rd-display">NFC</p>${row(1, 'Read card', 1)}${row(2, 'Reader info')}</div>`
      + `<div class="ui">${bar}<div class="ui__mid"><p class="rd-title">Hold a card to the back of the device</p><div class="rd-progress"></div></div></div>`
      + `<div class="ui">${bar}<div class="ui__mid"><span class="rd-status rd-status--ok">Done</span><p class="rd-display">ISO 14443-A</p><span class="rd-mono">UID 04 A2 3B 91 5C 61 80</span><span class="rd-label rd-muted">Tap to continue</span></div></div>`;
    const uis = $$('.ui', screen);
    const show = {
      on: false, k: 0, timer: 0,
      live(on) { if (on === this.on) return; this.on = on; clearTimeout(this.timer); this.k = 0; this.put(); if (on) this.next(1700); },
      put() { uis.forEach((u, i) => u.classList.toggle('is-on', i === this.k)); $$('.is-hit', screen).forEach((n) => n.classList.remove('is-hit')); },
      next(ms) {
        this.timer = setTimeout(() => {
          const hit = $('.hit', uis[this.k]);
          if (hit) hit.classList.add('is-hit');
          this.timer = setTimeout(() => { this.k = (this.k + 1) % uis.length; this.put(); this.next([1900, 1300, 2300, 3400][this.k]); }, hit ? 240 : 0);
        }, ms);
      },
    };

    fetch('img/film/film.json').then((r) => (r.ok ? r.json() : Promise.reject())).then((found) => {
      info = found;
      const order = [];
      for (const gap of [16, 8, 4, 2, 1]) for (let i = 0; i < info.n; i += gap) if (!order.includes(i)) order.push(i);
      if (!order.includes(info.n - 1)) order.splice(1, 0, info.n - 1);
      let next = 0;
      const load = () => {
        if (next >= order.length) return;
        const i = order[next++], img = new Image();
        const after = () => { shown = -1; run(); load(); };
        img.src = `${dir}${String(i).padStart(3, '0')}.webp`;
        frames[i] = img;
        img.decode().then(() => { img.ok = true; after(); }, after);
      };
      for (let k = 0; k < 6; k++) load();
      measure();
    }).catch(() => {});
    addEventListener('scroll', run, { passive: true });
    addEventListener('resize', measure);
  }

  // ---- The screen upgrade: one card read, drawn twice. Left of the line as a 128 by 64 display would have to
  //      show it, in one colour and coarse pixels; right of it as a phone does. The reader moves the line.
  const wipe = $('#wipe');
  if (wipe) {
    const out = $('#wipe-canvas'), range = $('#wipe-range'), ctx = out.getContext('2d');
    const W = out.width, H = out.height;
    const sharp = el('canvas'), coarse = el('canvas');
    // letters of 5 by 7 pixels, seven rows of two hex digits each
    const FONT = { 'A': '0E11111F111111', 'B': '1E11111E11111E', 'C': '0E11101010110E', 'D': '1E11111111111E', 'E': '1F10101E10101F', 'I': '0E04040404040E', 'K': '11121418141211', 'N': '11191513111111', 'O': '0E11111111110E', 'S': '0F10100E01011E', 'U': '1111111111110E', '0': '0E11131519110E', '1': '040C040404040E', '2': '0E11010204081F', '3': '1F02040201110E', '4': '02060A121F0202', '5': '1F101E0101110E', '6': '0608101E11110E', '8': '0E11110E11110E', '9': '0E11110F01020C', '-': '0000001F000000', '<': '02040810080402' };
    const type = (g, text, x, y) => [...text].forEach((ch, n) => { for (let r = 0; FONT[ch] && r < 7; r++) for (let b = 0; b < 5; b++) if (parseInt(FONT[ch].substr(r * 2, 2), 16) >> (4 - b) & 1) g.fillRect(x + n * 6 + b, y + r, 1, 1); });
    const paint = (c, k) => {                              // the app's result screen, k pixels to one of its own
      const g = c.getContext('2d'), t = (text, x, y, font, fill, track) => { g.font = font; g.fillStyle = fill; g.letterSpacing = `${track || 0}px`; g.fillText(text, x, y); };
      g.setTransform(k, 0, 0, k, 0, 0);
      g.fillStyle = '#0a0a09'; g.fillRect(0, 0, 402, 874);
      t('\u2039 BACK', 24, 96, '500 13px "JetBrains Mono"', '#f2f1ec', 1.8); t('CLOSE', 318, 96, '500 13px "JetBrains Mono"', '#f2f1ec', 1.8);
      g.fillStyle = '#2a2a27'; g.fillRect(0, 122, 402, 1);
      if (mark.complete && mark.naturalWidth) g.drawImage(mark, 24, 196, 132, 132);
      g.fillStyle = '#57a6ff'; g.beginPath(); g.arc(28, 424, 4, 0, 7); g.fill();
      t('DONE', 42, 429, '500 13px "JetBrains Mono"', '#f2f1ec', 1.8);
      t('ISO 14443-A', 22, 488, '400 45px "Archivo Expanded"', '#f2f1ec', -1.8);
      const rows = [['UID', '04 A2 3B 91 5C 61 80'], ['ATQA', '00 44'], ['SAK', '00']];
      rows.forEach(([a, b], i) => {
        const y = 560 + i * 54;
        g.fillStyle = '#2a2a27'; g.fillRect(24, y - 34, 354, 1);
        t(a, 24, y, '500 13px "JetBrains Mono"', '#8e8d86', 1.8); t(b, 104, y, '400 18px "JetBrains Mono"', '#f2f1ec', 0);
      });
      t('TAP TO CONTINUE', 24, 742, '500 13px "JetBrains Mono"', '#8e8d86', 1.8);
    };
    const mark = new Image();
    const build = () => {
      sharp.width = W; sharp.height = H; paint(sharp, W / 402);
      // the display stood on its end, 64 pixels wide, with the same read set for the pixels it has
      const w = 64, h = Math.round(64 * H / W), g = coarse.getContext('2d');
      coarse.width = w; coarse.height = h;
      g.fillStyle = '#a8a79e'; g.fillRect(0, 0, w, h); g.fillStyle = '#161614';
      type(g, '<BACK', 3, 12); g.fillRect(0, 22, w, 1);
      if (mark.complete && mark.naturalWidth) {
        const s = 30, m = el('canvas'); m.width = m.height = s;       // shades as dots, the way such a display draws a picture
        const q = m.getContext('2d', { willReadFrequently: true }); q.drawImage(mark, 0, 0, s, s);
        const d = q.getImageData(0, 0, s, s).data, dots = [0, 8, 2, 10, 12, 4, 14, 6, 3, 11, 1, 9, 15, 7, 13, 5];
        for (let k = 0; k < s * s; k++) {
          const x = k % s, y = k / s | 0;
          if (d[k * 4 + 3] > 110 && (255 - d[k * 4]) / 255 * 1.25 > (dots[(y % 4) * 4 + x % 4] + 0.5) / 16) g.fillRect(3 + x, 25 + y, 1, 1);
        }
      }
      ['DONE', 'ISO14443-A', '', 'UID', '04 A2 3B', '91 5C 61', '80'].forEach((t, n) => type(g, t, 3, 60 + n * 10));
      put();
    };
    const put = () => {
      const at = +range.value, x = W * at / 100;
      ctx.imageSmoothingEnabled = false;
      ctx.drawImage(sharp, 0, 0);
      ctx.save(); ctx.beginPath(); ctx.rect(0, 0, x, H); ctx.clip(); ctx.drawImage(coarse, 0, 0, W, H); ctx.restore();
      wipe.style.setProperty('--at', at);
      $('.wipe__tag--l', wipe).style.opacity = at > 34 ? 1 : 0;
      $('.wipe__tag--r', wipe).style.opacity = at < 58 ? 1 : 0;
    };
    // the same read on a display of 128 by 64, one pixel to a pixel
    const small = () => {
      const g = $('#small-screen').getContext('2d');
      g.fillStyle = '#a8a79e'; g.fillRect(0, 0, 128, 64); g.fillStyle = '#161614';
      type(g, 'ISO14443-A', 4, 5); g.fillRect(0, 16, 128, 1);
      type(g, 'UID', 4, 22); type(g, '04 A2 3B 91', 4, 33); type(g, '5C 61 80', 4, 43); type(g, 'OK', 112, 53);
    };
    mark.onload = build; mark.src = 'img/mark.webp';
    const fonts = document.fonts && document.fonts.load ? Promise.all(['400 45px "Archivo Expanded"', '500 13px "JetBrains Mono"', '700 13px "JetBrains Mono"'].map((f) => document.fonts.load(f))) : Promise.resolve();
    fonts.catch(() => {}).then(() => { build(); small(); });
    let held = false;
    range.addEventListener('input', () => { held = true; put(); });
    range.addEventListener('pointerdown', () => { held = true; });
    // it shows itself once: from all coarse to nearly all sharp
    if (moving()) {
      range.value = 100;
      const io = new IntersectionObserver(([e]) => {
        if (!e.isIntersecting) return;
        io.disconnect();
        const t0 = performance.now() + 500;
        const go = (now) => {
          if (held) return;
          const t = clamp((now - t0) / 2200), k = t * t * (3 - 2 * t);
          range.value = 100 - 76 * k + 26 * clamp((now - t0 - 2300) / 900);
          put();
          if (now - t0 < 3300) requestAnimationFrame(go);
        };
        requestAnimationFrame(go);
      }, { threshold: 0.55 });
      io.observe(wipe);
    }
  }

  // ---- The five scenes: each picture comes up as its words arrive, and one line across the bottom draws what the
  //      band sounds like. The line is an illustration of each kind of signal, not a recording.
  const track = $('#scenes');
  if (track && moving() && innerWidth >= 900) {
    const scenes = $$('.scene', track), signal = $('#signal'), g = signal.getContext('2d');
    const bit = (n) => ((Math.sin(n * 127.1) * 43758.5453) % 1 + 1) % 1 > 0.5;
    const shape = {
      subghz: (x) => { const n = Math.floor(x / 34), f = (x / 34) % 1; return n % 9 === 8 ? 0 : f < (bit(n % 9) ? 0.72 : 0.26) ? Math.sin(x * 1.5) : 0; },       // a carrier switched on and off
      nfc: (x) => Math.sin(x * 0.55) * (bit(Math.floor(x / 26)) ? 1 : 0.62),                                                                                     // a carrier the card loads
      rfid: (x) => { const n = Math.floor(x / 44); return ((x / 44) % 1 < 0.5) === bit(n) ? 0.8 : -0.8; },                                                      // Manchester code
      infrared: (x) => { const n = Math.floor(x / 60), f = (x / 60) % 1; return f < 0.3 || (bit(n) && f < 0.16) ? (Math.floor(x / 3) % 2 ? 0.9 : 0) : 0; },       // bursts at 38 kHz
      ble: (x) => (Math.sin(x * 0.31) + Math.sin(x * 0.53) + Math.sin(x * 1.07)) / 3 * (Math.floor(x / 150) % 3 ? 1 : 0.08),                                       // packets
    };
    let on = false, level = 0, now = 'subghz', w = 0, h = 0;
    const fit = () => { const k = Math.min(2, devicePixelRatio); w = signal.offsetWidth; h = signal.offsetHeight; signal.width = w * k; signal.height = h * k; g.setTransform(k, 0, 0, k, 0, 0); };
    const line = (t) => {
      if (!on || !moving()) return;
      let best = 0;
      for (const s of scenes) {
        const r = s.getBoundingClientRect(), mid = (r.top + r.height / 2 - innerHeight / 2) / innerHeight;
        const v = clamp(1.7 - Math.abs(mid) * 2.5);
        s.style.setProperty('--in', v.toFixed(3));
        if (v > best) { best = v; if (now !== s.dataset.band) { now = s.dataset.band; level = 0; } }
      }
      level += (best - level) * 0.08;
      g.clearRect(0, 0, w, h);
      g.strokeStyle = '#57a6ff'; g.lineWidth = 1.25; g.beginPath();
      for (let x = 0; x <= w; x += 1.5) { const edge = Math.min(1, x / 260, (w - x) / 260); g.lineTo(x, h / 2 - shape[now](x + t * 0.09) * h * 0.34 * level * edge); }
      g.stroke();
      requestAnimationFrame(line);
    };
    fit(); addEventListener('resize', fit);
    new IntersectionObserver(([e]) => { const was = on; on = e.isIntersecting; if (on && !was) requestAnimationFrame(line); }, { rootMargin: '200px' }).observe(track);
  }

  // ---- Demo: a small stand-in for the device, in the page. It answers the phone's requests with the messages
  //      of the real link protocol (docs/PROTOCOL.md, version 2), and the "phone" draws each view it is sent,
  //      the way the app does. It mirrors the demo device in the app (lib/transport/demo_transport.dart), cut
  //      down to three apps. Nothing here talks to a real Fox One.
  const phoneBar = $('#phone-bar'), phoneScreen = $('#phone-screen'), wire = $('#wire'), linkHost = $('#link');
  if (phoneBar && phoneScreen && wire && linkHost) {
    const LOG_ROWS = 6, FADE_MS = 160;
    const lamp = lights($('#link-shot') || linkHost), air = zones($('#link-shot') || linkHost);
    const BAND_OF = { subghz: 'subghz', nfc: 'nfc', lfrfid: 'rfid', infrared: 'infrared' };     // the antenna an app works with
    const dotOut = $('#link-out'), dotIn = $('#link-in');
    const hop = (dot, cls) => { if (!dot || !moving()) return; dot.classList.remove(cls); void dot.offsetWidth; dot.classList.add(cls); };

    // -- the device
    const APPS = [
      { id: 'subghz', name: 'Sub-GHz', cat: 'main', icon: 'subghz', order: 10 },
      { id: 'nfc', name: 'NFC', cat: 'main', icon: 'nfc', order: 20 },
      { id: 'lfrfid', name: '125 kHz RFID', cat: 'main', icon: 'rfid', order: 30 },
      { id: 'infrared', name: 'Infrared', cat: 'main', icon: 'ir', order: 40 },
      { id: 'ibutton', name: 'iButton', cat: 'main', icon: 'ibutton', order: 50 },
      { id: 'archive', name: 'Files', cat: 'main', icon: 'files', order: 60 },
      { id: 'about', name: 'About', cat: 'settings', icon: 'about', order: 100 },
    ];
    const IN_THIS_PAGE = { subghz: true, nfc: true, about: true };
    const menu = (header, labels, onSelect) => ({
      view: { type: 'submenu', header, items: labels.map((l, i) => ({ l, i })), sel: 0 },
      input: (event) => { if (event.t === 'select') onSelect(event.i); },
    });
    const dialog = (header, text) => ({
      view: { type: 'dialog', header, text, center: 'OK' },
      input: (event) => { if (event.t === 'button') device.pop(); },
    });
    const device = {
      app: null, stack: [], vid: 0, seq: 0, timer: null,
      rootScreen(app) {
        if (app === 'subghz') {
          return menu('Sub-GHz', ['RSSI meter', 'Radio status', 'Read', 'Saved'], (i) => {
            if (i === 1) device.push({ view: { type: 'text_box', header: 'Radio status', text: '433 MHz  CC1101  part 0x00  version 0x14  OK\n915 MHz  CC1101  part 0x00  version 0x14  OK' } });
            else device.push(dialog('Not in the demo', 'This screen needs a real radio.'));
          });
        }
        if (app === 'nfc') {
          return menu('NFC', ['Read card', 'Reader info'], (i) => {
            if (i === 0) {
              device.push({ view: { type: 'loading', text: 'Hold a card to the back of the device' } });
              device.timer = setTimeout(() => {
                device.timer = null;
                if (device.app === 'nfc' && device.stack.length === 2) {
                  device.stack.pop();
                  emit({ evt: 'notify', seq: 'success' });
                  device.push({ view: { type: 'popup', header: 'ISO 14443-A', text: 'UID 04 A2 3B 91 5C 61 80', icon: 'ok' }, input: () => device.pop() });
                }
              }, 2000);
            } else device.push(dialog('PN532', 'Firmware 1.6'));
          });
        }
        return { view: { type: 'text_box', header: 'About', text: 'Fox One (demo device)\nFirmware 0.1.0\nTarget demo\nProtocol 2' } };
      },
      show() { const top = this.stack[this.stack.length - 1]; emit({ evt: 'gui.view', app: this.app, vid: this.vid, in: this.seq, view: top ? top.view : null }); },
      push(item) { this.stack.push(item); this.vid += 1; this.show(); },
      pop() { this.stack.pop(); this.vid += 1; if (this.stack.length === 0) this.close(); else this.show(); },
      close() {
        const app = this.app;
        if (this.timer !== null) { clearTimeout(this.timer); this.timer = null; }
        this.stack = [];
        this.show();
        this.app = null;
        emit({ evt: 'app.state', app, running: false });
      },
      // One request from the phone. Every request is answered.
      request(message) {
        const id = message.id;
        if (message.cmd === 'app.start') {
          if (this.app !== null) { emit({ id, ok: false, err: 'busy' }); return; }
          emit({ id, ok: true });
          this.app = message.app;
          emit({ evt: 'app.state', app: this.app, running: true });
          this.push(this.rootScreen(this.app));
        } else if (message.cmd === 'app.exit') {
          emit({ id, ok: true });
          if (this.app !== null) { this.vid += 1; this.close(); }
        } else if (message.cmd === 'gui.event') {
          if (this.app === null) { emit({ id, ok: false, err: 'no app' }); return; }
          if (message.vid !== this.vid) { emit({ id, ok: false, err: 'stale view' }); return; }
          this.seq += 1;
          emit({ id, ok: true, seq: this.seq });
          const top = this.stack[this.stack.length - 1];
          if (message.t === 'back') this.pop();
          else if (top.input) top.input(message);
          else this.show();
        }
      },
    };

    // -- the link
    let nextId = 3;                                        // 1 and 2 were sys.info and app.list, when the phone linked
    const send = (message) => {
      message = Object.assign({ id: nextId }, message);
      nextId += 1;
      record('Phone asks', message);
      hop(dotOut, 'is-out');
      device.request(message);
    };
    const emit = (message) => {
      record('id' in message ? 'Fox One answers' : 'Fox One sends', message);
      hop(dotIn, 'is-in');
      if (message.evt === 'gui.view') phone.view(message);
      else if (message.evt === 'app.state') { air.show(message.running ? BAND_OF[message.app] || null : null); if (!message.running) phone.launcher(); }
      else if (message.evt === 'notify') (message.seq === 'error' ? lamp.error : lamp.success)();
    };
    const record = (who, message, old) => {
      const row = el('li', old ? '' : 'is-new');
      row.append(el('span', 'rd-label rd-muted', who), el('code', '', JSON.stringify(message)));
      wire.append(row);
      while (wire.children.length > LOG_ROWS) wire.firstChild.remove();
    };

    // -- the phone
    const two = (n) => String(n).padStart(2, '0');
    const indexRow = (number, title, detail, onPress) => {
      const row = el('button', 'rd-index-row');
      row.type = 'button';
      const main = el('span', 'rd-index-row__main');
      main.append(el('span', 'rd-index-row__title', title));
      if (detail) main.append(el('span', 'rd-index-row__detail', detail));
      row.append(el('span', 'rd-index-row__num', two(number)), main, el('span', 'rd-index-row__arrow', '\u2192'));
      if (onPress) row.addEventListener('click', onPress); else row.disabled = true;
      return row;
    };
    const head = (text) => el('p', 'rd-display phone__head', text);
    const action = (text, onPress) => { const b = el('button', 'rd-action', text); b.type = 'button'; b.addEventListener('click', onPress); return b; };
    const phone = {
      pending: 0,
      // Swap the screen with the system's one short fade (none for the first screen).
      swap(barNodes, screenNodes, atOnce) {
        const hadFocus = linkHost.contains(document.activeElement);
        const put = () => {
          phoneBar.replaceChildren(...barNodes);
          phoneScreen.replaceChildren(...screenNodes);
          phoneScreen.removeAttribute('data-fading');
          phoneScreen.scrollTop = 0;
          if (hadFocus) phoneScreen.focus({ preventScroll: true });
        };
        clearTimeout(this.pending);
        if (atOnce || !moving()) { put(); return; }
        phoneScreen.setAttribute('data-fading', '');
        this.pending = setTimeout(put, FADE_MS);
      },
      launcher(atOnce) {
        const lockup = el('span', 'rd-lockup');
        const mark = el('img', 'lockup__mark');
        mark.src = 'img/mark.webp'; mark.alt = ''; mark.width = 28; mark.height = 28;
        lockup.append(mark, el('span', 'rd-lockup__name', 'Fox One'));
        const nodes = [head('Fox One')];
        let number = 0;
        const section = (label, apps, withWingman) => {
          nodes.push(el('span', 'rd-section-label', label));
          const list = el('div', 'phone__rows');
          if (withWingman) list.append(indexRow(++number, 'AI Wingman', 'Not armed. On-device AI', null));
          for (const app of apps) list.append(indexRow(++number, app.name, null, IN_THIS_PAGE[app.id] ? () => send({ cmd: 'app.start', app: app.id }) : null));
          nodes.push(list);
        };
        section('Applications', APPS.filter((a) => a.cat === 'main'), false);
        section('System', APPS.filter((a) => a.cat !== 'main'), true);
        const foot = el('div', 'phone__foot');
        foot.append(el('span', 'rd-label', 'Battery 87%'), el('span', 'rd-label', 'FW 0.1.0 \u00b7 SD yes'));
        nodes.push(el('div', 'phone__grow'), foot);
        this.swap([lockup, el('span', 'rd-status rd-status--ok', 'Linked')], nodes, atOnce);
      },
      view(message) {
        if (message.view === null) return;                 // the app closed; app.state brings the launcher back
        const view = message.view, vid = message.vid, nodes = [];
        if (view.type === 'submenu') {
          nodes.push(head(view.header));
          const list = el('div', 'phone__rows rows');
          for (const [n, item] of view.items.entries()) list.append(indexRow(n + 1, item.l, null, () => send({ cmd: 'gui.event', vid, t: 'select', i: item.i })));
          nodes.push(list);
        } else if (view.type === 'text_box') {
          nodes.push(head(view.header), el('div', 'phone__text', view.text));
        } else if (view.type === 'dialog') {
          nodes.push(head(view.header), el('p', 'phone__say', view.text));
          const buttons = el('div', 'phone__buttons');
          for (const side of ['left', 'center', 'right']) {
            if (!view[side]) continue;
            const b = el('button', 'rd-button', view[side]);
            b.type = 'button';
            b.addEventListener('click', () => send({ cmd: 'gui.event', vid, t: 'button', b: side }));
            buttons.append(b);
          }
          nodes.push(el('div', 'phone__grow'), buttons);
        } else if (view.type === 'popup') {
          const tone = view.icon === 'ok' ? ['rd-status--ok', 'Done'] : view.icon === 'error' ? ['rd-status--alert', 'Failed'] : ['', 'Notice'];
          const m = el('button', 'phone__message');
          m.type = 'button';
          m.append(el('span', 'rd-status ' + tone[0], tone[1]), el('span', 'rd-display', view.header), el('span', 'rd-mono', view.text), el('span', 'rd-label', 'Tap to continue'));
          m.addEventListener('click', () => send({ cmd: 'gui.event', vid, t: 'ok' }));
          nodes.push(m);
        } else if (view.type === 'loading') {
          const working = el('div', 'phone__working');
          const bar = el('div', 'rd-progress');
          bar.setAttribute('role', 'progressbar');
          bar.setAttribute('aria-label', 'Working');
          working.append(el('p', 'rd-title', view.text), bar);
          nodes.push(working);
        }
        this.swap([action('\u2039 Back', () => send({ cmd: 'gui.event', vid, t: 'back' })), action('Close', () => send({ cmd: 'app.exit' }))], nodes);
      },
    };

    // The phone has just linked: it asked for sys.info (in the page already) and for the app list.
    record('Phone asks', { id: 2, cmd: 'app.list' }, true);
    record('Fox One answers', { id: 2, ok: true, apps: APPS }, true);
    const note = $('#link-note');
    if (note) note.textContent = 'Simulated in this page. Sub-GHz, NFC and About are in the demo; the other rows need the app.';
    phone.launcher(true);
  }

  // ---- Taken apart: when the device comes into view it springs apart, layer after layer, shows each one in turn
  //      and stays open. Run the pointer over the stack, or pick a row, and that layer gets room while the others
  //      step back. A click puts it together. It costs no scrolling, and plays again when it comes back into view.
  const stage = $('#apart-stage'), partsList = $('#parts');
  if (stage && partsList) {
    const ORDER = ['shell', 'board', 'cell', 'plate', 'ring'];                 // top to bottom
    const toggle = $('#apart-toggle'), askLayer = $('#apart-ask');
    const pictures = $$('.apart__layer', stage);
    const layers = ORDER.map((part) => {
      const li = $(`li[data-part="${part}"]`, partsList);
      const row = el('button', 'part');                                        // a row picks its layer
      row.type = 'button';
      row.setAttribute('aria-pressed', 'false');
      row.append(...li.childNodes);
      li.append(row);
      const img = $(`.apart__layer[data-part="${part}"]`, stage), call = $(`.apart__call[data-part="${part}"]`, stage);
      return { row, img, call, dy: parseFloat(img.style.getPropertyValue('--dy')), t: 0, v: 0, gap: 0, gv: 0 };
    });
    const mid = (layers.length - 1) / 2;
    let open = false, turnedAt = 0, mix = 0, focus = -1, pinned = -1;
    const show = (k) => {
      focus = k;
      layers.forEach((l, i) => {
        for (const n of [l.row, l.call]) n.classList.toggle('is-on', i === k);
        for (const n of [l.img, l.call]) n.classList.toggle('is-dim', k >= 0 && i !== k);
        l.row.setAttribute('aria-pressed', String(i === k));
      });
    };
    const label = () => { toggle.textContent = open ? 'Put together' : 'Take apart'; };
    const turn = (to) => { if (open === to) return; open = to; turnedAt = performance.now(); if (!open) { pinned = -1; show(-1); } label(); };
    toggle.hidden = false;
    askLayer.hidden = false;

    // -- the springs
    let raf = 0, last = 0, seen = false, swayTo = 0, sway = 0;
    const spring = (l, x, v, to, k, c, dt) => { l[v] += ((to - l[x]) * k - l[v] * c) * dt; l[x] += l[v] * dt; };
    const step = (dt, now) => {
      const since = now - turnedAt;
      const home = layers.every((l) => l.t < 0.004 && Math.abs(l.v) < 0.05);
      mix = clamp(mix + (open ? 1 : home ? -1 : 0) * dt / 0.14);               // the layers take over before they move, and hand back after
      layers.forEach((l, i) => {
        const far = Math.abs(i - mid);                                         // the outer layers leave first and come home last
        const go = since > (open ? 130 + (mid - far) * 90 : far * 55);
        spring(l, 't', 'v', go === open ? 1 : 0, open ? 95 : 190, open ? 11.5 : 21, dt);
        if (l.t < 0) { l.t = 0; l.v *= -0.22; }                                // it lands on the layer next to it
        spring(l, 'gap', 'gv', open && focus >= 0 ? Math.sign(i - focus) * 2.6 : 0, 170, 19, dt);
      });
      sway += (swayTo - sway) * Math.min(1, dt * 7);
    };
    const paint = (now) => {
      stage.style.setProperty('--mix', mix.toFixed(3));
      layers.forEach((l, i) => {
        const float = Math.sin(now / 1150 - i * 0.75) * 0.24 * clamp(l.t);
        const ox = (mid - i) * sway * 1.15 * clamp(l.t), oy = l.gap * clamp(l.t) + float;
        for (const n of [l.img, l.call]) { n.style.setProperty('--t', l.t.toFixed(4)); n.style.setProperty('--ox', ox.toFixed(3)); n.style.setProperty('--oy', oy.toFixed(3)); }
      });
    };
    const frame = (now) => {
      raf = 0;
      if (!seen || document.hidden || !moving()) return;
      let dt = Math.min(0.05, (now - last) / 1000);
      last = now;
      for (; dt > 0; dt -= 1 / 120) step(Math.min(dt, 1 / 120), now);          // small steps keep the springs steady at any frame rate
      paint(now);
      raf = requestAnimationFrame(frame);
    };
    const run = () => { if (!raf && moving()) { last = performance.now(); raf = requestAnimationFrame(frame); } };

    // -- a look at each layer in turn, once, unless the reader is quicker
    let toured = false, touched = false, touring = 0;
    const tour = (k) => {
      clearTimeout(touring);
      if (touched || !open || !seen) { if (!touched) show(-1); return; }
      show(k < layers.length ? k : -1);
      if (k < layers.length) touring = setTimeout(() => tour(k + 1), 620);
    };
    const hands = () => { touched = true; clearTimeout(touring); };

    const back = () => { for (const l of layers) { l.t = l.v = l.gap = l.gv = 0; } mix = 0; open = false; pinned = -1; clearTimeout(touring); show(-1); label(); paint(0); };
    if (moving()) {
      label();
      const ready = () => Promise.all(pictures.map((n) => (n.decode ? n.decode().catch(() => {}) : null)));
      new IntersectionObserver((entries) => {
        const e = entries[entries.length - 1];
        if (!e.isIntersecting) { if (seen && moving()) { seen = false; back(); } return; }
        if (e.intersectionRatio < 0.45 || seen) return;
        seen = true;
        ready().then(() => {
          if (!seen) return;
          run();
          turn(true);
          if (!toured) { toured = true; touring = setTimeout(() => tour(0), 1250); }
        });
      }, { threshold: [0, 0.45] }).observe(stage);
      document.addEventListener('visibilitychange', () => { if (!document.hidden && seen) run(); });
    }

    // -- hands on it
    const pick = (k) => { hands(); if (!open) turn(true); show(k); };
    layers.forEach((l, i) => {
      l.row.addEventListener('pointerenter', (e) => { if (e.pointerType === 'mouse') pick(i); });
      l.row.addEventListener('pointerleave', (e) => { if (e.pointerType === 'mouse') show(pinned); });
      l.row.addEventListener('click', () => { pinned = pinned === i ? -1 : i; pick(pinned); if (!moving()) still(true); });
    });
    stage.addEventListener('pointermove', (e) => {
      if (e.pointerType !== 'mouse' || !moving()) return;
      const box = stage.getBoundingClientRect(), unit = box.width / 100;
      swayTo = ((e.clientX - box.left) / box.width - 0.4) * 2;
      if (!open || layers[0].t < 0.8) return;
      hands();
      const y = (e.clientY - box.top) / unit, x = (e.clientX - box.left) / box.width;
      if (x > 0.8) { if (focus !== pinned) show(pinned); return; }             // over the names, not the device
      let best = -1, near = Infinity;
      layers.forEach((l, i) => {
        const far = Math.abs(y - ((l.img.offsetTop + l.img.offsetHeight / 2) / unit + l.dy)) - (i === focus ? 1.2 : 0);
        if (far < near) { near = far; best = i; }
      });
      if (best !== focus) show(best);
    });
    stage.addEventListener('pointerleave', () => { swayTo = 0; if (focus !== pinned && touched) show(pinned); });
    const flip = () => { hands(); if (moving()) turn(!open); else still(!open); };
    stage.addEventListener('click', flip);
    toggle.addEventListener('click', flip);

    // -- without motion the device shows taken apart; the same hands work, in one step
    const still = (to) => {
      open = to;
      if (raf) { cancelAnimationFrame(raf); raf = 0; }
      stage.style.setProperty('--mix', to ? '1' : '0');
      for (const l of layers) for (const n of [l.img, l.call]) { n.style.setProperty('--t', to ? '1' : '0'); n.style.removeProperty('--ox'); n.style.removeProperty('--oy'); }
      if (!to) { pinned = -1; show(-1); }
      label();
    };
    if (!moving()) still(true);
    document.addEventListener('motion-off', () => { clearTimeout(touring); show(pinned); still(true); });
  }

  // ---- Scroll behaviour: reveal what enters, draw the rules, plot the drawings, show reading progress
  if (!('IntersectionObserver' in window) || !moving()) { inlineCopper(); return; }
  const calm = () => { root.classList.remove('motion'); document.dispatchEvent(new Event('motion-off')); };   // show everything and stop

  // Text blocks, rows and band rules, as they enter. Things that enter together follow each other 70 ms apart;
  // the steps of an order follow each other like steps.
  let reported = false;
  const onReveal = (entries, observer) => {
    reported = true;
    let k = 0, s = 0;
    for (const e of entries) {
      if (!e.isIntersecting) continue;
      if (e.target.hasAttribute('data-reveal')) e.target.style.transitionDelay = e.target.closest('.order') ? `${s++ * 380}ms` : `${Math.min(k++, 8) * 70}ms`;
      e.target.classList.add('is-in');
      observer.unobserve(e.target);
    }
  };
  // Content waits until it is a little way in. The footer has no further to scroll, so it reveals at the edge.
  const reveal = new IntersectionObserver(onReveal, { rootMargin: '0px 0px -6% 0px', threshold: 0.01 });
  const atEdge = new IntersectionObserver(onReveal);
  for (const n of $$('[data-reveal], .rd-band, .feature, .rows, .facts')) (n.closest('footer') ? atEdge : reveal).observe(n);

  // A plate plots its drawing once a quarter of it is on screen
  if (copper) {
    const near = new IntersectionObserver((entries) => { if (entries.some((e) => e.isIntersecting)) { near.disconnect(); inlineCopper(); } }, { rootMargin: '900px' });
    near.observe(copper);
  }
  const plot = new IntersectionObserver((entries) => {
    let k = 0;
    for (const e of entries) {
      if (!e.isIntersecting) continue;
      const n = e.target;
      setTimeout(() => n.classList.add('is-in'), k++ * 180);
      plot.unobserve(n);
    }
  }, { threshold: 0.25 });
  for (const n of $$('[data-draw]')) plot.observe(n);

  // Reading progress: a hairline along the nav rule
  const nav = $('.site-nav');
  let queued = false;
  const progress = () => {
    queued = false;
    const max = root.scrollHeight - window.innerHeight;
    nav.style.setProperty('--progress', max > 0 ? clamp(window.scrollY / max).toFixed(4) : '0');
  };
  window.addEventListener('scroll', () => { if (!queued) { queued = true; requestAnimationFrame(progress); } }, { passive: true });
  progress();

  // Never leave the page hidden: if the observer has not reported at all (an unusual embed), show everything.
  // The clock starts only once frames are being drawn, so a page opened in a background tab keeps its motion.
  requestAnimationFrame(() => setTimeout(() => requestAnimationFrame(() => { if (!reported) calm(); }), 2000));
  // If reduced motion is switched on while the page is open, stop.
  const quiet = matchMedia('(prefers-reduced-motion: reduce)');
  if (quiet.addEventListener) quiet.addEventListener('change', () => { if (quiet.matches) calm(); });
})();
