// Runs after core.js inside the official open.spotify.com page. Spotify's page has no
// player that a script could ask, so this reads what the page shows and presses its
// buttons. Lists are read page by page, the way a person would open them.
// Without an account Spotify lets you look and search, but plays nothing.
if (location.hostname !== 'open.spotify.com') return;
const $ = (id, from = document) => from.querySelector(`[data-testid="${id}"]`);
const all = (sel, from = document) => [...from.querySelectorAll(sel)];
const words = e => clean(e?.textContent, 150);
const main = () => document.querySelector('main') || document;
const ROW = '[data-testid="tracklist-row"]', CARD = '[data-encore-id="card"][aria-labelledby*="spotify:"]:not([data-video-preview-card])';
// Not the music videos on an artist's page: they have no play button, and Spotify keeps them from many accounts.
// Some accounts get search results as one list of songs, albums and the rest, built in another way.
const LINE = '[data-encore-id="listRow"]', ANY = [ROW, CARD, LINE].join();
// The page says itself whether somebody is signed in, in the settings it comes with. Its buttons are the second way to tell.
let anonymous;
const signedIn = () => {
  if (anonymous === undefined) { try { anonymous = JSON.parse(atob(document.getElementById('appServerConfig').textContent.trim())).isAnonymous; } catch { } }
  return typeof anonymous === 'boolean' ? !anonymous : !!$('user-widget-link');
};
const seconds = t => { const n = String(t || '').match(/\d+/g); return n ? n.reduce((s, v) => s * 60 + +v, 0) : 0; };

// ---- going to a page, and what is on it ----
const heading = () => words($('entityTitle') || main().querySelector('h1'));
const looks = () => [words($('entityTitle') || main().querySelector('h1')), main().querySelector(ROW + ' a[href*="/track/"]')?.getAttribute('href'), main().querySelector(CARD)?.getAttribute('aria-labelledby'), all(ROW, main()).length, all(CARD, main()).length, main().querySelector(LINE + ' [data-testid="title"] a')?.getAttribute('href'), all(LINE, main()).length].join('|');
const there = path => decodeURI(location.pathname).replace(/^\/intl-[a-z]+/, '') === decodeURI(path);
async function settle(before, some) { // until the page shows something new and stops changing. some: called as soon as there is something
  let was = '', since = Date.now(), first = true;
  const start = since;
  while (Date.now() - start < 8000) {
    await sleep(60);
    const is = looks(), t = Date.now();
    if (is !== was) { was = is; since = t; }
    if ((is === before && t - start < 2500) || !main().querySelector(ANY)) continue;
    if (t - since >= 240) return;
    if (first && t - since >= 60) { first = false; some?.(); }
  }
}
let line = Promise.resolve(); // there is one page, so one thing at a time
const alone = work => { const r = line.then(work); line = r.catch(() => { }); return r; };
const go = path => { history.pushState({}, '', path); dispatchEvent(new PopStateEvent('popstate', { state: {} })); };
async function visit(path, some) {
  if (there(path) && main().querySelector(ANY)) return;
  const before = looks();
  go(path);
  await settle(before, some);
}
const artists = e => all('a[href*="/artist/"]', e).map(words).filter((a, i, l) => l.indexOf(a) === i).join(', ');
const key = (title, artist) => title + '|' + artist;
const plain = a => a?.getAttribute('href').replace(/^\/intl-[a-z-]+/i, ''); // some languages have their own addresses
function row(e, page) {
  const link = e.querySelector('a[href*="/track/"]'), title = words(link) || words(e.querySelector('[data-encore-id="text"][dir="auto"]'));
  if (!title) return null;
  const artist = artists(e);
  const time = all('*', e).findLast(x => !x.children.length && /^\d+:\d\d(:\d\d)?$/.test(x.textContent.trim()));
  return { title, sub: [artist, time?.textContent.trim()].filter(Boolean).join(' \u2022 '), key: key(title, artist), href: plain(link), play: true, page, menu: true,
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
  return song(thing(id, words(at), under(document.getElementById(id.replace('card-title', 'card-subtitle'))), page), e);
}
function listed(e, page) { // the same for a line of the new search page
  const link = $('title', e)?.querySelector('a'), [, kind, code] = plain(link)?.match(/^\/(\w+)\/(\w+)/) || [];
  const sub = all('[data-encore-id="listRowSubtitle"] > span > span', e).map(words).filter(t => t && t !== 'E').join(' \u2022 ');
  return song(thing(`spotify:${kind}:${code}`, words(link), sub, page), e);
}
const song = (it, e) => it?.play ? { ...it, key: key(it.title, artists(e)), menu: !!$('more-button', e) } : it;
const read = (e, page) => (e.matches(ROW) ? row : e.matches(LINE) ? listed : card)(e, page);
const idOf = i => (i.href || i.card || '').match(/track[/:](\w+)/)?.[1]; // two songs can have the same title and artist
const as = i => i.at + '|' + (idOf(i) || i.card || i.key);
// The place counts too: a playlist can hold a song twice.
const same = (a, b) => !!b && (idOf(a) && idOf(b) ? idOf(a) === idOf(b) : a.card || b.card ? a.card === b.card : a.key === b.key) && (!a.at || a.at === b.at);
function take(p, page) { // the songs, then the cards; each once
  const seen = new Set(p.items.map(as));
  let n = 0;
  const add = i => { const k = i && as(i); if (i && !seen.has(k)) { seen.add(k); p.items.push(i); n++; } };
  for (const kind of [ROW, LINE, CARD]) for (const e of all(kind, main())) add(read(e, page));
  return n;
}
function further(p, page) { // the page fills as it is scrolled
  p.parts = 40;
  let dry = 0, most = 3;
  p.more = () => alone(async () => {
    if (shown() !== p) return true;
    if (!there(page)) { await visit(page); most = 20; } // back again: first past what is already in the list
    all(ANY, main()).at(-1)?.scrollIntoView();
    await sleep(500);
    dry = take(p, page) ? 0 : dry + 1;
    return dry < most;
  });
}
const open = (p, page, long = true) => alone(async () => {
  const whole = () => /^\/(playlist|album|artist|collection)\b/.test(page) && mainPlay();
  const top = () => { if (whole() && !p.items[0]?.whole) p.items.unshift({ title: 'Play all', sub: '', play: true, page, whole: true, head: heading() }); };
  await visit(page, () => { take(p, page); top(); p.early?.(); });
  const title = words($('entityTitle')) || (/^\/artist\//.test(page) && words(main().querySelector('h1')));
  if (title) p.head = title;
  take(p, page);
  if (!p.items.length) return 'Nothing here';
  top();
  if (p.items[0].whole) p.items[0].head = heading();
  if (long) further(p, page);
});

// ---- playing ----
async function find(it, still = () => true) { // the row or card on the page, scrolled to if need be
  const get = () => all(ANY, main()).find(e => same(it, read(e, it.page)));
  let e = get();
  for (let i = 0; i < 60 && !e && still(); i++) {
    const rows = all(ROW, main()), first = rows.length ? row(rows[0], '')?.at : 0;
    (it.at && it.at < first ? rows[0] : rows.at(-1))?.scrollIntoView();
    await sleep(250);
    e = get();
  }
  if (!e && still()) throw new Error('not on the page any more');
  return e;
}
const needAccount = () => { if (!signedIn()) throw Object.assign(new Error('no account'), { plain: 'Sign in to play. A free account works' }); };
const usable = b => !!b && !b.disabled && b.getAttribute('aria-disabled') !== 'true';
// The play button of a row or card: never the ones that open a menu or keep the song. Its place tells, because its name changes with the language.
const playOf = e => [e.querySelector('button[data-testid="play-button"]'), $('media', e)?.querySelector('button'),
  e.matches(ROW) && all('button', e).find(b => !b.dataset.testid && !b.hasAttribute('aria-checked') && !b.hasAttribute('aria-haspopup'))].find(usable) || null;
const bigPlay = (from = document) => $('action-bar-row', from)?.querySelector('button[data-testid="play-button"]');
const mainPlay = from => { const b = bigPlay(from); return usable(b) ? b : null; };
async function inPlace(it, still) { // the button on its row or card. Some come only when the mouse is there
  let e = await find(it, still);
  for (let i = 0; e && still(); i++) {
    const b = playOf(e);
    if (b || i === (e.matches(CARD) ? 2 : 6)) return b;
    if (!i) for (const n of ['pointerover', 'mouseover', 'mousemove']) e.dispatchEvent(new MouseEvent(n, { bubbles: true }));
    await sleep(100);
    e = all(ANY, main()).find(x => same(it, read(x, it.page)));
  }
}
async function onItsPage(it, still) { // a song's own page always has the button
  const page = it.href || (it.card || '').replace('spotify:', '/').replace(':', '/');
  if (!page) return;
  // The page before can stay a moment, and a heading can change ahead of the button. So: the right address, a song's page
  // that names this song, and in it a button that was not there before.
  const old = there(page) ? null : bigPlay();
  if (!there(page)) go(page);
  for (let i = 0, off = 0; i < 80 && off < 15 && still() && there(page); i++) {
    const own = $('track-page') || main(), b = bigPlay(own);
    if (words($('entityTitle', own) || own.querySelector('h1')) === it.title && b && b !== old) {
      if (usable(b)) return b;
      off++; // it has come, but this song cannot be played
    }
    await sleep(100);
  }
}
async function whole(it, still) { // the button of a playlist or album: only once its own heading is there
  for (let i = 0; i < 50 && still(); i++) { if (heading() === it.head && mainPlay()) return mainPlay(); await sleep(100); }
}
const start_ = it => {
  const still = latest();
  return alone(async () => {
    if (!still()) return;
    needAccount();
    await visit(it.page);
    if (!still()) return;
    let b = it.whole ? await whole(it, still) : await inPlace(it, still).catch(log), from = it.page;
    if (!b && !it.whole && still()) { log('no play button on ' + it.page.split('/')[1]); b = await onItsPage(it, still); from = location.pathname; }
    if (!still()) return;
    if (!b) throw Object.assign(new Error('nothing to press: ' + about()), { plain: 'Spotify can\'t play this one' });
    if (shows(b) !== true) b.click(); // it would pause what plays already
    // A search or Home would start with something else next time.
    kept.set('last', /^\/(search|$)/.test(from) ? it.href || it.card?.replace('spotify:', '/').replace(':', '/') || from : from);
    setTimeout(() => { if (still() && !playing()) log('pressed play, but nothing plays: ' + about()); }, 5000);
  });
};
function slide(input, part) { // a slider of the page, moved the way React notices
  if (!input) return;
  input.step = 'any'; // the page's own steps are a tenth
  const low = +input.min || 0, high = +input.max || 1;
  Object.getOwnPropertyDescriptor(HTMLInputElement.prototype, 'value').set.call(input, low + (high - low) * part);
  for (const n of ['input', 'change']) input.dispatchEvent(new Event(n, { bubbles: true }));
}
const volumeBar = () => $('volume-bar')?.querySelector('input[type="range"]');
const press = (id, locked) => { const b = $(id); if (usable(b)) { b.click(); setTimeout(report, 600); } else if (b && locked && widget()) told(locked); };
const widget = () => document.querySelector('[data-testid^="now-playing-widget"]'); // its name ends in a version
const position = () => seconds($('playback-position')?.textContent);
const duration = () => { const t = $('playback-duration')?.textContent || ''; return t.trim().startsWith('-') ? position() + seconds(t) : seconds(t); };
// A play button shows what a press would do, so its picture is the best answer: true for pause, false for play. The
// English name is only for when the pictures change one day; then come the browser's own media state and the running time.
const PLAY = /^m(3 1\.713|7\.05 3\.606)/i, PAUSE = /^m(2\.7 1a|5\.7 3a)/i;
function shows(b) {
  const d = b?.querySelector('path')?.getAttribute('d') || '', name = b?.getAttribute('aria-label') || '';
  return PAUSE.test(d) ? true : PLAY.test(d) ? false : /^pause\b/i.test(name) ? true : /^play\b/i.test(name) ? false : null;
}
const button = () => { const b = $('control-button-playpause'); return usable(b) ? b : null; };
let moved = 0, stood = -1, stopped = 0;
function playing() {
  const s = navigator.mediaSession.playbackState, at = position(), is = button() && shows(button());
  if (at !== stood) { moved = stood >= 0 ? Date.now() : 0; stood = at; }
  if (is !== null) return is;
  return (!!widget() || !!button()) && (s && s !== 'none' ? s === 'playing' : at > 0 && Date.now() - moved < 2500);
}
const about = () => [...new Set(all('[data-testid="now-playing-bar"] [data-testid]').map(e => e.dataset.testid + (e.disabled ? '(off)' : '')))].join(' ') + ', session ' + navigator.mediaSession.playbackState;
const likeButton = () => widget()?.querySelector('button[aria-checked]:not([role="switch"])'); // the switch next to it is "not for me"
const CHECK = { true: 1, mixed: 2 };
// Since December 2026 the shuffle button has no test id: it is the one before "back", and only its color tells whether it is on.
// (A podcast has its speed there, which does have one.)
function shuffleButton() {
  const old = $('control-button-shuffle'), back = $('control-button-skip-back');
  const first = back?.closest('[data-testid="general-controls"], [data-testid="player-controls"]')?.querySelector('button');
  return old || (first && first !== back && !first.dataset.testid ? first : null);
}
const shuffled = (b = shuffleButton()) => !!b && (b.hasAttribute('aria-checked') ? b.getAttribute('aria-checked') === 'true' : /bright-accent/i.test(b.className));
async function shuffle() {
  const until = async (n, ok) => { for (let i = 0; i < n && !ok(); i++) await sleep(100); return ok(); };
  if (!widget()) return told('Play a song first');
  if (!await until(10, () => usable(shuffleButton()))) { // off for a moment while a song loads
    if (shuffleButton()) return told('Spotify has shuffle locked right now');
    throw Object.assign(new Error('no shuffle button: ' + about()), { plain: 'Shuffle was not found' });
  }
  const on = !shuffled(), choices = () => all('[role="menuitemradio"]');
  for (let i = 0; i < 3 && shuffled() !== on; i++) { // from shuffle to off may lead past Smart Shuffle
    const was = shuffleButton().outerHTML;
    if (!usable(shuffleButton())) break;
    shuffleButton().click();
    if (!await until(20, () => choices().length || shuffleButton()?.outerHTML !== was)) break; // never a second press on top of a slow first one
    // Premium may get a small menu: shuffle, Smart Shuffle. Pressing the one that is on turns it off.
    const pick = on ? choices()[0] : choices().find(e => e.getAttribute('aria-checked') === 'true');
    if (pick) { pick.click(); await until(10, () => shuffled() === on); }
    if (choices().length) shut();
  }
  if (shuffled() !== on) told('Spotify did not change shuffle');
}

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

// A saved-song button can open a list of playlists, not just Liked Songs. Names and artwork
// can be copied by a playlist. Only an explicit collection identity on a checked entry in
// the button's own newly opened popup is safe. Unknown page layouts are left alone.
let unliking = false;
async function unlike(b) {
  if (unliking) return;
  const failed = () => told('Spotify did not take it out');
  const song = () => $('context-item-link', widget() || document)?.getAttribute('href')?.replace(/^\/intl-[a-z-]+/i, '');
  const id = song(), name = service.now().id, ask = asks;
  const still = () => !!name && song() === id && service.now().id === name && asks === ask && likeButton() === b;
  const popupId = b.getAttribute('aria-controls');
  const popup = () => popupId && document.getElementById(popupId);
  // Do not press a checked button that might directly remove from some other collection.
  if (!id || !/^\/track\/\w+$/.test(id) || !popupId || !/^(true|menu|dialog)$/.test(b.getAttribute('aria-haspopup')) || popup() || !usable(b)) return failed();
  const entries = p => all('[role="menuitemcheckbox"], [role="checkbox"], input[type="checkbox"]', p).filter(e =>
    e.getAttribute('data-uri') === 'spotify:collection:tracks');
  unliking = true;
  try {
    b.click();
    for (let i = 0; i < 20 && still() && !popup(); i++) await sleep(100);
    const p = popup();
    if (!still() || b.getAttribute('aria-checked') !== 'true' || !p || all('[id]').filter(e => e.id === popupId).length !== 1 ||
        !p.matches('[role="menu"], [role="dialog"]') || p.closest('[hidden], [aria-hidden="true"]')) return failed();
    const rows = entries(p), e = rows.length === 1 && rows[0];
    if (!e || !usable(e) || e.closest('[role="menu"], [role="dialog"]') !== p || e.querySelector('[role="menuitemcheckbox"], [role="checkbox"], input[type="checkbox"]') ||
        e.closest('[hidden], [aria-hidden="true"], [aria-disabled="true"]') ||
        (e.matches('input[type="checkbox"]') ? !e.checked : e.getAttribute('aria-checked') !== 'true')) {
      shut(); return failed();
    }
    e.click();
    // Never submit a generic confirmation button: it may commit other playlist changes.
    for (let i = 0; i < 20 && still() && b.getAttribute('aria-checked') === 'true' && popup() === p; i++) await sleep(100);
    const removed = still() && b.getAttribute('aria-checked') === 'false';
    if (still() && popup() === p) shut();
    if (still()) told(removed ? 'No longer in your liked songs' : 'Spotify did not take it out');
  } finally { unliking = false; }
}

service = {
  name: 'Spotify',
  async ready() {
    const loaded = () => $('login-button') || $('user-widget-link') || main().querySelector(ANY);
    for (let i = 0; i < 300 && !loaded(); i++) await sleep(100);
    if (!loaded()) throw new Error('the page looks different');
    let was = '', at = 0;
    setInterval(() => { // the sound comes from outside the page's elements, so no event tells
      const s = service.now(), is = [s.playing, s.id, s.dur, s.liked, s.shuffle, s.repeat, service.volume()].join('|'), t = Date.now();
      if (s.playing && !wanted && t - stopped < 10000) press('control-button-playpause'); // its sound came after the pause
      if (s.playing && s.dur > 0 && s.dur - s.pos < 2) soon(); // the next one comes
      if (is !== was || (s.playing && t - at > 3000)) { was = is; at = t; report(); }
    }, 1000);
  },
  signedIn,
  why: e => e?.plain || '',
  now() {
    const w = widget(), meta = navigator.mediaSession.metadata;
    const title = w && (words($('context-item-link', w)) || meta?.title), artist = w && (artists(w) || meta?.artist);
    const said = $('now-playing-bar')?.dataset.testadtype; // the page says itself whether this is an advert
    const ad = !!w && (said ? said === 'ad-type-ad' : !!$('control-button-skip-forward')?.disabled && !artists(w));
    return { playing: playing(), ad, pos: position(), dur: duration(), id: title ? key(title, artist) : '', title, artist,
      art: meta?.artwork?.at(-1)?.src || w?.querySelector('img')?.src || '',
      liked: likeButton()?.getAttribute('aria-checked') === 'true', shuffle: shuffled(),
      repeat: CHECK[$('control-button-repeat')?.getAttribute('aria-checked')] || 0, debug: 'session ' + navigator.mediaSession.playbackState };
  },
  isNow: i => i.now ?? (!!i.key && i.key === track),
  volume: () => { const v = volumeBar(); return v ? Math.round((v.value - (+v.min || 0)) / ((+v.max || 1) - (+v.min || 0)) * 100) : null; },
  setVolume: v => slide(volumeBar(), v / 100),
  toggle: () => { if (!playing()) return commands.resume(); stop(); return service.pause(); },
  next: () => press('control-button-skip-forward', 'Spotify allows no skip right now'),
  prev: () => press('control-button-skip-back'),
  seekBy: s => slide($('playback-progressbar')?.querySelector('input[type="range"]'), Math.max(0, Math.min(1, (position() + s) / (duration() || 1)))),
  like() {
    if (!signedIn()) return told('Sign in to like songs');
    const b = likeButton();
    if (!usable(b) || unliking) return;
    if (b.getAttribute('aria-checked') === 'true') return unlike(b);
    if (b.getAttribute('aria-checked') !== 'false') return told('Spotify did not change your likes');
    b.click();
    told('Added to your liked songs');
  },
  shuffle,
  repeat: () => press('control-button-repeat', 'Spotify has repeat locked right now'),
  pause: () => { stopped = Date.now(); if (playing()) press('control-button-playpause'); },
  async resume() {
    const still = latest();
    for (let i = 0; i < 15 && still() && widget() && !button(); i++) await sleep(100); // off for a moment while a song loads
    if (!still()) return;
    if (button()) { if (!playing()) press('control-button-playpause'); return; }
    needAccount();
    // Nothing yet: where the last song came from, or the first thing on Home.
    await alone(async () => {
      const last = kept.get('last');
      await visit(last || '/');
      if (!still()) return;
      const b = mainPlay() || all('button[data-testid="play-button"]', main()).find(usable);
      if (!b) throw Object.assign(new Error('nothing to resume: ' + about()), { plain: 'Pick a song to play' });
      if (shows(b) !== true) b.click();
    });
  },
  home: p => open(p, '/'),
  async library(p) {
    p.items.push({ title: 'Liked songs', sub: 'Songs you gave a like', open: '/collection/tracks' });
    for (const e of all('[id^="listrow-title-spotify:"]')) if (!main().contains(e)) { const i = thing(e.id, words(e), words(document.getElementById(e.id.replace('title', 'subtitle')))); if (i?.open) p.items.push(i); }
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
