// What the three music pages have in common: the tabs, the pages in them, and the
// talk with the player process. A service file (youtube.js, spotify.js, apple.js)
// follows this one inside the same function and fills in `service`.
const FS = '\x1f', RS = '\x1e', MOST = 500;
const HOME = 0, LIBRARY = 1, QUEUE = 2, SEARCH = 3;
const clean = (s, n) => String(s ?? '').replace(/[\x00-\x1f]+/g, ' ').trim().slice(0, n);
const send = (...f) => window.chrome.webview.postMessage(f.join(FS));
const sleep = ms => new Promise(r => setTimeout(r, ms));
const log = e => send('log', clean(e?.stack || e, 200));
const told = s => send('told', clean(s, 60));
const kept = {
  get: k => { try { return localStorage.getItem('flamingo-' + k); } catch { return null; } },
  set: (k, v) => { try { localStorage.setItem('flamingo-' + k, v); } catch { } },
};
let service; // set by the service file

// ---- what is playing ----
let track = '', artFor = '';
let wanted = false;   // our station is on: something should play
let asks = 0;         // goes up with each start, resume and stop: work that waits checks that it is still the latest
let starting = 0;     // the ask of a song that was chosen and is on its way
let chosen = null;    // that song: a pause can come first, and then it is what goes on
const latest = () => { const n = asks; return () => wanted && n === asks; };
const stop = () => { wanted = false; asks++; starting = 0; };
let volumeBack = 0;   // some pages forget the volume, so it is kept here
let loud = null;      // the normal volume, while someone talks
let sent = '', closely = 0; // what was last reported, and until when to look often
const sign = s => [s.playing, s.ad, s.id, s.title, s.artist, s.art, s.dur > 0].join(FS);
function report(s = service.now()) {
  if (!s) return;
  sent = sign(s);
  if (volumeBack < 2 && service.volume() != null) { // only once the page can tell and set the volume
    volumeBack = s.playing ? 2 : 1;
    const was = kept.get('volume');
    if (was !== null && loud === null && service.volume() !== +was) service.setVolume(+was);
  }
  send('state', s.playing ? 1 : 0, s.ad ? 1 : 0, (s.pos || 0).toFixed(2), (s.dur || 0).toFixed(2), Math.round(loud ?? service.volume() ?? -1), // -1: not known
    s.liked ? 1 : 0, service.signedIn() ? 1 : 0, clean(s.id, 100), clean(s.title, 150), clean(s.artist, 150),
    s.shuffle ? 1 : 0, s.repeat || 0, s.preview ? 1 : 0, clean(s.debug, 80),
    wanted && !s.playing && !s.ad && s.id && s.title ? 1 : 0); // it is about to play
  if (s.id !== track) {
    track = s.id;
    if (s.id) { service.remember?.(s.id); soon(); }
    setTimeout(remark, 500);
  }
  if (!s.ad && s.art !== artFor) { artFor = s.art; sendArt(s.art); }
}
// A song changes. No event tells when its name, length and cover are there, so for a few seconds it is looked up often.
async function soon() {
  const idle = Date.now() >= closely;
  closely = Date.now() + 4000;
  if (!idle) return;
  while (Date.now() < closely) {
    await sleep(100);
    const s = service.now();
    if (s && sign(s) !== sent) report(s);
  }
}
async function sendArt(src) {
  if (!src) return send('art', '');
  try {
    const blob = await (await fetch(src, { credentials: 'omit' })).blob();
    const bmp = await createImageBitmap(blob);
    const side = Math.min(bmp.width, bmp.height), c = new OffscreenCanvas(160, 160), g = c.getContext('2d');
    g.drawImage(bmp, (bmp.width - side) / 2, (bmp.height - side) / 2, side, side, 0, 0, 160, 160);
    bmp.close();
    const px = g.getImageData(0, 0, 160, 160).data;
    let s = '';
    for (let i = 0; i < px.length; i += 4) s += String.fromCharCode(px[i + 2], px[i + 1], px[i]);
    if (src === artFor) send('art', btoa(s));
  } catch { if (src === artFor) send('art', ''); }
}
// Quieter while someone talks. The normal volume is kept, also if this ends early.
function duck(on) {
  if (on === (loud !== null)) return;
  if (on) { loud = service.volume() ?? null; if (loud === null) return; kept.set('volume', loud); service.setVolume(Math.round(loud * 0.4)); }
  else { const v = loud; loud = null; service.setVolume(v); }
}

// ---- pages ----
// A row: title, sub; one of: play (what plays it), open (the page behind it), goes (something to do); menu: it has one;
// now: it is what plays; text: only a line to read.
// Each tab has its pages, one on top of another; the last one shows.
const tabs = [[], [], [], []];
let view = HOME;
const shown = () => tabs[view].at(-1);
function send_page(same = 0) { // same: only the marks or the end changed, so the place in the list stays
  const p = shown();
  if (!p) return;
  send('list', view, same, p.busy ? 1 : 0, tabs[view].length - 1, p.row || 0, clean(p.head, 90), clean(p.note, 150),
    ...p.items.slice(0, MOST).map(i => [clean(i.title, 90), clean(i.sub, 90), (service.isNow(i) ? 1 : 0) | (i.text ? 8 : (i.open || i.goes ? 2 : 0) | (i.menu ? 4 : 0))].join(RS)));
}
// fill(page) puts rows in page.items, or returns a note that says why there are none.
// It may set page.more: a function that adds the next part and says whether another follows.
async function push(tab, head, fill, root = false) {
  const p = { head, items: [], busy: true, row: 0, at: Date.now(), signedIn: service.signedIn(), track };
  p.early = () => { if (p.busy && p.items.length) { p.busy = false; if (shown() === p) send_page(); } }; // the first rows, while the rest still comes
  if (root) tabs[tab] = [p]; else tabs[tab].push(p);
  if (tab === view) send_page();
  try { p.note = await fill(p) || ''; } catch (e) { p.note = service.name + ' did not answer. Try again.'; p.at = 0; log(e); }
  const again = p.busy ? 0 : 1; // its first rows already show, so the place in the list stays
  p.busy = false;
  p.whole = true;
  if (Date.now() - p.at > 1500 && p.at) send('log', `tab ${tab} took ${Date.now() - p.at} ms`);
  if (shown() === p) send_page(again);
  if (p.more && !p.note) rest(p);
}
async function rest(p) { // a long list comes in parts, while it is the one that shows
  if (p.resting) return;
  p.resting = true;
  try {
    for (p.part ??= 0; p.part < (p.parts || 10) && p.more && p.items.length < MOST; p.part++) {
      await sleep(300);
      if (shown() !== p) break;
      if (!await p.more()) p.more = null;
      if (shown() === p) send_page(1);
    }
  } catch (e) { p.more = null; log(e); }
  p.resting = false;
}
function send_again(p) { send_page(); if (p.whole && p.more && !p.note) rest(p); }
const searches = () => { try { return JSON.parse(kept.get('searches')) || []; } catch { return []; } };
function search(query) {
  kept.set('searches', JSON.stringify([query, ...searches().filter(q => q.toLowerCase() !== query.toLowerCase())].slice(0, 20)));
  return p => service.results(p, query);
}
const roots = {
  [HOME]: p => service.home(p),
  [LIBRARY]: p => service.signedIn() ? service.library(p) : 'Sign in to see your library',
  [QUEUE]: async p => { p.items = await service.queue(); p.row = Math.max(0, p.items.findIndex(i => service.isNow(i))); return p.items.length ? '' : 'Nothing is queued yet'; },
  [SEARCH]: p => { p.items = searches().map(q => ({ title: q, sub: 'Searched before', goes: () => push(SEARCH, q, search(q)) })); return p.items.length ? '' : 'Search for a song, artist or playlist'; },
};
function show(which) {
  view = which;
  const p = shown();
  // What was open in a tab is still there, unless the account changed. If it is old, it shows until the new one is there.
  if (p && p.whole && p.signedIn === service.signedIn()) {
    if (which === QUEUE) { if (p.items.length && p.track === track) { send_page(); return remark(); } }
    else if (p.at) { send_again(p); if (Date.now() - p.at > 600000 && tabs[which].length === 1) refresh(which, p); return; }
  }
  push(which, '', roots[which], true);
}
async function refresh(which, old) {
  const p = { head: '', items: [], row: old.row, at: Date.now(), signedIn: old.signedIn, track, early() { } };
  old.at = Date.now(); // once at a time
  try { p.note = await roots[which](p) || ''; } catch (e) { return log(e); }
  p.whole = true;
  if (tabs[which].length !== 1 || tabs[which][0] !== old || !p.items.length) return;
  tabs[which] = [p];
  if (shown() === p) send_page(1);
}
function back() {
  if (tabs[view].length < 2) return;
  tabs[view].pop();
  send_again(shown());
}
// A new song plays: the marks move, and the queue may have changed.
async function remark() {
  const p = shown();
  if (!p || p.busy || p.text) return;
  if (view === QUEUE && tabs[QUEUE].length === 1) { p.items = await service.queue(); p.note = p.items.length ? '' : 'Nothing is queued yet'; if (shown() !== p) return; }
  send_page(1);
}
function requeue() { const p = tabs[QUEUE][0]; if (view === QUEUE && shown() === p && p && !p.busy) push(QUEUE, '', roots[QUEUE], true); }
function pick(i) { // the select button on a row
  const p = shown(), it = p?.items[i];
  if (!it || it.text) return;
  p.row = i;
  if (it.goes) return it.goes();
  if (it.open) return push(view, it.title, q => service.browse(q, it.open));
  start(it, p);
}
function start(it, p) {
  wanted = true;
  const n = starting = ++asks;
  chosen = [it, p];
  Promise.resolve(service.start(it, p)).catch(e => { if (n === asks) told(service.why?.(e) || 'That did not play'); log(e); }).then(() => { if (starting === n) starting = 0; if (n === asks) chosen = null; });
}
function menu(i) { // i < 0: the song that plays
  const p = shown(), at = view;
  if (!p || p.menu || p.text) return;
  Promise.resolve(i < 0 ? service.nowItem() : p.items[i]).then(it => {
    if (!it?.menu || shown() !== p) return;
    if (i >= 0) p.row = i;
    push(at, it.title, async m => { m.menu = true; m.items = await service.offers(it); return m.items.length ? '' : 'Nothing to do with this one'; });
  }).catch(log);
}
async function act(work, done, levels = 1) { // from a menu: do it, say so, and go back
  const p = shown();
  try { await work(); told(done); } catch (e) { told(service.why?.(e) || 'That did not work'); log(e); }
  if (shown() !== p) return; // meanwhile the player went elsewhere
  for (; levels > 1 && tabs[view].length > 1; levels--) tabs[view].pop();
  back();
}
function lines(p, words) { // a text, cut to the panel's width
  p.text = true;
  for (const line of words.split(/\r?\n/)) {
    let l = '';
    for (const w of line.trim().split(/\s+/)) { if (l && l.length + w.length > 40) { p.items.push({ title: l, text: true }); l = ''; } l += (l ? ' ' : '') + w; }
    p.items.push({ title: l || ' ', text: true });
  }
  p.items.length = Math.min(p.items.length, MOST);
}

// ---- commands ----
const wrong = e => { told(service.why?.(e) || 'That did not work'); log(e); };
// One press, one song. While the page is still busy with a skip, the same one again is left out: a press can come twice,
// and when the game leaves the page no time, presses pile up and would all count at once. Nobody presses twice in a quarter of a second.
let skipping = null; // the last skip: which way, when, from which song and from where in it
function skip(way) {
  wanted = true; // a skip starts the next song, also after a pause
  const s = service.now() || {}, l = skipping, t = Date.now();
  if (l && l.way === way && (t - l.at < 250 || (t - l.at < 3000 && s.id === l.id && (s.pos || 0) >= l.pos))) { send('log', `skip ${way}: left out, ${t - l.at} ms after the last`); return; }
  skipping = { way, at: t, id: s.id, pos: s.pos || 0 }; // going back within a song only starts it again: then the place in it is lower
  send('log', `skip ${way}, ${Math.round(s.pos || 0)} s into the song`);
  return service[way]();
}
const commands = {
  toggle: () => service.toggle(),
  next: () => skip('next'),
  prev: () => skip('prev'),
  seekby: a => service.seekBy(+a),
  volume: a => { if (service.volume() == null || !Number.isFinite(+a) || +a < 0 || +a > 100) return; kept.set('volume', +a); if (loud !== null) loud = +a; return service.setVolume(loud !== null ? Math.round(loud * 0.4) : +a); },
  like: () => service.like(),
  shuffle: async () => { await service.shuffle(); setTimeout(requeue, 600); },
  repeat: () => service.repeat(),
  resume: () => { wanted = true; if (starting) return; if (chosen) return start(...chosen); asks++; return service.resume(); }, // a chosen song goes first
  pause: () => { stop(); return service.pause(); },
  duck: a => duck(a === '1'),
  search: (a, text) => { view = SEARCH; push(SEARCH, '', search(text), true); },
  view: a => show(+a),
  play: a => pick(+a),
  menu: a => menu(+a),
  back,
  signin: () => service.signIn?.(),
};
function run() { // the service file calls this last
  window.chrome.webview.addEventListener('message', e => {
    const [cmd, arg, text] = String(e.data).split(FS);
    if (!Object.hasOwn(commands, cmd)) return;
    if (['next', 'prev', 'play', 'resume', 'toggle'].includes(cmd)) soon();
    try { Promise.resolve(commands[cmd](arg, text)).catch(wrong).then(() => setTimeout(report, 150)); } catch (e) { wrong(e); }
  });
  let last = 0;
  for (const n of ['play', 'playing', 'pause', 'seeked', 'volumechange', 'ended', 'loadedmetadata'])
    document.addEventListener(n, () => { if (n === 'ended') soon(); setTimeout(report, 60); }, true);
  document.addEventListener('timeupdate', () => { const t = Date.now(); if (t - last > 3000) { last = t; report(); } }, true);
  const begin = async () => {
    try { await service.ready?.(); } catch (e) { log(e); return send('broken'); }
    send('ready', service.signedIn() ? 1 : 0);
    report();
  };
  // Not the 'load' event: it waits for every picture. ready() looks for what the service needs.
  if (document.readyState !== 'loading') begin(); else document.addEventListener('DOMContentLoaded', begin);
}
