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
    const under = { apps: 'bands', back: 'hardware', spec: 'hardware', source: 'status' };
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

  // ---- Hero: Fox One links to a phone, then works through its five bands. It plays like a muted video and
  //      rests when out of sight.
  const heroHost = $('#hero-shot');
  if (heroHost && $('.zone', heroHost)) {
    const lamp = lights(heroHost), bands = zones(heroHost);
    const caption = $('#hero-state');
    let visible = true, wake = null;
    const awake = () => visible && !document.hidden;
    const gate = () => (awake() ? Promise.resolve() : new Promise((done) => { wake = done; }));
    const stir = () => { if (awake() && wake) { const w = wake; wake = null; w(); } };
    new IntersectionObserver(([e]) => { visible = e.isIntersecting; stir(); }).observe(heroHost);
    document.addEventListener('visibilitychange', stir);
    const pause = async (ms) => { await wait(ms); await gate(); };
    const say = (state, text) => { if (!caption) return; caption.dataset.state = state; caption.textContent = text; };
    const tour = [
      ['subghz', 'Sub-GHz · Reading at 433.92 MHz', 'Sub-GHz · Key read'],
      ['nfc', 'NFC · Waiting for a card', 'NFC · Card read'],
      ['rfid', '125 kHz · Waiting for a tag', '125 kHz · Tag read'],
      ['infrared', 'Infrared · Learning a remote', 'Infrared · Signal learned'],
      ['ble', '2.4 GHz · Measuring the channels', '2.4 GHz · Channels measured'],
    ];
    const play = async () => {
      await decoded(heroHost);
      if (!moving()) {                                    // no motion: one telling moment, standing still
        bands.show('nfc');
        lamp.set('status', true);
        say('led', 'NFC · Card read');
        return;
      }
      bands.show(null);
      say('off', 'Off');
      await pause(900);
      say('work', 'Starting');
      await pause(1100);
      say('ok', 'Linked to a phone');
      await pause(1500);
      while (moving()) {
        for (const [band, working, done] of tour) {
          bands.show(band);
          say('work', working);
          await pause(2900);
          if (!moving()) return;
          say('led', done);
          await lamp.success();
          await pause(1300);
          bands.show(null);
          await pause(520);
          if (!moving()) return;
        }
        say('ok', 'Linked to a phone');
        await pause(2200);
      }
    };
    play();
    document.addEventListener('motion-off', () => { bands.show('nfc'); lamp.set('status', true); say('led', 'NFC · Card read'); });
  }

  // ---- Bands: the five take turns on the face; a row picks one
  const bandRows = $$('#band-rows [data-band]'), bandShot = $('#bands-shot');
  if (bandRows.length && bandShot) {
    const face = zones(bandShot), hint = $('#band-hint');
    let at = -1, touched = false, turn = 0, seen = false;
    const show = (k) => {
      at = k;
      bandRows.forEach((r, i) => { r.classList.toggle('is-on', i === k); r.setAttribute('aria-pressed', String(i === k)); });
      face.show(k < 0 ? null : bandRows[k].dataset.band);
    };
    const next = () => { clearTimeout(turn); if (touched || !seen || !moving()) return; show((at + 1) % bandRows.length); turn = setTimeout(next, 3400); };
    bandRows.forEach((r, i) => {
      r.setAttribute('aria-pressed', 'false');
      r.addEventListener('click', () => { touched = true; clearTimeout(turn); show(i); });
      r.addEventListener('pointerenter', (e) => { if (e.pointerType === 'mouse') { touched = true; clearTimeout(turn); show(i); } });
    });
    if (hint) hint.hidden = false;
    if ('IntersectionObserver' in window && moving()) {
      show(-1);
      new IntersectionObserver(([e]) => {
        seen = e.isIntersecting;
        if (seen && at < 0) decoded(bandShot).then(() => { turn = setTimeout(next, 500); });
        else if (seen) { turn = setTimeout(next, 1800); }
        else clearTimeout(turn);
      }, { threshold: 0.35 }).observe(bandShot);
    } else show(1);
    document.addEventListener('motion-off', () => { clearTimeout(turn); if (at < 0) show(1); });
  }

  // ---- The scale: a band lights when its row is under the pointer or has the keyboard
  const scale = $('#scale svg');
  if (scale) {
    const mark = (part, on) => {
      for (const g of $$(`[data-part="${part}"]`, scale)) g.classList.toggle('is-on', on);
      scale.classList.toggle('has-on', !!$('.is-on', scale));
    };
    for (const row of $$('#app-rows [data-part]')) {
      const part = row.dataset.part;
      const on = (yes) => { row.classList.toggle('is-on', yes); mark(part, yes); };
      row.addEventListener('pointerenter', () => on(true));
      row.addEventListener('pointerleave', () => on(false));
    }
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
  // The hero's picture leaves a little slower than its words: how far the hero has gone is --away
  const nav = $('.site-nav'), heroBand = $('.hero');
  let queued = false;
  const progress = () => {
    queued = false;
    const max = root.scrollHeight - window.innerHeight;
    nav.style.setProperty('--progress', max > 0 ? clamp(window.scrollY / max).toFixed(4) : '0');
    if (heroBand) heroBand.style.setProperty('--away', clamp(window.scrollY / Math.max(1, heroBand.offsetHeight)).toFixed(4));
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
