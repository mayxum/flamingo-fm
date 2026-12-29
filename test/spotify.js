// Runs web/core.js and web/spotify.js in Node against a small copy of how Spotify's page is built.
//   npm ci --prefix test && node test/spotify.js
const fs = require('fs'), path = require('path'), { JSDOM } = require('jsdom');
const FS = '\x1f', RS = '\x1e';
let bad = 0;
const want = (ok, what) => { console.log(ok ? 'ok   ' : 'FAIL ', what); bad += !ok; };
const wait = ms => new Promise(r => setTimeout(r, ms));
const code = '(() => {' + ['core', 'spotify'].map(f => fs.readFileSync(path.join(__dirname, '../web', f + '.js'), 'utf8')).join('\n') + '})();';

// A page: signed in or not, with songs and cards per address. slow: how long an address takes.
// old: the player bar as it was before December 2026, without the pictures on its button.
async function open({ signed, config = true, slow = 150, store = {}, old = false, late = 0 }) { // late: how long the sound takes after a press
  const PLAY = 'M3 1.713a.7.7 0 0 1 1.05-.607z', PAUSE = 'M2.7 1a.7.7 0 0 0-.7.7z';
  const row = (n, i) => `<div role="row" aria-rowindex="${i + 2}"><div data-testid="tracklist-row"><button aria-label="Play">p</button><a href="/track/${n}">Song ${n}</a><a href="/artist/x">Artist</a><button data-testid="more-button">m</button><div>3:21</div></div></div>`;
  const card = (kind, id) => `<div data-encore-id="card" aria-labelledby="card-title-spotify:${kind}:${id}-0"><p id="card-title-spotify:${kind}:${id}-0">The ${kind} ${id}</p><div id="card-subtitle-spotify:${kind}:${id}-0"><span>E</span><span>Someone</span></div><button data-testid="play-button">p</button></div>`;
  // A song card without a play button, and the lines of the new search page.
  const bare = id => `<div data-encore-id="card" aria-labelledby="card-title-spotify:track:${id}-0"><p id="card-title-spotify:track:${id}-0">Song ${id}</p><div id="card-subtitle-spotify:track:${id}-0"><a href="/artist/x">Artist</a></div></div>`;
  const line = (kind, id, n, top) => `<div role="row" aria-rowindex="${n}"><div data-encore-id="listRow" aria-labelledby="listrow-title-${top ? `spotify:${kind}:${id}` : ':r' + n + ':'}">
    <div data-testid="media">${top ? '' : `<button aria-label="Play">p</button>`}</div><div data-testid="title"><a href="/${kind}/${id}"><p data-encore-id="listRowTitle">${kind === 'track' ? 'Song' : 'The ' + kind} ${id}</p></a></div>
    <p data-encore-id="listRowSubtitle"><span><span>E</span><span>${kind}</span><span><a href="/artist/x">Artist</a></span><span></span></span></p>
    <div data-testid="trailing"><button data-testid="more-button" aria-haspopup="menu">m</button><button aria-checked="false">add</button>${top ? '<div data-testid="play-button"><div><button data-testid="play-button">p</button></div></div>' : ''}</div></div></div>`;
  const pages = {
    '/': () => card('playlist', 'p1') + card('album', 'a1'),
    '/playlist/p1': () => '<h1 data-testid="entityTitle">My list</h1><div data-testid="action-bar-row"><button data-testid="play-button" id="whole">p</button></div>' + ['a', 'b', 'c'].map(row).join(''),
    '/collection/tracks': () => '<h1 data-testid="entityTitle">Liked songs</h1>' + row('z', 0),
    '/queue': () => ['q1', 'q2'].map(row).join(''),
    '/search/first': () => row('one', 0), '/search/second': () => row('two', 0), '/search/nothing': () => '<p>No results</p>',
    '/search/list': () => line('track', 't1', 1, true) + card('playlist', 'p1') + line('track', 't2', 2) + line('show', 's1', 3) + line('album', 'a1', 4),
    '/search/bare': () => bare('b1'),
    '/search/german': () => `<div role="row" aria-rowindex="2"><div data-testid="tracklist-row"><button aria-label="Zu Lieblingssongs" aria-checked="false">+</button><button aria-label="Song g1 von Artist abspielen">p</button><a href="/intl-de/track/g1">Song g1</a><a href="/intl-de/artist/x">Artist</a></div></div>`,
    '/search/hover': () => `<div role="row" aria-rowindex="2"><div data-testid="tracklist-row" class="hover"><a href="/track/h1">Song h1</a><a href="/artist/x">Artist</a></div></div>`,
    '/search/none': () => bare('n1') + bare('v1').replace('<div ', '<div data-video-preview-card="true" '),
    // Two songs that share title and artist, in a list without numbers, and the same as cards.
    '/search/twins': () => ['w1', 'w2'].map(id => row(id, 0).replace('aria-rowindex="2"', '').replace('Song ' + id, 'Song w')).join(''),
    '/search/twincards': () => ['w3', 'w4'].map(id => bare(id).replace('>Song ' + id, '>Song w').replace('</div></div>', '</div><button data-testid="play-button" id="' + id + '">p</button></div>')).join(''),
    '/playlist/p2': () => '<h1 data-testid="entityTitle">Mixed</h1><div data-testid="action-bar-row"><button data-testid="play-button" id="whole">p</button></div>' + bare('c9'),
    '/track/c9': () => '<section data-testid="track-page"><h1 data-testid="entityTitle">Song c9</h1><div data-testid="action-bar-row"><button data-testid="play-button" id="own">p</button></div></section>',
    '/track/n1': () => '<h1 data-testid="entityTitle">Song n1</h1><div data-testid="action-bar-row"><button data-testid="play-button" aria-disabled="true">p</button></div>',
    '/track/b1': () => '<h1 data-testid="entityTitle">Song b1</h1><div data-testid="action-bar-row"><button data-testid="play-button" id="own">p</button></div>' + card('album', 'a1'),
  };
  const settings = Buffer.from(JSON.stringify({ isAnonymous: !signed })).toString('base64');
  const words1 = d => d.querySelector('main h1').textContent;
  const dom = new JSDOM(`<!DOCTYPE html><body>${config ? `<script id="appServerConfig" type="text/plain">${settings}</script>` : ''}
    <header>${signed ? (config ? '' : '<button data-testid="user-widget-link">Me</button>') : '<button data-testid="login-button">Log in</button>'}</header>
    <nav>${signed ? '<p id="listrow-title-spotify:playlist:p1">My list</p><p id="listrow-subtitle-spotify:playlist:p1">Playlist</p>' : ''}</nav>
    <main></main>
    <aside data-testid="now-playing-bar" data-testadtype="ad-type-none"><div id="bar"></div>
    <div data-testid="volume-bar"><input type="range" min="0" max="1" step="0.1" value="0.5"></div>
    <div data-testid="player-controls"><div data-testid="general-controls">${old ? '<button data-testid="control-button-shuffle" aria-checked="false"></button>' : '<button id="mix" class="encore-internal-color-text-subdued" aria-label="Zufall"></button>'}<button data-testid="control-button-skip-back"></button>
    <button data-testid="control-button-skip-forward"></button><button data-testid="control-button-repeat" aria-checked="false"></button></div></div>
    <button data-testid="control-button-playpause" disabled>${old ? '' : `<svg><path d="${PAUSE}"></path></svg>`}</button>
    <div data-testid="playback-position">0:10</div><div data-testid="playback-duration">3:20</div>
    <div data-testid="playback-progressbar"><input type="range" min="0" max="200000" value="10000"></div></aside></body>`, { url: 'https://open.spotify.com/', runScripts: 'outside-only', pretendToBeVisual: true });
  const w = dom.window, d = w.document, out = [], clicks = [], media = { playbackState: 'none', metadata: null };
  let hear, turn = 0;
  Object.defineProperty(w.navigator, 'mediaSession', { value: media });
  w.Element.prototype.scrollIntoView = () => { };
  w.OffscreenCanvas = class { }; w.fetch = async () => { throw new Error('no pictures here'); };
  w.chrome = { webview: { postMessage: m => out.push(m.split(FS)), addEventListener: (_, f) => hear = f } };
  for (const k in store) w.localStorage.setItem('flamingo-' + k, store[k]);
  const render = () => {
    if (w.closed || !w.location) return;
    if (w.steps && w.location.pathname === '/track/c9') { // the heading changes first, twice, while the page before keeps its button
      const h = d.querySelector('main h1'), show = pages['/track/c9'];
      h.textContent = 'Loading'; setTimeout(() => h.textContent = 'Song c9', 300); setTimeout(() => { d.querySelector('main').innerHTML = show(); }, 900);
      return;
    }
    d.querySelector('main').innerHTML = (pages[w.location.pathname] || (() => ''))(); };
  w.addEventListener('popstate', () => { const mine = ++turn; setTimeout(() => { if (mine === turn) render(); }, slow); }); // what was there stays until the new page has come
  const big = d.querySelector('[data-testid="control-button-playpause"]');
  const plays = on => { if (old) media.playbackState = on ? 'playing' : 'paused'; else big.querySelector('path').setAttribute('d', on ? PAUSE : PLAY); w.playing = on; big.disabled = false; };
  const load = name => {
    d.getElementById('bar').innerHTML = `<div data-testid="now-playing-widget${old ? '' : '-v2'}"><a data-testid="context-item-link" href="/track/${name.replace(/\W/g, '')}">${name}</a><a href="/artist/x">Artist</a><button role="switch" aria-checked="false">ban</button><button aria-checked="false" aria-haspopup="menu" aria-controls="menu">like</button></div>`;
    plays(true);
  };
  d.addEventListener('click', e => {
    const b = e.target.closest('button'), r = b?.closest('[data-testid="tracklist-row"], [data-encore-id="listRow"]'), name = r?.querySelector('a').textContent;
    if (r) w.pressed = r.querySelector('a').getAttribute('href');
    clicks.push(name ? (b.dataset.testid || 'play') + ' ' + name : b?.id || b?.dataset.testid || e.target.textContent);
    if (name && !b.hasAttribute('aria-checked') && (!b.dataset.testid || b.dataset.testid === 'play-button')) setTimeout(load, late, name);
    if (b?.id === 'own') setTimeout(load, late, words1(d));
    if (b?.dataset.testid === 'more-button') setTimeout(() => d.body.insertAdjacentHTML('beforeend', '<div id="menu">' + ['Add to queue', 'Go to artist', 'Share', 'Report'].map(t => `<button role="menuitem">${t}</button>`).join('') + '</div>'), 50);
    if (b?.dataset.testid === 'control-button-playpause') plays(!w.playing);
    // Like: a saved song opens the list of playlists it is in. A playlist can copy the Liked Songs picture.
    const heart = d.querySelector('#bar button[aria-checked]:not([role])'), line = e.target.closest('[role="menuitemcheckbox"]');
    if (b && b === heart) {
      if (b.getAttribute('aria-checked') !== 'true') b.setAttribute('aria-checked', 'true');
      else {
        const rows = w.unlikeRows ?? '<div role="menuitemcheckbox" data-uri="spotify:playlist:p1" aria-checked="true">My list</div>' +
          `<div role="menuitemcheckbox" ${w.noPicture ? '' : 'data-uri="spotify:collection:tracks"'} aria-checked="true">${w.noPicture ? '' : '<img src="https://x/liked-songs-64.png">'}Kept</div>`;
        const show = () => d.body.insertAdjacentHTML('beforeend', '<div id="menu" role="menu">' + rows + '</div>');
        if (w.unlikeDelay) setTimeout(show, w.unlikeDelay); else show();
      }
    }
    if (line) { line.setAttribute('aria-checked', 'false'); if (line.textContent === 'Kept' && !w.unlikeStaged) heart.setAttribute('aria-checked', 'false'); }
    if (b?.dataset.testid === 'control-button-shuffle') b.setAttribute('aria-checked', b.getAttribute('aria-checked') !== 'true');
    // Shuffle: 0 off, 1 on, 2 smart. Its colour is all it shows. With a menu, choosing what is on turns it off.
    const mix = n => { w.mixed = n; const m = d.getElementById('mix'); m.className = 'encore-internal-color-text-' + (n ? 'bright-accent' : 'subdued'); m.setAttribute('aria-label', 'Zufall ' + n); };
    if (b?.id === 'mix' && b.getAttribute('aria-disabled') !== 'true') {
      if (w.menuForMix) d.body.insertAdjacentHTML('beforeend', '<div id="menu">' + [1, 2].map(n => `<button role="menuitemradio" id="mix${n}" aria-checked="${w.mixed === n}">m</button>`).join('') + '</div>');
      else setTimeout(mix, 100, ((w.mixed || 0) + 1) % (w.smart ? 3 : 2));
    }
    if (/^mix[12]$/.test(b?.id)) { d.getElementById('menu').remove(); mix(w.mixed === +b.id[3] ? 0 : +b.id[3]); }
  });
  d.addEventListener('mouseover', e => { if (e.target.className === 'hover' && !e.target.querySelector('button')) setTimeout(() => e.target.insertAdjacentHTML('afterbegin', '<button>p</button>'), 150); });
  d.addEventListener('keydown', e => { if (e.key === 'Escape') d.getElementById('menu')?.remove(); });
  setTimeout(render, 50);
  w.eval(code);
  const tell = async (ms, ...m) => { out.length = 0; hear({ data: m.join(FS) }); await wait(ms); };
  const page = () => { const l = out.filter(m => m[0] === 'list').at(-1); return l && { busy: l[3], depth: l[4], head: l[6], note: l[7], items: l.slice(8).map(i => i.split(RS)) }; };
  return { w, d, out, clicks, media, tell, page, names: () => page()?.items.map(i => i[0]).join(), said: () => out.filter(m => m[0] === 'told').map(m => m[1]).join(), state: () => out.filter(m => m[0] === 'state').at(-1), close: () => w.close() };
}

const hear2 = (p, ...m) => p.tell(0, ...m); // without waiting for what it does
const parts = {
  async out() {
    const p = await open({ signed: false });
    await wait(500);
    want(p.out.some(m => m[0] === 'ready' && m[1] === '0'), 'signed out: ready, and says so');
    await p.tell(700, 'view', 0);
    want(p.names() === 'The playlist p1,The album a1' && p.page().items[0][1] === 'Someone' && p.page().items[0][2] === '2', 'home can be looked at');
    await p.tell(700, 'view', 1);
    want(p.page().note === 'Sign in to see your library', 'the library asks for an account');
    await p.tell(900, 'search', '', 'first');
    want(p.page().items[0][0] === 'Song one' && p.names().endsWith('Songs,Albums,Artists,Playlists'), 'search');
    p.clicks.length = 0;
    await p.tell(700, 'play', 0);
    want(p.said() === 'Sign in to play. A free account works' && !p.clicks.length, 'playing asks for an account and presses nothing');
    p.close();
  },
  async stale() {
    const p = await open({ signed: false, slow: 700 });
    await wait(500);
    await p.tell(1600, 'search', '', 'first');
    await p.tell(1600, 'search', '', 'second');
    want(!p.out.some(m => m[0] === 'list' && m.join().includes('Song one')) && p.page().items[0][0] === 'Song two', 'a second search never shows the first one\'s songs');
    await p.tell(400, 'view', 0);
    want(!p.out.some(m => m[0] === 'list' && m.join().includes('Song two')), 'nor does Home');
    p.close();
  },
  async signed() {
    const p = await open({ signed: true, store: { volume: '30' } });
    await wait(500);
    want(p.out.some(m => m[0] === 'ready' && m[1] === '1'), 'signed in: known from the page\'s own settings, without its account button');
    const bar = p.d.querySelector('[data-testid="volume-bar"] input');
    want(Math.abs(bar.value - 0.3) < 0.001, 'last time\'s volume is back');
    await p.tell(700, 'view', 1);
    want(p.names() === 'Liked songs,My list', 'library');
    await p.tell(1800, 'play', 1);
    want(p.page().head === 'My list' && p.page().depth === '1' && p.names() === 'Play all,Song a,Song b,Song c' && p.page().items[1][1] === 'Artist \u2022 3:21', 'a playlist opens');
    p.clicks.length = 0;
    await p.tell(1500, 'play', 2);
    for (let i = 0; i < 40 && p.page()?.items[2]?.[2] !== '5'; i++) await wait(100);
    want(p.clicks.join() === 'play Song b' && p.state()?.[1] === '1' && p.state()[9] === 'Song b' && p.state()[7] === '1', 'its second song plays');
    want(p.page()?.items[2][2] === '5', 'and is marked');
    await p.tell(400, 'pause');
    await wait(400);
    want(p.w.playing === false && p.state()?.[1] === '0', 'pause, and the panel knows');
    await p.tell(400, 'pause');
    want(p.w.playing === false, 'pause again does not start it');
    await p.tell(400, 'resume');
    await wait(400);
    want(p.w.playing === true && p.state()?.[1] === '1', 'resume, and the panel knows');
    p.clicks.length = 0;
    await p.tell(800, 'toggle');
    want(p.w.playing === false && p.state()?.[1] === '0' && p.clicks.join() === 'control-button-playpause', 'the play button pauses');
    await p.tell(800, 'toggle');
    want(p.w.playing === true && p.state()?.[1] === '1', 'and plays');
    await p.tell(300, 'pause'); await p.tell(200, 'next'); p.d.querySelector('[data-testid="control-button-playpause"]').click();
    await wait(1400);
    want(p.w.playing === true, 'a skip after a pause plays, and is not stopped again');
    p.d.querySelector('[data-testid="now-playing-bar"]').dataset.testadtype = 'ad-type-ad';
    await p.tell(1300, 'volume', 30);
    want(p.state()?.[2] === '1', 'an advert is known');
    p.d.querySelector('[data-testid="now-playing-bar"]').dataset.testadtype = 'ad-type-none';
    // No event tells of a new song here, and the look once a second would be late.
    const titled = n => p.out.some(m => m[0] === 'state' && m[9] === n), name = n => { p.d.querySelector('[data-testid="context-item-link"]').textContent = n; };
    await p.tell(150, 'next'); name('Skipped to'); await wait(250);
    want(titled('Skipped to'), 'a skip: the next song is known at once');
    await wait(4500); p.d.querySelector('[data-testid="playback-position"]').textContent = '3:19'; await wait(1100); // the last second
    p.out.length = 0; name('Came by itself'); await wait(250);
    want(titled('Came by itself'), 'and one that comes by itself');
    p.d.querySelector('[data-testid="playback-position"]').textContent = '0:10';
    p.clicks.length = 0;
    await p.tell(200, 'next'); await p.tell(200, 'prev'); await p.tell(700, 'shuffle'); await p.tell(200, 'repeat');
    want(p.clicks.join() === 'control-button-skip-forward,control-button-skip-back,mix,control-button-repeat', 'next, back, shuffle, repeat');
    await p.tell(300, 'volume', 60); await p.tell(300, 'duck', 1);
    want(Math.abs(bar.value - 0.24) < 0.001 && p.w.localStorage.getItem('flamingo-volume') === '60', 'quieter for speech');
    await p.tell(300, 'duck', 0);
    want(Math.abs(bar.value - 0.6) < 0.001, 'and back');
    p.clicks.length = 0;
    await p.tell(300, 'like');
    want(p.clicks.join() === 'like' && p.said() === 'Added to your liked songs', 'like');
    p.clicks.length = 0; p.w.noPicture = true;
    await p.tell(3000, 'like');
    want(p.clicks.join() === 'like' && p.said() === 'Spotify did not take it out', 'a list whose lines cannot be told apart: no playlist is touched');
    p.d.getElementById('menu')?.remove(); p.clicks.length = 0; p.w.noPicture = false;
    await p.tell(1500, 'like');
    want(p.clicks.join() === 'like,Kept' && p.said() === 'No longer in your liked songs' && !p.d.getElementById('menu'), 'and taken back, only from the liked songs');
    await p.tell(1500, 'menu', 1);
    want(p.names() === 'Add to queue,Go to artist' && p.page().depth === '2', 'a song\'s menu, without what makes no sense here');
    p.clicks.length = 0;
    await p.tell(1500, 'play', 0);
    want(p.clicks.at(-1) === 'Add to queue' && p.said() === 'Done' && p.page().depth === '1', 'added to the queue, and back at the list');
    await p.tell(1200, 'view', 2);
    want(p.names() === 'Song q1,Song q2', 'queue');
    p.close();
  },
  async lateVolume() {
    const p = await open({ signed: true, store: { volume: '30' } });
    const bar = p.d.querySelector('[data-testid="volume-bar"]'), parent = bar.parentNode;
    bar.remove();
    await wait(500);
    await p.tell(400, 'volume', 55);
    want(p.state()?.[5] === '-1' && p.w.localStorage.getItem('flamingo-volume') === '30', 'unknown volume cannot overwrite the saved one');
    await p.tell(900, 'search', '', 'first'); await p.tell(1200, 'play', 0);
    parent.append(bar); await wait(1500);
    want(Math.abs(bar.querySelector('input').value - 0.3) < 0.001, 'the saved volume is restored when the control arrives after playback');
    p.close();
  },
  async unlikeSafety() {
    const p = await open({ signed: true });
    await wait(500);
    await p.tell(900, 'search', '', 'first'); await p.tell(1200, 'play', 0); await p.tell(300, 'like');
    const heart = p.d.querySelector('#bar button[aria-checked]:not([role])');
    const row = (identity, checked = 'true', name = 'Kept') => `<div role="menuitemcheckbox" ${identity ? `data-uri="${identity}"` : ''} ${checked ? `aria-checked="${checked}"` : ''}><img src="https://misc.scdn.co/liked-songs/liked-songs-64.png">${name}</div>`;
    const collection = 'spotify:collection:tracks';
    for (const [rows, what] of [
      [row('spotify:playlist:copy', 'true', 'Liked Songs'), 'a playlist with the same name and picture'],
      [row(collection) + row(collection), 'two possible Liked Songs entries'],
      [row(collection, ''), 'no explicit checked state'],
      [row(collection, 'false'), 'Liked Songs already unchecked'],
      [row(collection).replace('role=', 'aria-disabled="true" role='), 'a disabled entry'],
      [row(collection).replace('</div>', row('spotify:playlist:copy') + '</div>'), 'a nested playlist checkbox'],
    ]) {
      p.w.unlikeRows = rows; p.clicks.length = 0;
      await p.tell(400, 'like');
      want(p.clicks.join() === 'like' && heart.getAttribute('aria-checked') === 'true' && p.said() === 'Spotify did not take it out', what + ': no row is pressed');
    }
    p.d.body.insertAdjacentHTML('beforeend', '<div id="menu" role="menu">' + row(collection) + '</div>');
    p.clicks.length = 0; await p.tell(400, 'like');
    want(!p.clicks.length && p.said() === 'Spotify did not take it out', 'an existing popup is not used or opened again');
    p.d.getElementById('menu').remove();
    heart.removeAttribute('aria-haspopup'); p.clicks.length = 0; await p.tell(400, 'like');
    want(!p.clicks.length, 'a checked button with unknown behaviour is not pressed');
    heart.setAttribute('aria-haspopup', 'menu');
    p.w.unlikeRows = row(collection) + '<button data-encore-id="buttonPrimary">Done</button>';
    p.w.unlikeStaged = true; p.clicks.length = 0;
    await p.tell(2600, 'like');
    want(p.clicks.join() === 'like,Kept' && p.said() === 'Spotify did not take it out', 'a generic confirmation is never pressed');
    p.w.unlikeStaged = false; p.w.unlikeDelay = 200; p.clicks.length = 0;
    await p.tell(50, 'like');
    // A different recording can have the same title and artist.
    p.d.querySelector('[data-testid="context-item-link"]').setAttribute('href', '/track/other');
    await wait(500);
    want(p.clicks.join() === 'like' && heart.getAttribute('aria-checked') === 'true', 'a changed track ID cancels the removal');
    p.close();
  },
  async rightSong() {
    const p = await open({ signed: true });
    await wait(500);
    await p.tell(1200, 'search', '', 'twins');
    want(p.names().startsWith('Song w,Song w'), 'two songs with the same title and artist are both listed');
    await p.tell(1200, 'play', 1);
    want(p.w.pressed === '/track/w2', 'the second one plays the second one');
    await p.tell(1200, 'play', 0);
    want(p.w.pressed === '/track/w1', 'and the first one the first');
    await p.tell(1200, 'search', '', 'twincards'); p.clicks.length = 0;
    await p.tell(1200, 'play', 1);
    want(p.clicks.join() === 'w4', 'cards too');
    p.close();
    const q = await open({ signed: true, store: { searches: '[]' } });
    await wait(500);
    q.d.querySelector('nav').innerHTML = '<p id="listrow-title-spotify:playlist:p2">Mixed</p>';
    await q.tell(700, 'view', 1); await q.tell(1800, 'play', 1);
    q.w.steps = true; q.clicks.length = 0;
    const at = q.page().items.findIndex(i => i[0] === 'Song c9');
    await q.tell(3200, 'play', at);
    want(at > 0 && q.clicks.join() === 'own' && q.state()?.[1] === '1', 'a heading that changes first: the old page\'s button is never pressed, the song\'s own is');
    q.close();
  },
  async shuffle() {
    const p = await open({ signed: true });
    await wait(500);
    await p.tell(1200, 'shuffle');
    want(p.said() === 'Play a song first' && !p.clicks.length, 'shuffle with nothing open says so');
    await p.tell(700, 'view', 1); await p.tell(1800, 'play', 1); await p.tell(1500, 'play', 2);
    const on = () => p.state()?.[11];
    p.clicks.length = 0;
    await p.tell(1500, 'shuffle'); want(p.w.mixed === 1 && on() === '1', 'shuffle on, and the panel knows');
    await p.tell(1500, 'shuffle'); want(p.w.mixed === 0 && on() === '0' && p.clicks.join() === 'mix,mix', 'and off, one press each');
    p.w.smart = true;
    await p.tell(1500, 'shuffle'); want(p.w.mixed === 1, 'with Smart Shuffle: plain shuffle on');
    await p.tell(1800, 'shuffle'); want(p.w.mixed === 0 && on() === '0', 'and off, past Smart Shuffle');
    p.w.menuForMix = true;
    await p.tell(1500, 'shuffle'); want(p.w.mixed === 1 && !p.d.getElementById('menu'), 'from its menu: on');
    await p.tell(1500, 'shuffle'); want(p.w.mixed === 0 && !p.d.getElementById('menu'), 'and off');
    const b = p.d.getElementById('mix');
    b.setAttribute('aria-disabled', 'true'); p.clicks.length = 0;
    await p.tell(1800, 'shuffle'); want(!p.clicks.length && p.said() === 'Spotify has shuffle locked right now', 'locked: not pressed, and it says so');
    b.dataset.testid = 'control-button-playback-speed'; b.removeAttribute('aria-disabled');
    await p.tell(1800, 'shuffle'); want(!p.clicks.length && p.said() === 'Shuffle was not found', 'a podcast\'s speed is not shuffle');
    p.close();
    const o = await open({ signed: true, old: true });
    await wait(500); await o.tell(700, 'view', 1); await o.tell(1800, 'play', 1); await o.tell(1500, 'play', 2); o.clicks.length = 0;
    await o.tell(1500, 'shuffle'); want(o.clicks.join() === 'control-button-shuffle' && o.state()?.[11] === '1', 'the button as it was before still works: on');
    await o.tell(1500, 'shuffle'); want(o.clicks.length === 2 && o.state()?.[11] === '0', 'and off');
    o.close();
  },
  async pause() {
    const p = await open({ signed: true, slow: 900 });
    await wait(500);
    await p.tell(700, 'view', 1);
    await p.tell(2200, 'play', 1); // the playlist
    await p.tell(1600, 'view', 0); // the page goes elsewhere, the list of the playlist is kept in its tab
    await p.tell(300, 'view', 1);
    p.clicks.length = 0;
    await p.tell(200, 'play', 2);
    await p.tell(2500, 'pause');
    want(!p.clicks.length && !p.w.playing, 'a pause while the song\'s page still opens is not lost');
    p.close();
  },
  async list() {
    const p = await open({ signed: true });
    await wait(500);
    await p.tell(900, 'search', '', 'list');
    want(p.names() === 'Song t1,Song t2,The album a1,The playlist p1,Songs,Albums,Artists,Playlists', 'the new search page: its lines come first, without podcasts');
    want(p.page().items[1][1] === 'track \u2022 Artist' && p.page().items[1][2] === '4' && p.page().items[2][2] === '2', 'with artist and menu, and an album opens');
    p.clicks.length = 0;
    await p.tell(1500, 'play', 1);
    want(p.clicks.join() === 'play Song t2' && p.state()?.[1] === '1' && p.state()[9] === 'Song t2', 'a song in it plays');
    want(p.page()?.items[1][2] === '5', 'and is marked');
    p.clicks.length = 0;
    await p.tell(1500, 'play', 0);
    want(p.clicks.join() === 'play-button Song t1' && p.state()?.[9] === 'Song t1', 'the top result plays');
    await p.tell(900, 'search', '', 'bare');
    p.clicks.length = 0;
    await p.tell(1500, 'play', 0);
    want(p.clicks.join() === 'own' && p.state()?.[9] === 'Song b1', 'a song card without a play button plays from its own page');
    await p.tell(1200, 'view', 1);
    want(p.names() === 'Liked songs,My list', 'the library holds no search results');
    for (const [q, song, what] of [['german', 'g1', 'another language'], ['hover', 'h1', 'a button that comes with the mouse']]) {
      await p.tell(900, 'search', '', q);
      p.clicks.length = 0;
      await p.tell(1500, 'play', 0);
      want(p.clicks.join() === 'play Song ' + song && p.state()?.[9] === 'Song ' + song, what);
    }
    await p.tell(900, 'search', '', 'none');
    want(p.names().startsWith('Song n1,Songs'), 'music videos are left out');
    p.clicks.length = 0;
    await p.tell(3500, 'play', 0);
    want(!p.clicks.length && p.said() === "Spotify can't play this one", 'a song that cannot play says so');
    p.close();
  },
  async races() {
    const p = await open({ signed: true, late: 900 });
    await wait(500);
    await p.tell(900, 'search', '', 'bare');
    p.clicks.length = 0;
    await p.tell(100, 'play', 0); await p.tell(1800, 'pause');
    want(!p.clicks.length && !p.w.playing, 'a pause on the way to the song\'s page: nothing starts');
    await p.tell(2500, 'resume');
    want(p.clicks.join() === 'own' && p.w.playing, 'and the radio coming back goes on with that song');
    await p.tell(400, 'pause'); await p.tell(900, 'search', '', 'list');
    p.clicks.length = 0;
    await p.tell(300, 'play', 1); await p.tell(2600, 'pause');
    want(p.clicks[0] === 'play Song t2' && !p.w.playing, 'sound that comes after the pause is stopped again');
    p.clicks.length = 0;
    hear2(p, 'play', 1); hear2(p, 'pause'); hear2(p, 'play', 2 - 2);
    await wait(2600);
    want(p.clicks.join() === 'play-button Song t1' && p.w.playing, 'play, pause, another song: only the last one starts');
    p.close();
  },
  async old() {
    const p = await open({ signed: true, config: false, old: true });
    await wait(500);
    await p.tell(900, 'search', '', 'first');
    await p.tell(1200, 'play', 0);
    want(p.state()?.[1] === '1' && p.state()[9] === 'Song one', 'the older player bar still works');
    await p.tell(800, 'toggle');
    want(p.w.playing === false && p.state()?.[1] === '0', 'and pauses');
    p.close();
  },
  async button() {
    const p = await open({ signed: true, config: false });
    await wait(500);
    want(p.out.some(m => m[0] === 'ready' && m[1] === '1'), 'without those settings the account button tells');
    p.close();
  },
};
Promise.all(Object.values(parts).map(f => f())).catch(e => { console.log('FAIL ', e); bad++; }).then(() => { console.log(bad + ' wrong'); process.exit(bad ? 1 : 0); });
