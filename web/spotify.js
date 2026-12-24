// Runs after core.js inside the official open.spotify.com page. Spotify's page has no
// player that a script could ask, so this reads what the page shows and presses its
// buttons. Lists are read page by page, the way a person would open them.
// Without an account Spotify lets you look and search, but plays nothing.
if (location.hostname !== 'open.spotify.com') return;
const $ = (id, from = document) => from.querySelector(`[data-testid="${id}"]`);
const all = (sel, from = document) => [...from.querySelectorAll(sel)];
const words = e => clean(e?.textContent, 150);
const main = () => document.querySelector('main') || document;
const ROW = '[data-testid="tracklist-row"]', CARD = '[data-encore-id="card"][aria-labelledby*="spotify:"]';
// The page says itself whether somebody is signed in, in the settings it comes with. Its buttons are the second way to tell.
let anonymous;
const signedIn = () => {
  if (anonymous === undefined) { try { anonymous = JSON.parse(atob(document.getElementById('appServerConfig').textContent.trim())).isAnonymous; } catch { } }
  return typeof anonymous === 'boolean' ? !anonymous : !!$('user-widget-link');
};
const seconds = t => { const n = String(t || '').match(/\d+/g); return n ? n.reduce((s, v) => s * 60 + +v, 0) : 0; };

// ---- going to a page, and what is on it ----
const looks = () => [words($('entityTitle') || main().querySelector('h1')), main().querySelector(ROW + ' a[href^="/track/"]')?.getAttribute('href'), main().querySelector(CARD)?.getAttribute('aria-labelledby'), all(ROW, main()).length, all(CARD, main()).length].join('|');
const there = path => decodeURI(location.pathname).replace(/^\/intl-[a-z]+/, '') === decodeURI(path);
async function settle(before, some) { // until the page shows something new and stops changing. some: called as soon as there is something
  let was = '', since = Date.now(), first = true;
  const start = since;
  while (Date.now() - start < 8000) {
    await sleep(60);
    const is = looks(), t = Date.now();
    if (is !== was) { was = is; since = t; }
    if ((is === before && t - start < 2500) || !main().querySelector(ROW + ',' + CARD)) continue;
    if (t - since >= 240) return;
    if (first && t - since >= 60) { first = false; some?.(); }
  }
}
let line = Promise.resolve(); // there is one page, so one thing at a time
const alone = work => { const r = line.then(work); line = r.catch(() => { }); return r; };
async function visit(path, some) {
  if (there(path) && main().querySelector(ROW + ',' + CARD)) return;
  const before = looks();
  history.pushState({}, '', path);
  dispatchEvent(new PopStateEvent('popstate', { state: {} }));
  await settle(before, some);
}
const key = (title, artist) => title + '|' + artist;
function row(e, page) {
  const link = e.querySelector('a[href^="/track/"]'), title = words(link) || words(e.querySelector('[data-encore-id="text"][dir="auto"]'));
  if (!title) return null;
  const artist = all('a[href^="/artist/"]', e).map(words).filter((a, i, l) => l.indexOf(a) === i).join(', ');
  const time = all('*', e).findLast(x => !x.children.length && /^\d+:\d\d(:\d\d)?$/.test(x.textContent.trim()));
  return { title, sub: [artist, time?.textContent.trim()].filter(Boolean).join(' \u2022 '), key: key(title, artist), href: link?.getAttribute('href'), play: true, page, menu: true,
    at: +(e.closest('[aria-rowindex]')?.getAttribute('aria-rowindex') || 0) };
}
const KINDS = { playlist: 'Playlist', album: 'Album', artist: 'Artist', track: 'Song' };
function thing(id, title, sub, page) { // a card or a line of the library, from the address in its id
  const [, kind, code] = id.match(/spotify:(\w+):(\w+)/) || [];
  if (!KINDS[kind] || !title) return null;
  const it = { title, sub: sub || KINDS[kind], card: `spotify:${kind}:${code}`, page };
  return kind === 'track' ? { ...it, play: true } : { ...it, open: `/${kind}/${code}` };
}
function under(e) { // a card's second line, without the mark for explicit songs
  if (!e) return '';
  const c = e.cloneNode(true);
  for (const x of all('*', c)) if (!x.children.length && x.textContent.trim() === 'E') x.remove();
  return words(c);
}
function card(e, page) {
  const id = e.getAttribute('aria-labelledby').split(' ')[0], at = document.getElementById(id);
  return thing(id, words(at), under(document.getElementById(id.replace('card-title', 'card-subtitle'))), page);
}
function take(p, page) { // the songs, then the cards; each once
  const seen = new Set(p.items.map(i => i.at ? i.at + i.key : i.card || i.key));
  let n = 0;
  const add = i => { const k = i && (i.at ? i.at + i.key : i.card || i.key); if (i && !seen.has(k)) { seen.add(k); p.items.push(i); n++; } };
  for (const e of all(ROW, main())) add(row(e, page));
  for (const e of all(CARD, main())) add(card(e, page));
  return n;
}
function further(p, page) { // the page fills as it is scrolled
  p.parts = 40;
  let dry = 0, most = 3;
  p.more = () => alone(async () => {
    if (shown() !== p) return true;
    if (!there(page)) { await visit(page); most = 20; } // back again: first past what is already in the list
    all(ROW + ',' + CARD, main()).at(-1)?.scrollIntoView();
    await sleep(500);
    dry = take(p, page) ? 0 : dry + 1;
    return dry < most;
  });
}
const open = (p, page, long = true) => alone(async () => {
  const whole = () => /^\/(playlist|album|artist|collection)\b/.test(page) && $('play-button', $('action-bar-row') || main());
  const top = () => { if (whole() && !p.items[0]?.whole) p.items.unshift({ title: 'Play all', sub: '', play: true, page, whole: true }); };
  await visit(page, () => { take(p, page); top(); p.early?.(); });
  const title = words($('entityTitle')) || (/^\/artist\//.test(page) && words(main().querySelector('h1')));
  if (title) p.head = title;
  take(p, page);
  if (!p.items.length) return 'Nothing here';
  top();
  if (long) further(p, page);
});

// ---- playing ----
async function find(it) { // the row or card on the page, scrolled to if need be
  const get = () => it.card ? all(CARD, main()).find(e => e.getAttribute('aria-labelledby').includes(it.card)) : all(ROW, main()).find(e => { const r = row(e, it.page); return r && r.key === it.key && (!it.at || r.at === it.at); });
  let e = get();
  for (let i = 0; i < 60 && !e; i++) {
    const rows = all(ROW, main()), first = rows.length ? row(rows[0], '')?.at : 0;
    (it.at && it.at < first ? rows[0] : rows.at(-1))?.scrollIntoView();
    await sleep(250);
    e = get();
  }
  if (!e) throw new Error('not on the page any more');
  return e;
}
const needAccount = () => { if (!signedIn()) throw Object.assign(new Error('no account'), { plain: 'Sign in to play. A free account works' }); };
const start_ = it => alone(async () => {
  needAccount();
  await visit(it.page);
  if (!wanted) return; // paused while the page opened
  if (it.whole) return $('play-button', $('action-bar-row') || main()).click();
  const e = await find(it);
  if (!wanted) return;
  (it.card ? $('play-button', e) : e.querySelector('button')).click();
  kept.set('last', it.page);
});
function slide(input, part) { // a slider of the page, moved the way React notices
  if (!input) return;
  input.step = 'any'; // the page's own steps are a tenth
  const low = +input.min || 0, high = +input.max || 1;
  Object.getOwnPropertyDescriptor(HTMLInputElement.prototype, 'value').set.call(input, low + (high - low) * part);
  for (const n of ['input', 'change']) input.dispatchEvent(new Event(n, { bubbles: true }));
}
const volumeBar = () => $('volume-bar')?.querySelector('input[type="range"]');
const press = id => { const b = $(id); if (b && !b.disabled) b.click(); };
const widget = () => $('now-playing-widget');
const position = () => seconds($('playback-position')?.textContent);
const duration = () => { const t = $('playback-duration')?.textContent || ''; return t.trim().startsWith('-') ? position() + seconds(t) : seconds(t); };
let moved = 0, stood = -1;
function playing() {
  const s = navigator.mediaSession.playbackState, at = position();
  if (at !== stood) { stood = at; moved = Date.now(); }
  return !!widget() && (s && s !== 'none' ? s === 'playing' : at > 0 && Date.now() - moved < 2500);
}
const CHECK = { true: 1, mixed: 2 };

// ---- a song's menu: the page's own, without what makes no sense here ----
const NOT_HERE = /share|credits|report|desktop|remove|delete|exclude|embed|jam|canvas|sleep/i;
const entries = () => all('[role="menuitem"], [role="menuitemcheckbox"]').filter(e => words(e) && e.getAttribute('aria-disabled') !== 'true' && !NOT_HERE.test(words(e)));
const shut = () => document.dispatchEvent(new KeyboardEvent('keydown', { key: 'Escape', code: 'Escape', bubbles: true }));
async function menuOf(it) {
  return alone(async () => {
    await visit(it.page);
    shut();
    $('more-button', await find(it))?.click();
    await sleep(500);
    return entries().map(e => ({ title: words(e), href: e.getAttribute('href') || e.querySelector('a')?.getAttribute('href'), more: e.getAttribute('aria-haspopup') === 'true' || e.getAttribute('aria-haspopup') === 'menu' }));
  });
}
const choose = (it, name, inner) => alone(async () => { // opened again, because the page may have closed it
  await visit(it.page);
  shut();
  $('more-button', await find(it))?.click();
  await sleep(400);
  const e = entries().find(e => words(e) === name);
  if (!e) throw new Error('no such entry');
  if (inner === undefined) return e.click();
  const before = new Set(entries());
  e.dispatchEvent(new PointerEvent('pointerover', { bubbles: true }));
  e.dispatchEvent(new MouseEvent('mouseover', { bubbles: true }));
  e.click();
  await sleep(700);
  const under = entries().filter(x => !before.has(x));
  if (inner === null) return under.map(words);
  under.find(x => words(x) === inner)?.click();
});

service = {
  name: 'Spotify',
  async ready() {
    const loaded = () => $('login-button') || $('user-widget-link') || main().querySelector(ROW + ',' + CARD);
    for (let i = 0; i < 300 && !loaded(); i++) await sleep(100);
    if (!loaded()) throw new Error('the page looks different');
    let was = '', at = 0;
    setInterval(() => { // the sound comes from outside the page's elements, so no event tells
      const s = service.now(), is = [s.playing, s.id, s.dur, s.liked, s.shuffle, s.repeat, service.volume()].join('|'), t = Date.now();
      if (is !== was || (s.playing && t - at > 3000)) { was = is; at = t; report(); }
    }, 1000);
  },
  signedIn,
  why: e => e?.plain || '',
  now() {
    const w = widget(), meta = navigator.mediaSession.metadata;
    const title = w && (words($('context-item-link', w)) || meta?.title), artist = w && (all('a[href^="/artist/"]', w).map(words).filter((a, i, l) => l.indexOf(a) === i).join(', ') || meta?.artist);
    const ad = !!w && !!$('control-button-skip-forward')?.disabled && !w.querySelector('a[href^="/artist/"]');
    return { playing: playing(), ad, pos: position(), dur: duration(), id: title ? key(title, artist) : '', title, artist,
      art: meta?.artwork?.at(-1)?.src || $('cover-art-image', w || document.createElement('i'))?.src || '',
      liked: !!w?.querySelector('button[aria-checked="true"]'), shuffle: $('control-button-shuffle')?.getAttribute('aria-checked') === 'true',
      repeat: CHECK[$('control-button-repeat')?.getAttribute('aria-checked')] || 0, debug: 'session ' + navigator.mediaSession.playbackState };
  },
  isNow: i => i.now ?? (!!i.key && i.key === track),
  volume: () => { const v = volumeBar(); return v ? Math.round((v.value - (+v.min || 0)) / ((+v.max || 1) - (+v.min || 0)) * 100) : 0; },
  setVolume: v => slide(volumeBar(), v / 100),
  toggle: () => widget() ? press('control-button-playpause') : service.resume(),
  next: () => press('control-button-skip-forward'),
  prev: () => press('control-button-skip-back'),
  seekBy: s => slide($('playback-progressbar')?.querySelector('input[type="range"]'), Math.max(0, Math.min(1, (position() + s) / (duration() || 1)))),
  like() {
    if (!signedIn()) return told('Sign in to like songs');
    const b = widget()?.querySelector('button[aria-checked]');
    if (!b) return;
    if (b.getAttribute('aria-checked') === 'true') return told('Already in your library'); // pressing again would open a list
    b.click();
    told('Added to your liked songs');
  },
  shuffle: () => press('control-button-shuffle'),
  repeat: () => press('control-button-repeat'),
  pause: () => { if (playing()) press('control-button-playpause'); },
  async resume() {
    if (widget()) { if (!playing()) press('control-button-playpause'); return; }
    needAccount();
    // Nothing yet: where the last song came from, or the first thing on Home.
    await alone(async () => {
      const last = kept.get('last');
      await visit(last || '/');
      if (!wanted) return;
      const b = (last && last !== '/' && $('play-button', $('action-bar-row') || main())) || $('play-button', main());
      b?.click();
    });
  },
  home: p => open(p, '/'),
  async library(p) {
    p.items.push({ title: 'Liked songs', sub: 'Songs you gave a like', open: '/collection/tracks' });
    for (const e of all('[id^="listrow-title-spotify:"]')) { const i = thing(e.id, words(e), words(document.getElementById(e.id.replace('title', 'subtitle')))); if (i?.open) p.items.push(i); }
  },
  async queue() {
    if (!signedIn()) return [];
    const p = { items: [] };
    await open(p, '/queue', false);
    return p.items.filter(i => i.key);
  },
  async results(p, query, only) {
    const base = '/search/' + encodeURIComponent(query);
    const note = await open(p, only ? base + '/' + only : base, !!only);
    if (note) return 'No results';
    if (!only) for (const [k, name] of [['tracks', 'Songs'], ['albums', 'Albums'], ['artists', 'Artists'], ['playlists', 'Playlists']]) p.items.push({ title: name, sub: 'See only these', goes: () => push(SEARCH, name, q => service.results(q, query, k)) });
  },
  browse: (p, path) => open(p, path),
  start: start_,
  nowItem: async () => (await service.queue())[0],
  async offers(it) {
    return (await menuOf(it)).map(m => ({ title: m.title, goes: () => {
      if (m.href) { tabs[view].pop(); return push(view, '', p => open(p, m.href.replace(/^https:\/\/open\.spotify\.com/, ''))); }
      if (!m.more) return act(() => choose(it, m.title), 'Done');
      push(view, m.title, async p => { p.items = (await choose(it, m.title, null)).map(n => ({ title: n, goes: () => act(() => choose(it, m.title, n), 'Done', 2) })); return p.items.length ? '' : 'Nothing to choose from'; });
    } }));
  },
};
run();
