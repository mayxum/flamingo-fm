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
async function fetchPage(p, b) {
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
const queue = { queue: { store: { store: { getState: () => ({ queue: { items: [1, 2], selectedItemIndex: 0, nextQueueItemId: 7, queueContextParams: 'ctx' } }), dispatch: a => dispatched.push(a) } } } };
const barEl = { shuffleOn: false, repeatMode: 'NONE', onShuffleButtonClick() { this.shuffleOn = !this.shuffleOn; }, onRepeatButtonClick() { this.repeatMode = 'ALL'; } };
let volume = 100;
const mp = { getPlayerState: () => 1, getVideoData: () => ({ video_id: 'b', title: 'Song b', author: 'Artist' }), classList: { contains: () => false }, getCurrentTime: () => 5, getDuration: () => 200, getVolume: () => volume, setVolume: v => volume = v, isMuted: () => false, unMute() { }, nextVideo() { }, previousVideo() { } };
const document = { getElementById: () => mp, readyState: 'complete', visibilityState: 'hidden', addEventListener() { }, querySelectorAll: () => [],
  querySelector: s => s === 'ytmusic-app' ? app : s === 'ytmusic-player-bar' ? barEl : s === '#queue' ? queue : s === '#movie_player video' ? film : null };
const film = { paused: false, ended: false, currentTime: 5, readyState: 4 };
store['flamingo-volume'] = '15';
const w = { document, location: { hostname: 'music.youtube.com', search: '' }, navigator: { mediaSession: {} }, setTimeout, URLSearchParams, CustomEvent: class { constructor(n, o) { Object.assign(this, o); } }, console,
  localStorage: { getItem: k => store[k] ?? null, setItem: (k, v) => store[k] = String(v), removeItem: k => delete store[k] }, ytcfg: { get: () => signed },
  chrome: { webview: { postMessage: m => out.push(m.split(FS)), addEventListener: (_, f) => hear = f } }, addEventListener() { } };
w.window = w; w.top = w;
vm.runInNewContext('(() => {' + ['core', 'youtube'].map(f => fs.readFileSync(path.join(__dirname, '../web', f + '.js'), 'utf8')).join('\n') + '})();', w);
const tell = async (...m) => { out.length = 0; hear({ data: m.join(FS) }); await wait(700); };
const page = () => { const l = out.filter(m => m[0] === 'list').at(-1); return l && { view: l[1], busy: l[3], depth: l[4], row: l[5], head: l[6], note: l[7], items: l.slice(8).map(i => i.split(RS)) }; };
(async () => {
  await wait(100);
  const s = out.find(m => m[0] === 'state');
  want(volume === 15 && s?.length === 15 && s[5] === '15', 'last time\'s volume is back');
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
  await tell('volume', 35);
  want(store['flamingo-volume'] === '35' && volume === 35, 'the volume is kept');
  await tell('duck', 1);
  want(volume === 14 && store['flamingo-volume'] === '35', 'quieter for speech, without forgetting it');
  await tell('view', 1); await tell('play', 0);
  want(page().note.startsWith('YouTube Music did not answer'), 'a page that fails says so');
  await tell('view', 2);
  want(page().note === 'Nothing is queued yet', 'an empty queue says so');
  console.log(bad + ' wrong');
  process.exit(bad ? 1 : 0);
})();
