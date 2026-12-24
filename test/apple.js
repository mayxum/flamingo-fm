// Runs web/core.js and web/apple.js in Node against a small stand-in for MusicKit.   node test/apple.js
const fs = require('fs'), vm = require('vm'), path = require('path');
const FS = '\x1f', RS = '\x1e', out = [], did = [], asked = [], store = { 'flamingo-volume': '30' };
let hear, bad = 0, late = true;
const want = (ok, what) => { console.log(ok ? 'ok   ' : 'FAIL ', what); bad += !ok; };
const wait = ms => new Promise(r => setTimeout(r, ms));
const song = (id, type = 'songs') => ({ id, type, attributes: { name: 'Song ' + id, artistName: 'Artist', durationInMillis: 201000, playParams: { id, ...(type !== 'songs' && { catalogId: 'c' + id }) } } });
const list = (id, type = 'playlists') => ({ id, type, attributes: { name: 'List ' + id, curatorName: 'Someone', canEdit: true } });
const answers = {
  '/v1/catalog/us/charts': { results: { playlists: [{ data: [list('p1')] }], songs: [{ data: [song('1'), song('2')] }], albums: [] } },
  '/v1/catalog/us/playlists/p1/tracks': { data: [song('1'), song('2')], next: '/next' }, '/next': { data: [song('3')] },
  '/v1/catalog/us/search': { results: { songs: { data: [song('9')] }, artists: { data: [{ id: 'a1', type: 'artists', attributes: { name: 'Artist' } }] } } },
  '/v1/me/library/playlists': { data: [list('l1', 'library-playlists')] },
  '/v1/me/library/songs': { data: [song('i1', 'library-songs')] },
  '/v1/me/ratings/songs/2': { data: [{ attributes: { value: 1 } }] },
};
const events = {}, fire = n => (events[n] || []).forEach(f => f());
const kit = { storefrontId: 'us', isAuthorized: false, isPlaying: false, volume: 1, shuffleMode: 0, repeatMode: 0, currentPlaybackTime: 3, currentPlaybackDuration: 90, nowPlayingItem: null, queue: { items: [], position: -1 },
  api: { music: async (p, q, o) => { asked.push([p, q, o?.fetchOptions]); if (!answers[p] && !o) throw new Error('no ' + p); return { data: answers[p] }; } },
  addEventListener: (n, f) => (events[n] ||= []).push(f),
  setQueue: async q => did.push(q), play: async () => { did.push('play'); kit.isPlaying = true; kit.nowPlayingItem = song('2'); fire('nowPlayingItemDidChange'); }, pause: () => { kit.isPlaying = false; },
  skipToNextItem: async () => { const e = new Error('x'); e.errorCode = 'SUBSCRIPTION_ERROR'; throw e; }, seekToTime: t => did.push(['seek', t]), playNext: async q => did.push(['next', q]), playLater() { } };
const document = { readyState: 'complete', addEventListener() { } };
const w = { document, location: { hostname: 'music.apple.com', pathname: '/us/new' }, setTimeout, console, MusicKit: { getInstance: () => late ? undefined : kit },
  localStorage: { getItem: k => store[k] ?? null, setItem: (k, v) => store[k] = String(v) }, chrome: { webview: { postMessage: m => out.push(m.split(FS)), addEventListener: (_, f) => hear = f } }, addEventListener() { } };
w.window = w; w.top = w;
vm.runInNewContext('(() => {' + ['core', 'apple'].map(f => fs.readFileSync(path.join(__dirname, '../web', f + '.js'), 'utf8')).join('\n') + '})();', w);
const tell = async (...m) => { out.length = 0; hear({ data: m.join(FS) }); await wait(700); };
const page = () => { const l = out.filter(m => m[0] === 'list').at(-1); return l && { depth: l[4], head: l[6], note: l[7], items: l.slice(8).map(i => i.split(RS)) }; };
const names = () => page()?.items.map(i => i[0]).join();
const state = () => out.filter(m => m[0] === 'state').at(-1);
(async () => {
  // Asked while the page still loads: MusicKit comes later.
  await tell('view', 0);
  want(!out.some(m => m[0] === 'list' && m[7]), 'asked too early: no error');
  await tell('play', 0); await tell('pause');
  want(!out.some(m => m[0] === 'told'), 'nor for a pause');
  late = false;
  await wait(400);
  want(names() === 'List p1,Song 1,Song 2', 'and the list comes when MusicKit is there');
  want(out.some(m => m[0] === 'ready' && m[1] === '0') && kit.volume === 0.3, 'ready, signed out, last time\'s volume');
  await tell('view', 0);
  want(names() === 'List p1,Song 1,Song 2' && page().items[1][1] === 'Artist \u2022 3:21', 'home without an account: the charts');
  await tell('toggle');
  want(did.at(-1) === 'play' && did[0].songs?.join() === '1,2' && state()?.[1] === '1', 'the play button with nothing open plays the charts');
  await tell('toggle');
  want(!kit.isPlaying && state()?.[1] === '0', 'and pauses');
  kit.playbackState = 8; await tell('volume', 30);
  want(state()?.[1] === '1', 'waiting for the network still counts as playing');
  kit.playbackState = 0; kit.nowPlayingItem = null; did.length = 0;
  await tell('play', 0);
  want(names() === 'Play all,Shuffle play,Song 1,Song 2,Song 3' && page().head === 'List p1', 'a playlist opens, with its later part');
  await tell('play', 3);
  want(did[0].playlist === 'p1' && did[0].startWith === 1 && did[1] === 'play', 'its second song plays, in the playlist');
  want(state()?.[13] === '1' && state()[9] === 'Song 2', 'and is marked as a preview');
  await tell('view', 0);
  want(page().items[3][2] === '5', 'the song that plays is marked');
  await tell('play', 1);
  want(kit.shuffleMode === 1, 'shuffle play');
  await tell('view', 1);
  want(page().note === 'Sign in to see your library', 'the library needs an account');
  await tell('like');
  want(out.some(m => m[0] === 'told' && m[1] === 'Sign in to like songs'), 'so does a like');
  await tell('next');
  want(out.some(m => m[0] === 'told' && /subscription/.test(m[1])), 'what needs a subscription says so');
  answers['/v1/catalog/us/search'].results.songs.data.push({ id: 'x', type: 'songs', attributes: { name: 'Song x', artistName: 'Artist' } });
  await tell('search', '', 'abc'); did.length = 0;
  await tell('play', 1);
  want(!did.length && out.some(m => m[0] === 'told' && /does not have/.test(m[1])), 'a song Apple does not have says so, and no other song plays');
  answers['/v1/catalog/us/search'].results.songs.data.pop();
  const set = kit.setQueue; kit.setQueue = async q => { await wait(300); did.push(q); };
  await tell('search', '', 'abc'); did.length = 0;
  hear({ data: ['play', 0].join(FS) }); await wait(50); await tell('pause');
  want(did.length === 1 && !did.includes('play'), 'a pause while the song still loads is not lost');
  await tell('resume'); await wait(300);
  want(did.at(-1) === 'play', 'and going on plays that song');
  kit.setQueue = set;
  await tell('search', '', 'abc');
  want(names() === 'Song 9,Artist,Songs,Albums,Artists,Playlists', 'search');
  await tell('menu', 0);
  want(names() === 'Play next,Add to queue,Go to artist,Go to album', 'its menu, signed out');
  await tell('play', 0);
  want(did.at(-1)[1].song === '9' && page().depth === '0', 'play next, and back');
  kit.isAuthorized = true; kit.currentPlaybackDuration = 201; out.length = 0; fire('authorizationStatusDidChange'); await wait(100);
  want(out.some(m => m[0] === 'ready' && m[1] === '1'), 'signing in is seen');
  await tell('view', 1);
  want(names() === 'Songs,Albums,Artists,Recently played,List l1', 'library');
  await tell('play', 0); await tell('menu', 0);
  want(names() === 'Play next,Add to queue,Go to artist,Go to album,Add to library,Save to playlist', 'a library song\'s menu');
  await tell('play', 5); await tell('play', 0);
  const put = asked.find(a => a[2]?.method === 'POST');
  want(put?.[0] === '/v1/me/library/playlists/l1/tracks' && JSON.parse(put[2].body).data[0].id === 'ci1' && page().depth === '1', 'saved to a playlist, and back at the songs');
  await tell('repeat'); want(kit.repeatMode === 2 && state()[12] === '1', 'repeat all'); await tell('repeat'); want(kit.repeatMode === 1 && state()[12] === '2', 'repeat this song');
  await tell('duck', 1); want(kit.volume === 0.12 && state()[5] === '30', 'quieter for speech'); await tell('duck', 0); want(kit.volume === 0.3, 'and back');
  console.log(bad + ' wrong');
  process.exit(bad ? 1 : 0);
})();
