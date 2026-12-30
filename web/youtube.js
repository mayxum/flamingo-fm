// Runs after core.js inside the official music.youtube.com page.
// Uses the page's own player and requests; ads and account rules stay as they are.
if (location.hostname !== 'music.youtube.com') return;
const app = () => document.querySelector('ytmusic-app');
const bar = () => document.querySelector('ytmusic-player-bar');
const player = () => document.getElementById('movie_player');
const video = () => document.querySelector('#movie_player video');
const runs = t => (t?.runs || []).map(r => r.text).join('') || t?.simpleText || '';
// Some people get a new player bar (seen in December 2026) without the old one's functions. Its buttons that can be on or off
// say so themselves: shuffle is the first of them, repeat the last. What is on, the queue knows in both.
const mini = which => [...document.querySelectorAll('ytmusic-miniplayer ytmusic-wiz-player-controls button[aria-pressed]')].at(which);
const likeButton = () => document.querySelector('ytmusic-player-bar ytmusic-like-button-renderer #button-shape-like button') || document.querySelector('ytmusic-miniplayer like-button-view-model button');
const isLiked = () => document.querySelector('ytmusic-player-bar ytmusic-like-button-renderer')?.getAttribute('like-status') === 'LIKE' || (!bar() && likeButton()?.getAttribute('aria-pressed') === 'true');
const queued = () => queueStore()?.getState?.().queue;
function flip(name, button) { // shuffle or repeat
  const b = bar();
  if (b?.[name]) return b[name]();
  if (!button) return queued()?.items?.length ? Promise.reject(new Error('no button for ' + name)) : told('Play a song first');
  button.click();
}
let stopped = 0; // when the last pause came
let details = { id: '', at: 0 }; // the song, and the media details that were there before it: those are the last song's, or an ad's
const playing = () => { const v = video(); return !!v && !v.paused && !v.ended; };
const signedIn = () => !!window.ytcfg?.get('LOGGED_IN');

// ---- lists ----
const playOverlay = o => o?.musicItemThumbnailOverlayRenderer?.content?.musicPlayButtonRenderer?.playNavigationEndpoint;
const plays = e => !!(e?.watchEndpoint?.videoId || e?.watchPlaylistEndpoint?.playlistId);
const opens = e => /^(VL|MPRE|MPAD|UC|FEmusic_|MPLA)/.test(e?.browseEndpoint?.browseId || '');
function entry(title, sub, ends, menu) {
  const play = ends.find(plays);
  return { title, sub, play, open: ends.find(opens), vid: play?.watchEndpoint?.videoId, offers: menu?.menuRenderer?.items, menu: !!(menu?.menuRenderer?.items || play?.watchEndpoint?.videoId) };
}
function song(r) { // songs, search results
  const cols = (r.flexColumns || []).map(c => runs(c.musicResponsiveListItemFlexColumnRenderer?.text));
  const time = runs(r.fixedColumns?.[0]?.musicResponsiveListItemFixedColumnRenderer?.text);
  const first = r.flexColumns?.[0]?.musicResponsiveListItemFlexColumnRenderer?.text?.runs?.[0]?.navigationEndpoint;
  const it = entry(cols[0], [...cols.slice(1), time].filter(Boolean).join(' \u2022 '), [playOverlay(r.overlay), first, r.navigationEndpoint], r.menu);
  if (it.vid) it.open = undefined; // a song plays; its album is in its menu
  return it;
}
const tile = r => entry(runs(r.title), runs(r.subtitle), [r.navigationEndpoint, playOverlay(r.thumbnailOverlay)], r.menu);
const card = r => entry(runs(r.title), runs(r.subtitle), [r.title?.runs?.[0]?.navigationEndpoint, playOverlay(r.thumbnailOverlay)], r.menu);
function find(node, key, depth = 0) {
  if (!node || typeof node !== 'object' || depth > 40) return null;
  if (key in node) return node[key];
  for (const k in node) { const f = find(node[k], key, depth + 1); if (f) return f; }
  return null;
}
// seeAll: a shelf with more than it shows starts with a row that opens the rest.
function collect(node, out, seeAll = false, depth = 0) {
  if (!node || typeof node !== 'object' || depth > 40 || out.length >= MOST) return out;
  if (Array.isArray(node)) { for (const n of node) collect(n, out, seeAll, depth + 1); return out; }
  for (const k in node) {
    const n = node[k];
    let it = null;
    if (k === 'musicResponsiveListItemRenderer') it = song(n);
    else if (k === 'musicTwoRowItemRenderer') it = tile(n);
    else if (k === 'musicCardShelfRenderer') { const c = card(n); if (c.play || c.open) out.push(c); collect(n.contents, out, seeAll, depth + 1); continue; }
    else {
      if (seeAll && (k === 'musicShelfRenderer' || k === 'musicCarouselShelfRenderer')) {
        const head = n.header?.musicCarouselShelfBasicHeaderRenderer, more = n.bottomEndpoint || head?.moreContentButton?.buttonRenderer?.navigationEndpoint;
        const name = runs(n.title || head?.title);
        if (name && opens(more)) out.push({ title: name, sub: 'See all', open: more });
      }
      collect(n, out, seeAll, depth + 1);
      continue;
    }
    if (it.title && (it.play || it.open) && out.length < MOST) out.push(it);
  }
  return out;
}
const queueStore = () => document.querySelector('#queue')?.queue?.store?.store;
function queue() {
  const out = [];
  for (const el of document.querySelectorAll('ytmusic-player-queue ytmusic-player-queue-item')) {
    if (el.closest('#counterpart-renderer') || out.length >= MOST) continue;
    const d = el.data || el.__data?.data;
    if (d) out.push({ title: runs(d.title), sub: [runs(d.shortBylineText || d.longBylineText), runs(d.lengthText)].filter(Boolean).join(' \u2022 '), artist: runs(d.shortBylineText || d.longBylineText), art: d.thumbnail?.thumbnails?.at(-1)?.url, play: d.navigationEndpoint, vid: d.videoId, offers: d.menu?.menuRenderer?.items, menu: true, el, now: !!d.selected || el.hasAttribute('selected') });
  }
  return out;
}
async function load(path, body) {
  for (let i = 0; i < 40 && !app()?.networkManager?.fetch; i++) await sleep(250);
  return app().networkManager.fetch(path, body);
}
const token = r => find(find(r, 'continuationItemRenderer'), 'token') || find(r, 'nextContinuationData')?.continuation;
function more(p, first) { // the next part of a long list
  let next = first;
  if (next) p.more = async () => {
    const r = await load('/browse', { continuation: next });
    collect(r.onResponseReceivedActions || r.continuationContents, p.items);
    return next = token(r);
  };
}
async function browse(p, endpoint) {
  const r = await load('/browse', { browseId: endpoint.browseEndpoint.browseId, ...(endpoint.browseEndpoint.params && { params: endpoint.browseEndpoint.params }) });
  const top = find(r, 'musicResponsiveHeaderRenderer') || find(r, 'musicImmersiveHeaderRenderer'), list = find(r, 'musicPlaylistShelfRenderer');
  if (top?.title) p.head = runs(top.title);
  const found = collect(r.contents, [], !!find(r, 'musicImmersiveHeaderRenderer'));
  more(p, token(list || r.contents)); // below a playlist's own songs come suggestions, which aren't part of it
  const all = find(top?.buttons, 'musicPlayButtonRenderer')?.playNavigationEndpoint || top?.playButton?.buttonRenderer?.navigationEndpoint;
  const id = all?.watchEndpoint?.playlistId || all?.watchPlaylistEndpoint?.playlistId;
  if (found.length && plays(all) && id) {
    p.items.push({ title: 'Play all', sub: runs(top.secondSubtitle), play: all });
    if (found.length > 1) p.items.push({ title: 'Shuffle play', sub: 'In a random order', play: { watchPlaylistEndpoint: { playlistId: id, params: 'wAEB8gECGAE%3D' } } });
  }
  p.items.push(...found);
  if (!found.length) { p.items = []; return 'Nothing here'; }
}
const place = (title, id, sub) => ({ title, sub, open: { browseEndpoint: { browseId: id } } });
async function results(p, query, params) {
  const r = await load('/search', params ? { query, params } : { query });
  collect(r.contents, p.items);
  if (!p.items.length) return 'No results';
  if (params) return;
  for (const c of find(r.contents, 'chipCloudRenderer')?.chips || []) { // songs, albums, artists ...
    const e = c.chipCloudChipRenderer?.navigationEndpoint?.searchEndpoint, name = runs(c.chipCloudChipRenderer?.text);
    if (e?.params && name) p.items.push({ title: name, sub: 'See only these', goes: () => push(SEARCH, name, p => results(p, query, e.params)) });
  }
}
function go(endpoint) { app().dispatchEvent(new CustomEvent('yt-navigate', { bubbles: true, composed: true, detail: { endpoint } })); }
function play(endpoint) {
  const e = JSON.parse(JSON.stringify(endpoint)), w = e.watchEndpoint;
  if (w && !w.playlistId) w.playlistId = 'RDAMVM' + w.videoId; // a lone song goes on with its radio
  wanted = true;
  go(e);
}

// ---- a row's menu ----
// The page's own entries for it, those that make sense here. Nothing that deletes.
function offers(menu) {
  const out = [];
  for (const m of menu || []) {
    const kind = Object.keys(m)[0], v = m[kind], on = !!v.isToggled, name = runs(v.text || (on ? v.toggledText : v.defaultText));
    const e = v.navigationEndpoint || v.serviceEndpoint || (on ? v.toggledServiceEndpoint : v.defaultServiceEndpoint);
    if (!name || !e) continue;
    const add = (goes, sub) => out.push({ title: name, sub, goes });
    if (plays(e)) add(() => { back(); start({ play: e }); });
    else if (opens(e)) add(() => { tabs[view].pop(); push(view, '', p => browse(p, e)); });
    else if (e.queueAddEndpoint) add(() => enqueue(e.queueAddEndpoint));
    else if (e.likeEndpoint?.target) add(async () => {
      const way = { LIKE: 'like', DISLIKE: 'dislike', INDIFFERENT: 'removelike' }[e.likeEndpoint.status];
      if (way) await act(() => load('/like/' + way, { target: e.likeEndpoint.target }), way === 'like' ? 'Added to your likes' : 'Done');
    });
    else if (e.addToPlaylistEndpoint) add(() => push(view, name, p => playlists(p, e.addToPlaylistEndpoint)));
    else if (kind === 'toggleMenuServiceItemRenderer' && e.feedbackEndpoint?.feedbackToken) add(() => act(() => load('/feedback', { feedbackTokens: [e.feedbackEndpoint.feedbackToken] }), 'Library changed'));
  }
  return out;
}
async function enqueue(e) {
  const { videoId, videoIds, playlistId, onEmptyQueue } = e.queueTarget || {}, store = queueStore(), q = store?.getState().queue;
  if (!q?.items.length) { back(); if (onEmptyQueue) start({ play: onEmptyQueue.watchEndpoint && !onEmptyQueue.watchEndpoint.videoId ? { watchPlaylistEndpoint: { playlistId } } : onEmptyQueue }); return; }
  const next = e.queueInsertPosition === 'INSERT_AFTER_CURRENT_VIDEO';
  await act(async () => {
    const r = await load('/music/get_queue', { queueContextParams: q.queueContextParams, queueInsertPosition: e.queueInsertPosition, ...(playlistId ? { playlistId } : { videoIds: videoIds || [videoId] }) });
    const items = (r.queueDatas || []).map(d => d.content).filter(Boolean), now = store.getState().queue;
    if (!items.length) throw new Error('nothing to add');
    store.dispatch({ type: 'ADD_ITEMS', payload: { nextQueueItemId: now.nextQueueItemId, index: next ? now.selectedItemIndex + 1 : now.items.length, items, shuffleEnabled: false, shouldAssignIds: true } });
  }, next ? 'Plays next' : 'Added to the queue');
  setTimeout(requeue, 300);
}
async function playlists(p, target) {
  const body = target.videoId ? { videoIds: [target.videoId] } : { playlistId: target.playlistId };
  const r = await load('/playlist/get_add_to_playlist', body);
  for (const o of find(r, 'addToPlaylistRenderer')?.playlists || []) {
    const l = o.playlistAddToOptionRenderer, name = runs(l?.title);
    if (l?.playlistId) p.items.push({ title: name, sub: runs(l.shortBylineText), goes: () => act(() => load('/browse/edit_playlist', { playlistId: l.playlistId,
      actions: [target.videoId ? { action: 'ACTION_ADD_VIDEO', addedVideoId: target.videoId, dedupeOption: 'DEDUPE_OPTION_SKIP' } : { action: 'ACTION_ADD_PLAYLIST', addedFullListId: target.playlistId }] }), 'Saved to ' + name, 2) });
  }
  return p.items.length ? '' : 'You have no playlists of your own yet';
}
async function lyrics(p, videoId) {
  const r = await load('/next', { videoId });
  const id = (find(r, 'watchNextTabbedResultsRenderer')?.tabs || []).map(t => t.tabRenderer?.endpoint?.browseEndpoint?.browseId).find(b => b?.startsWith('MPLY'));
  const words = id && runs(find(await load('/browse', { browseId: id }), 'musicDescriptionShelfRenderer')?.description);
  if (!words) return 'No lyrics for this song';
  lines(p, words);
}
const stillThere = () => { const b = document.querySelector('ytmusic-you-there-renderer button'); return b?.offsetParent ? b : null; };
// The page sometimes loads the next song and leaves it paused. Then it is asked again, twice at most.
let moves = 0;
function move(how) {
  const n = ++moves, still = latest();
  player()?.[how]();
  for (const ms of [2500, 6000]) setTimeout(() => {
    if (n !== moves || !still() || playing() || video()?.ended || player()?.classList.contains('ad-showing')) return;
    send('log', `the song after the skip does not play after ${ms} ms: once more`);
    if (ms > 2500) player()?.pauseVideo?.(); // as switching the station off and on does
    service.resume();
  }, ms);
}
service = {
  name: 'YouTube Music',
  async ready() {
    // A song that was still loading when the pause came would start after it.
    for (const n of ['play', 'playing']) document.addEventListener(n, () => { if (!wanted && Date.now() - stopped < 10000) player()?.pauseVideo?.(); }, true);
    for (let i = 0; i < 150 && !app()?.networkManager?.fetch; i++) await sleep(100);
  },
  signedIn,
  now() {
    const p = player();
    if (!p?.getPlayerState) return null;
    const data = p.getVideoData?.() || {}, meta = navigator.mediaSession.metadata, v = video();
    // While an ad runs, the page's media details are the ad's, so the song's own are used.
    const ad = p.classList.contains('ad-showing'), id = data.video_id || '', t = Date.now();
    if (id !== details.id) details = { id, at: t, old: details.last };
    if (ad) Object.assign(details, { old: meta, at: t });
    details.last = meta;
    const own = !ad && p.getDuration?.() && (meta !== details.old || t - details.at > 5000) && meta;
    // The queue knows the next song before the player has loaded it.
    const next = id && !own && !ad ? queue().find(i => i.vid === id) : null;
    return { playing: playing(), ad, pos: p.getCurrentTime?.(), dur: p.getDuration?.(), id,
      liked: isLiked(),
      title: (own && meta.title) || data.title || next?.title, artist: (own && meta.artist) || data.author || next?.artist,
      art: ((own ? meta.artwork?.at(-1)?.src : next?.art) || '').replace(/=w\d+-h\d+/, '=w160-h160'),
      shuffle: bar()?.shuffleOn ?? queued()?.shuffleEnabled, repeat: Math.max(0, ['NONE', 'ALL', 'ONE'].indexOf(bar()?.repeatMode ?? queued()?.repeatMode)),
      debug: `muted ${p.isMuted?.() ? 1 : 0} ${document.visibilityState} media ${(v?.currentTime || 0).toFixed(1)} ready ${v?.readyState ?? -1}` };
  },
  remember: id => kept.set('last', id + ' ' + (new URLSearchParams(location.search).get('list') || '')),
  isNow: i => i.now ?? (!!i.vid && i.vid === track),
  volume: () => player()?.getVolume?.() ?? null,
  setVolume: v => { const p = player(); if (kept.get('volume') !== null) p?.unMute?.(); p?.setVolume?.(v); },
  toggle: () => { if (!playing() || !player()?.getVideoData?.()?.video_id) return commands.resume(); stop(); return service.pause(); },
  next: () => move('nextVideo'),
  prev: () => move('previousVideo'),
  seekBy: s => { const p = player(); p?.seekTo(Math.max(0, p.getCurrentTime() + s), true); },
  like() {
    if (!signedIn()) return told('Sign in to like songs');
    const b = likeButton();
    if (!b) return told('Play a song first');
    const was = isLiked();
    b.click();
    told(was ? 'No longer in your likes' : 'Added to your likes');
  },
  shuffle: () => flip('onShuffleButtonClick', mini(0)),
  repeat: () => flip('onRepeatButtonClick', mini(-1)),
  pause: () => { stopped = Date.now(); return player()?.pauseVideo?.(); },
  async resume() {
    const p = player(), ask = stillThere(), still = latest(); // what is chosen while this waits goes first
    if (p?.isMuted?.()) p.unMute();
    if (ask) return ask.click();
    if (p?.getVideoData?.()?.video_id) { if (!playing()) p.playVideo(); return; }
    // Nothing yet: the song from last time, or the first thing on Home.
    const [v, l] = (kept.get('last') || '').split(' ');
    for (let i = 0; i < 40 && !app()?.networkManager?.fetch; i++) await sleep(250);
    if (v) { if (still()) go({ watchEndpoint: { videoId: v, playlistId: l || 'RDAMVM' + v } }); return; }
    const found = collect((await load('/browse', { browseId: 'FEmusic_home' })).contents, []).find(i => i.play);
    if (found && still()) play(found.play);
  },
  async home(p) { const r = await load('/browse', { browseId: 'FEmusic_home' }); collect(r.contents, p.items); more(p, token(r.contents)); p.parts = 2; return p.items.length ? '' : 'Nothing to show'; },
  async library(p) {
    p.items.push(place('Liked songs', 'VLLM', 'Songs you gave a like'), place('Songs', 'FEmusic_liked_videos', 'Saved in your library'), place('Albums', 'FEmusic_liked_albums', 'Saved in your library'),
      place('Artists', 'FEmusic_library_corpus_track_artists', 'In your library'), place('History', 'FEmusic_history', 'What you played'));
    const r = await load('/browse', { browseId: 'FEmusic_liked_playlists' });
    for (const i of collect(r.contents, [])) if (i.open?.browseEndpoint?.browseId !== 'VLLM') p.items.push(i);
    more(p, token(r.contents));
  },
  queue,
  results,
  browse,
  start(it) {
    const button = it.el?.isConnected && it.el.querySelector('ytmusic-play-button-renderer');
    if (button) return button.click();
    play(it.play);
  },
  nowItem: () => queue().find(i => i.now),
  offers(it) {
    const out = offers(it.offers);
    if (it.el && !service.isNow(it)) out.push({ title: 'Remove from queue', goes: () => {
      const at = queue().findIndex(q => q.el === it.el);
      if (at >= 0) queueStore()?.dispatch({ type: 'REMOVE_ITEM', payload: at });
      told('Removed'); back(); setTimeout(requeue, 300);
    } });
    if (it.vid) out.push({ title: 'Lyrics', goes: () => { tabs[view].pop(); push(view, it.title, l => lyrics(l, it.vid)); } });
    return out;
  },
};
run();
