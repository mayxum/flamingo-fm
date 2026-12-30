// Runs web/core.js and web/youtube.js in Node against a small stand-in for the page.   node test/youtube.js
const fs = require('fs'), vm = require('vm'), path = require('path');
const out = [], FS = '\x1f', RS = '\x1e', T = t => ({ runs: [{ text: t }] }), calls = [], went = [], store = {};
let hear, bad = 0, signed = true;
const want = (ok, what) => { console.log(ok ? 'ok   ' : 'FAIL ', what); bad += !ok; };
const wait = ms => new Promise(r => setTimeout(r, ms));
const watch = (videoId, playlistId) => ({ watchEndpoint: { videoId, playlistId } }), browse = browseId => ({ browseEndpoint: { browseId } });
const row = (id, list) => ({ musicResponsiveListItemRenderer: {
  flexColumns: [T('Song ' + id), T('Artist')].map(text => ({ musicResponsiveListItemFlexColumnRenderer: { text } })),
  fixedColumns: [{ musicResponsiveListItemFixedColumnRenderer: { text: T('3:21') } }],
  overlay: { musicItemThumbnailOverlayRenderer: { content: { musicPlayButtonRenderer: { playNavigationEndpoint: watch(id, list) } } } },
  menu: { menuRenderer: { items: [
    { menuServiceItemRenderer: { text: T('Play next'), serviceEndpoint: { queueAddEndpoint: { queueTarget: { videoId: id }, queueInsertPosition: 'INSERT_AFTER_CURRENT_VIDEO' } } } },
    { toggleMenuServiceItemRenderer: { defaultText: T('Like'), defaultServiceEndpoint: { likeEndpoint: { status: 'LIKE', target: { videoId: id } } }, toggledText: T('Unlike') } },
    { menuNavigationItemRenderer: { text: T('Save to playlist'), navigationEndpoint: { addToPlaylistEndpoint: { videoId: id } } } },
    { menuServiceItemRenderer: { text: T('Delete it'), serviceEndpoint: { playlistEditEndpoint: {} } } }] } } } });
const tile = (name, id) => ({ musicTwoRowItemRenderer: { title: T(name), subtitle: T('Playlist'), navigationEndpoint: browse(id) } });
const next = token => ({ continuationItemRenderer: { continuationEndpoint: { continuationCommand: { token } } } });
let listed = []; // the page's queue
const asked = []; // covers
let homeLate = 0; // how long Home takes
async function fetchPage(p, b) {
  if (b.browseId === 'FEmusic_home' && homeLate) { await wait(homeLate); return { contents: [row('home', 'PLhome')] }; }
  calls.push([p, b]);
  if (b.continuation === 'part2') return { onResponseReceivedActions: [{ appendContinuationItemsAction: { continuationItems: [row('c', 'PL1')] } }] };
  if (b.browseId === 'VLPL1') return { contents: { musicResponsiveHeaderRenderer: { title: T('My list'), secondSubtitle: T('3 songs'), buttons: [{ musicPlayButtonRenderer: { playNavigationEndpoint: watch('a', 'PL1') } }] },
    x: [{ musicPlaylistShelfRenderer: { contents: [row('a', 'PL1'), row('b', 'PL1'), next('part2')] } }, { continuations: [{ nextContinuationData: { continuation: 'suggestions' } }] }] } };
  if (p === '/browse' && !/^FEmusic_/.test(b.browseId)) throw new Error('unexpected');
  if (p === '/browse') return { contents: [tile('My list', 'VLPL1')] };
  if (p === '/search') return { contents: { a: row('s'), header: { chipCloudRenderer: { chips: [{ chipCloudChipRenderer: { text: T('Albums'), navigationEndpoint: { searchEndpoint: { params: 'zz' } } } }] } } } };
  if (p === '/music/get_queue') return { queueDatas: [{ content: { q: b.videoIds[0] } }] };
  if (p === '/playlist/get_add_to_playlist') return { contents: [{ addToPlaylistRenderer: { playlists: [{ playlistAddToOptionRenderer: { playlistId: 'PL9', title: T('Road trip') } }] } }] };
  return {};
}
const dispatched = [], app = { networkManager: { fetch: fetchPage }, dispatchEvent: e => went.push(e.detail.endpoint) };
const queue = { queue: { store: { store: { getState: () => ({ queue: { ...kept, items: [1, 2], selectedItemIndex: 0, nextQueueItemId: 7, queueContextParams: 'ctx' } }), dispatch: a => dispatched.push(a) } } } };
const barEl = { shuffleOn: false, repeatMode: 'NONE', onShuffleButtonClick() { this.shuffleOn = !this.shuffleOn; }, onRepeatButtonClick() { this.repeatMode = 'ALL'; } };
let volume = 100;
const mp = { getPlayerState: () => 1, getVideoData: () => ({ video_id: 'b', title: 'Song b', author: 'Artist' }), classList: { contains: () => false }, getCurrentTime: () => 5, getDuration: () => 200, getVolume: () => volume, setVolume: v => volume = v, isMuted: () => false, unMute() { }, nextVideo() { }, previousVideo() { } };
// The new player bar: no functions, only buttons. The queue holds what is on.
let newBar = false;
const kept = { shuffleEnabled: false, repeatMode: 'NONE' }, toggle = press => ({ on: false, click() { press(this); }, getAttribute(n) { return n === 'aria-pressed' ? String(this.on) : null; } });
const likes = toggle(b => b.on = !b.on), miniButtons = [toggle(b => b.on = kept.shuffleEnabled = !kept.shuffleEnabled), toggle(b => { kept.repeatMode = { NONE: 'ALL', ALL: 'ONE', ONE: 'NONE' }[kept.repeatMode]; b.on = kept.repeatMode !== 'NONE'; })];
const heard = {}; // what the page listens to
const document = { getElementById: () => mp, readyState: 'complete', visibilityState: 'hidden', addEventListener(n, f) { (heard[n] ??= []).push(f); }, querySelectorAll: s => s.includes('queue-item') ? listed : newBar && s.startsWith('ytmusic-miniplayer') ? miniButtons : [],
  querySelector: s => s === 'ytmusic-app' ? app : s === 'ytmusic-player-bar' ? (newBar ? null : barEl) : newBar && s === 'ytmusic-miniplayer like-button-view-model button' ? likes : s === '#queue' ? queue : s === '#movie_player video' ? film : null };
const film = { paused: false, ended: false, currentTime: 5, readyState: 4 };
store['flamingo-volume'] = '15';
const w = { document, fetch: async u => { asked.push(u); throw new Error('no pictures here'); }, location: { hostname: 'music.youtube.com', search: '' }, navigator: { mediaSession: {} }, setTimeout, URLSearchParams, CustomEvent: class { constructor(n, o) { Object.assign(this, o); } }, console,
  localStorage: { getItem: k => store[k] ?? null, setItem: (k, v) => store[k] = String(v), removeItem: k => delete store[k] }, ytcfg: { get: () => signed },
  chrome: { webview: { postMessage: m => out.push(m.split(FS)), addEventListener: (_, f) => hear = f } }, addEventListener() { } };
w.window = w; w.top = w;
vm.runInNewContext('(() => {' + ['core', 'youtube'].map(f => fs.readFileSync(path.join(__dirname, '../web', f + '.js'), 'utf8')).join('\n') + '})();', w);
const tell = async (...m) => { out.length = 0; hear({ data: m.join(FS) }); await wait(700); };
const page = () => { const l = out.filter(m => m[0] === 'list').at(-1); return l && { view: l[1], busy: l[3], depth: l[4], row: l[5], head: l[6], note: l[7], items: l.slice(8).map(i => i.split(RS)) }; };
(async () => {
  await wait(100);
  const s = out.find(m => m[0] === 'state');
  want(volume === 15 && s?.length === 16 && s[5] === '15', 'last time\'s volume is back');
  await tell('view', 1);
  let p = page();
  want(p.items.length === 6 && p.items[5][0] === 'My list' && p.items[5][2] === '2' && p.busy === '0', 'library: its parts, then the playlists');
  await tell('play', 5);
  p = page();
  want(p.depth === '1' && p.head === 'My list' && p.items.map(i => i[0]).join() === 'Play all,Shuffle play,Song a,Song b,Song c', 'a playlist opens, with its later part and no suggestions');
  want(p.items[3][2] === '5' && p.items[2][2] === '4' && p.items[2][1] === 'Artist \u2022 3:21', 'the song that plays is marked');
  await tell('play', 2);
  want(went.at(-1)?.watchEndpoint.videoId === 'a' && went.at(-1).watchEndpoint.playlistId === 'PL1', 'a song plays, in its playlist');
  await tell('play', 1);
  want(went.at(-1)?.watchPlaylistEndpoint.playlistId === 'PL1', 'shuffle play');
  await tell('menu', 2);
  p = page();
  want(p.depth === '2' && p.items.map(i => i[0]).join() === 'Play next,Like,Save to playlist,Lyrics', 'its menu, without what deletes');
  await tell('play', 0);
  p = page();
  want(dispatched[0]?.payload.index === 1 && dispatched[0].payload.items[0].q === 'a' && out.some(m => m[0] === 'told' && m[1] === 'Plays next') && p.depth === '1' && p.row === '2', 'play next, and back on the song');
  await tell('menu', 2); await tell('play', 1);
  want(calls.some(c => c[0] === '/like/like' && c[1].target.videoId === 'a') && page().depth === '1', 'like');
  await tell('menu', 2); await tell('play', 2);
  want(page().items[0][0] === 'Road trip', 'playlists to save to');
  await tell('play', 0);
  want(calls.at(-1)[0] === '/browse/edit_playlist' && calls.at(-1)[1].actions[0].addedVideoId === 'a' && page().depth === '1', 'saved, and back at the list');
  const pressed = [], full = mp.getVideoData; mp.pauseVideo = () => pressed.push('pause');
  await tell('toggle');
  want(pressed.join() === 'pause', 'the play button pauses');
  mp.getVideoData = () => ({}); store['flamingo-last'] = 'v1 PL1'; went.length = 0;
  await tell('toggle');
  want(went[0]?.watchEndpoint.videoId === 'v1' && pressed.length === 1, 'with nothing open it plays the last song');
  // Nothing was ever played: it starts with Home, unless something else was asked for while Home was on its way.
  delete store['flamingo-last']; homeLate = 900; went.length = 0;
  const ids = () => went.map(e => e.watchEndpoint?.videoId).join();
  await tell('resume'); await wait(600);
  want(ids() === 'home', 'nothing played yet: the first song of Home');
  went.length = 0; hear({ data: 'resume' }); await wait(100);
  await tell('play', 2); await wait(600);
  want(ids() === 'a', 'a song chosen while Home was still on its way is not replaced');
  went.length = 0; hear({ data: 'resume' }); await wait(100);
  await tell('pause'); await wait(600);
  want(ids() === '', 'nor does a pause get overtaken');
  went.length = 0; hear({ data: 'resume' }); await wait(100); hear({ data: 'pause' }); await wait(100); hear({ data: 'resume' }); await wait(1500);
  want(ids() === 'home', 'paused and resumed meanwhile: it starts once');
  homeLate = 0;
  mp.getVideoData = full;
  await tell('back');
  want(page().depth === '0' && page().row === '5', 'back at the library, on the playlist');
  await tell('search', '', 'abc');
  want(page().items.map(i => i[0]).join() === 'Song s,Albums', 'search');
  await tell('play', 1);
  want(calls.at(-1)[1].params === 'zz' && page().depth === '1', 'only albums');
  await tell('view', 0); await tell('view', 3);
  want(page().depth === '1' && page().head === 'Albums', 'a tab remembers its page');
  want(JSON.parse(store['flamingo-searches'])[0] === 'abc', 'the search is remembered');
  await tell('shuffle'); await tell('repeat');
  const st = out.filter(m => m[0] === 'state').at(-1);
  want(st[11] === '1' && st[12] === '1', 'shuffle and repeat are reported');
  newBar = true;
  const now = () => out.filter(m => m[0] === 'state').at(-1);
  await tell('shuffle'); want(now()[11] === '1' && kept.shuffleEnabled, 'the new player bar: shuffle on');
  await tell('shuffle'); want(now()[11] === '0' && !kept.shuffleEnabled, 'and off');
  const modes = []; for (let i = 0; i < 3; i++) { await tell('repeat'); modes.push(now()[12]); }
  want(modes.join() === '1,2,0', 'repeat all, one, off');
  await tell('like'); want(now()[6] === '1' && out.some(m => m[0] === 'told' && m[1] === 'Added to your likes'), 'like');
  await tell('like'); want(now()[6] === '0' && out.some(m => m[0] === 'told' && m[1] === 'No longer in your likes'), 'and taken back');
  signed = false; await tell('like'); want(!likes.on && out.some(m => m[0] === 'told' && m[1] === 'Sign in to like songs'), 'signed out: a like asks for an account'); signed = true;
  newBar = false;
  // A song still loads when the pause comes: its start is stopped. A skip after a pause does start the next one.
  pressed.length = 0; const begins = () => heard.playing.forEach(f => f({}));
  await tell('view', 1); await tell('play', 5); await tell('play', 2); await tell('pause'); begins();
  want(pressed.join() === 'pause,pause', 'a song that starts after the pause is stopped');
  // A skip: the player knows only the song's id at first, the queue its name. The media details are still the last song's.
  const states = () => out.filter(m => m[0] === 'state'), cover = u => [{ src: u }];
  const real = { ...mp }, media = w.navigator.mediaSession; let ends = 200, about = { video_id: 'b', title: 'Song b', author: 'Artist' }, adNow = false;
  Object.assign(mp, { getVideoData: () => about, getDuration: () => ends, classList: { contains: () => adNow } });
  media.metadata = { title: 'Song b', artist: 'Artist', artwork: cover('b.jpg') }; await tell('volume', 15);
  listed = [{ closest: () => null, hasAttribute: () => false, data: { videoId: 'n', title: T('Song n'), shortBylineText: T('Next one'), thumbnail: { thumbnails: [{ url: 'n.jpg' }] } } }];
  mp.nextVideo = () => { about = { video_id: 'n' }; ends = 0; film.paused = true; };
  out.length = 0; hear({ data: 'next' }); await wait(300);
  let c = states().at(-1); want(c[8] === 'n' && c[9] === 'Song n' && c[10] === 'Next one' && c[1] === '0' && c[15] === '1', 'a skip: the next song has its name before it has loaded');
  want(asked.at(-1) === 'n.jpg', 'and its own cover, not the last one');
  about = { video_id: 'n', title: 'Song n', author: 'Next one' }; ends = 180; film.paused = false; out.length = 0; await wait(250); // no event tells
  c = states().at(-1); want(c?.[9] === 'Song n' && c[1] === '1' && c[4] === '180.00' && c[15] === '0', 'it is seen at once when it plays');
  media.metadata = { title: 'Song n (long name)', artist: 'Next one', artwork: cover('n2.jpg') }; await wait(250);
  want(states().at(-1)[9] === 'Song n (long name)' && asked.at(-1) === 'n2.jpg', 'then the page\'s own details');
  await tell('pause'); film.paused = true; about = { video_id: 'b', title: 'Song b' }; await tell('volume', 15);
  want(states().at(-1)[15] === '0', 'another song after a pause is not about to play');
  await wait(4200); out.length = 0; await wait(400); want(!states().length, 'and after a while it looks no more');
  film.paused = false; listed = []; delete media.metadata; Object.assign(mp, real); await tell('volume', 15);
  mp.nextVideo = () => pressed.push('next'); pressed.length = 0;
  await tell('pause'); await tell('next'); begins();
  want(pressed.join() === 'pause,next', 'a skip after a pause plays');
  // One press, one song.
  let at = 40, id = 'b'; Object.assign(mp, { getCurrentTime: () => at, getVideoData: () => ({ video_id: id, title: 'Song ' + id }) });
  await wait(3100); mp.nextVideo = () => pressed.push('next'); mp.previousVideo = () => pressed.push('prev');
  pressed.length = 0; hear({ data: 'next' }); hear({ data: 'next' }); hear({ data: 'next' });
  want(pressed.join() === 'next', 'three skips at once, before the song has changed: one song');
  id = 'c'; at = 0; await wait(100); hear({ data: 'next' }); want(pressed.join() === 'next', 'nor does one that comes a tenth of a second later'); await wait(200); hear({ data: 'next' }); want(pressed.join() === 'next,next', 'the next song is there: a skip counts again');
  hear({ data: 'prev' }); want(pressed.join() === 'next,next,prev', 'the other way counts at once');
  id = 'b'; at = 40; await wait(300); hear({ data: 'prev' }); at = 0.2; await wait(300); hear({ data: 'prev' });
  want(pressed.join() === 'next,next,prev,prev,prev', 'back to the start of the song, then to the one before');
  await wait(3100); pressed.length = 0; hear({ data: 'next' }); await wait(3100); hear({ data: 'next' });
  want(pressed.join() === 'next,next', 'a skip that did nothing does not block for long');
  Object.assign(mp, real);
  await tell('back');
  await tell('volume', 35);
  want(store['flamingo-volume'] === '35' && volume === 35, 'the volume is kept');
  await tell('duck', 1);
  want(volume === 14 && store['flamingo-volume'] === '35', 'quieter for speech, without forgetting it');
  await tell('view', 1); await tell('play', 0);
  want(page().note.startsWith('YouTube Music did not answer'), 'a page that fails says so');
  await tell('view', 2);
  want(page().note === 'Nothing is queued yet', 'an empty queue says so');
  // A skip loads the next song, but leaves it paused.
  const did = []; let wakes = 1, vid = 'q0';
  mp.getVideoData = () => ({ video_id: vid, title: vid, author: 'Artist' }); mp.getPlayerState = () => 1; mp.getCurrentTime = () => 0;
  mp.nextVideo = () => { vid += 'x'; film.paused = true; film.ended = false; did.push('next'); }; mp.pauseVideo = () => { film.paused = true; did.push('pause'); };
  mp.playVideo = () => { did.push('play'); if (--wakes <= 0) film.paused = false; };
  await wait(3100); hear({ data: 'next' }); await wait(6300);
  want(did.join() === 'next,play' && !film.paused, 'a skip whose song stays paused: it is started');
  did.length = 0; wakes = 2; hear({ data: 'next' }); await wait(6300);
  want(did.join() === 'next,play,pause,play' && !film.paused, 'still paused: off and on, once');
  did.length = 0; wakes = 1; hear({ data: 'next' }); await wait(300); hear({ data: 'pause' }); await wait(6300);
  want(did.join() === 'next,pause' && film.paused, 'paused by hand after the skip: it stays so');
  did.length = 0; mp.nextVideo = () => { vid += 'x'; film.paused = false; did.push('next'); }; hear({ data: 'next' }); await wait(6300);
  want(did.join() === 'next', 'a song that plays is left alone');
  console.log(bad + ' wrong');
  process.exit(bad ? 1 : 0);
})();
