// Runs after core.js inside the official music.apple.com page, and talks to the
// page's own MusicKit, the way the page does. Without a subscription MusicKit
// itself plays previews; nothing here changes that.
if (location.hostname !== 'music.apple.com') return;
let kit, here;
const there = new Promise(r => here = r); // MusicKit is there: what is asked before that waits for it
const store = () => kit.storefrontId || location.pathname.split('/')[1] || 'us';
const catalog = path => () => `/v1/catalog/${store()}/${path}`; // the country is known once MusicKit is there
const get = async (path, params) => { await there; return (await kit.api.music(typeof path === 'function' ? path() : path, params)).data; };
const change = (path, method, body) => kit.api.music(path, {}, { fetchOptions: { method, ...(body && { body: JSON.stringify(body) }) } });
const STUCK = [6, 8, 9]; // seeking, waiting, stalled: it goes on by itself, so it counts as playing
const playing = () => !!kit && (!!kit.isPlaying || STUCK.includes(kit.playbackState));
const signedIn = () => !!kit?.isAuthorized;
const KINDS = { songs: 'Song', albums: 'Album', playlists: 'Playlist', artists: 'Artist', stations: 'Station' };
const minutes = ms => ms > 0 ? Math.floor(ms / 60000) + ':' + String(Math.floor(ms / 1000) % 60).padStart(2, '0') : '';
const songId = r => r.attributes?.playParams?.catalogId || r.id;

function item(r) {
  const a = r?.attributes, kind = r?.type?.replace('library-', '');
  if (!a?.name || !KINDS[kind]) return null;
  const it = { title: a.name, id: r.id, type: r.type, menu: kind !== 'artists' };
  if (kind === 'songs') { it.sub = [a.artistName, minutes(a.durationInMillis)].filter(Boolean).join(' \u2022 '); it.play = songId(r); it.catalog = songId(r); it.can = !!a.playParams || !!a.previews?.length; }
  else if (kind === 'stations') { it.sub = KINDS[kind]; it.play = r.id; it.menu = false; }
  else { it.sub = [KINDS[kind], a.artistName || a.curatorName].filter(Boolean).join(' \u2022 '); it.open = { type: r.type, id: r.id }; }
  return it;
}
const add = (p, rows) => { for (const r of rows || []) { const i = item(r); if (i) p.items.push(i); } return p.items.length; };
function more(p, first) { // Apple gives the address of the next part
  let next = first;
  if (next) p.more = async () => { const d = await get(next); add(p, d.data); return next = d.next; };
}
async function listOf(p, path, params) {
  const d = await get(path, params);
  add(p, d.data);
  more(p, d.next);
  return p.items.length ? '' : 'Nothing here';
}
const mine = (title, path, sub) => ({ title, sub, goes: () => push(LIBRARY, title, p => listOf(p, '/v1/me/library/' + path, { limit: 100 })) });

async function browse(p, { type, id }) {
  const own = type.startsWith('library-'), kind = type.replace('library-', '');
  const root = rest => own ? '/v1/me/library/' + kind + rest : catalog(kind + rest);
  if (kind === 'artists' && !own) {
    const r = (await get(root('/' + id), { views: 'top-songs,full-albums,singles' })).data[0];
    p.head = r.attributes.name;
    for (const v of ['top-songs', 'full-albums', 'singles']) add(p, r.views?.[v]?.data);
    return p.items.length ? '' : 'Nothing here';
  }
  if (kind === 'artists') return listOf(p, root(`/${id}/albums`), { limit: 100 });
  const d = await get(root(`/${id}/tracks`), { limit: 100 });
  const all = { [kind.slice(0, -1)]: id };
  if (d.data?.length) {
    p.items.push({ title: 'Play all', sub: '', all });
    if (d.data.length > 1) p.items.push({ title: 'Shuffle play', sub: 'In a random order', all, shuffled: true });
  }
  const from = p.items.length;
  add(p, d.data);
  p.items.slice(from).forEach((it, n) => { it.all = all; it.at = n; });
  let next = d.next;
  if (next) p.more = async () => {
    const d = await get(next), was = p.items.length;
    add(p, d.data);
    p.items.slice(was).forEach((it, n) => { it.all = all; it.at = was - from + n; });
    return next = d.next;
  };
  return p.items.length ? '' : 'Nothing here';
}

const REPEAT = [0, 2, 1]; // ours: off, all, one. MusicKit's: none 0, one 1, all 2
let liked = { id: '', on: false };
async function lookUpLike(id) { // asked once a song
  liked = { id, on: false };
  if (!signedIn() || !id) return;
  try { const d = await get(`/v1/me/ratings/songs/${id}`); if (liked.id === id) { liked.on = d.data?.[0]?.attributes?.value === 1; report(); } } catch { } // no rating is an error there
}
const nowId = () => { const n = kit.nowPlayingItem; return n ? String(n.attributes?.playParams?.catalogId || n.id || '') : ''; };
const from = m => ({ title: m.attributes?.name || m.title, sub: m.attributes?.artistName || m.artistName, catalog: m.attributes?.playParams?.catalogId || m.id, id: m.id, type: 'songs', menu: true });

async function begin(still) { // not if it was paused, or something else chosen, while the songs loaded
  if (!still()) return;
  await kit.play();
  if (!wanted) await kit.pause();
}

service = {
  name: 'Apple Music',
  async ready() {
    for (let i = 0; i < 300 && !kit; i++) { try { kit = window.MusicKit?.getInstance?.(); } catch { } if (!kit) await sleep(100); }
    if (!kit) throw new Error('MusicKit is not there');
    here();
    for (const e of ['playbackStateDidChange', 'nowPlayingItemDidChange', 'queueItemsDidChange', 'shuffleModeDidChange', 'repeatModeDidChange'])
      kit.addEventListener(e, () => setTimeout(report, 60));
    kit.addEventListener('authorizationStatusDidChange', () => send('ready', signedIn() ? 1 : 0));
    let last = 0;
    kit.addEventListener('playbackTimeDidChange', () => { const t = Date.now(); if (t - last > 3000) { last = t; report(); } });
  },
  signedIn,
  signIn: () => signedIn() || kit.authorize(),
  why: e => e?.plain || (/subscription|CONTENT_RESTRICTED|AUTHORIZATION|ACCESS_DENIED/i.test(String(e?.errorCode || e?.name || e?.message)) ? 'This needs an Apple Music subscription' : ''),
  now() {
    if (!kit) return null;
    const n = kit.nowPlayingItem, a = n?.attributes || {}, id = nowId();
    if (id !== liked.id) lookUpLike(id);
    const dur = kit.currentPlaybackDuration || 0;
    return { playing: playing(), pos: kit.currentPlaybackTime, dur, id, title: a.name || n?.title, artist: a.artistName || n?.artistName,
      art: (a.artwork?.url || n?.artworkURL || '').replace('{w}', 160).replace('{h}', 160).replace('{c}', 'bb').replace('{f}', 'jpg'),
      liked: liked.on, shuffle: kit.shuffleMode === 1, repeat: Math.max(0, REPEAT.indexOf(kit.repeatMode)),
      preview: !!n && dur > 0 && dur * 1000 < a.durationInMillis - 5000, debug: 'state ' + kit.playbackState };
  },
  remember: id => kept.set('last', id),
  isNow: i => i.now ?? (!!i.catalog && String(i.catalog) === track),
  volume: () => Math.round((kit?.volume ?? 1) * 100),
  setVolume: v => { if (kit) kit.volume = v / 100; },
  toggle: () => { if (!playing()) return commands.resume(); stop(); return kit.pause(); },
  next: () => kit?.skipToNextItem(),
  prev: () => kit?.currentPlaybackTime > 4 ? kit.seekToTime(0) : kit?.skipToPreviousItem(),
  seekBy: s => kit.seekToTime(Math.max(0, Math.min(kit.currentPlaybackTime + s, (kit.currentPlaybackDuration || 1e9) - 1))),
  async like() {
    const id = nowId();
    if (!id) return;
    if (!signedIn()) return told('Sign in to like songs');
    const on = !liked.on;
    await change(`/v1/me/ratings/songs/${id}`, on ? 'PUT' : 'DELETE', on && { type: 'rating', attributes: { value: 1 } });
    liked = { id, on };
    told(on ? 'Added to your favourites' : 'No longer a favourite');
  },
  shuffle: () => { kit.shuffleMode = kit.shuffleMode === 1 ? 0 : 1; },
  repeat: () => { kit.repeatMode = REPEAT[(REPEAT.indexOf(kit.repeatMode) + 1) % 3]; },
  pause: () => kit?.pause(),
  async resume() {
    const still = latest();
    await there;
    if (!still()) return; // paused while MusicKit still came
    if (kit.nowPlayingItem) return playing() ? undefined : begin(still);
    const last = kept.get('last');
    if (last) { try { await kit.setQueue({ song: last }); return await begin(still); } catch (e) { log(e); } }
    const top = (await get(catalog('charts'), { types: 'songs', limit: 25 })).results.songs?.[0]?.data || [];
    if (!top.length || !still()) return;
    await kit.setQueue({ songs: top.map(s => s.id) });
    await begin(still);
  },
  async home(p) {
    if (signedIn()) {
      try { for (const g of (await get('/v1/me/recommendations', { limit: 10 })).data || []) add(p, g.relationships?.contents?.data); } catch (e) { log(e); }
      if (p.items.length) return;
    }
    const r = (await get(catalog('charts'), { types: 'playlists,songs,albums', limit: 20 })).results;
    for (const k of ['playlists', 'songs', 'albums']) for (const c of r[k] || []) add(p, c.data);
    return p.items.length ? '' : 'Nothing to show';
  },
  async library(p) {
    p.items.push(mine('Songs', 'songs', 'Saved in your library'), mine('Albums', 'albums', 'Saved in your library'), mine('Artists', 'artists', 'In your library'),
      { title: 'Recently played', sub: 'What you played', goes: () => push(LIBRARY, 'Recently played', q => listOf(q, '/v1/me/recent/played', { limit: 10 })) });
    const d = await get('/v1/me/library/playlists', { limit: 100 });
    add(p, d.data);
    more(p, d.next);
  },
  queue: () => (kit?.queue?.items || []).slice(0, MOST).map((m, n) => ({ ...from(m), index: n, now: n === kit.queue.position })),
  async results(p, term, only) {
    const kinds = only || 'songs,albums,artists,playlists';
    const r = (await get(catalog('search'), { term, types: kinds, limit: 25 })).results || {};
    for (const k of kinds.split(',')) add(p, only ? r[k]?.data : (r[k]?.data || []).slice(0, k === 'songs' ? 12 : 5));
    if (!p.items.length) return 'No results';
    if (!only) for (const k of kinds.split(',')) p.items.push({ title: KINDS[k] + 's', sub: 'See only these', goes: () => push(SEARCH, KINDS[k] + 's', q => service.results(q, term, k)) });
  },
  browse,
  async start(it, p) {
    const still = latest();
    await there;
    if (!still()) return;
    if (it.index !== undefined) return kit.changeToMediaAtIndex(it.index);
    if (it.shuffled) { kit.shuffleMode = 1; await kit.setQueue(it.all); }
    else if (it.all) { if (!it.at) kit.shuffleMode = 0; await kit.setQueue({ ...it.all, ...(it.at && { startWith: it.at }) }); }
    else if (it.type === 'stations') await kit.setQueue({ station: it.id });
    else { // a song among others: the songs after it follow
      const songs = (p?.items || [it]).filter(i => i.type?.endsWith('songs') && i.can !== false), at = songs.indexOf(it);
      if (at < 0) throw Object.assign(new Error('not playable'), { plain: 'Apple Music does not have this song here' });
      await kit.setQueue({ songs: songs.slice(at).map(i => i.play) });
    }
    await begin(still);
  },
  nowItem: () => kit?.nowPlayingItem && from(kit.nowPlayingItem),
  offers(it) {
    const kind = it.type.replace('library-', '').slice(0, -1), what = { [kind]: kind === 'song' ? it.catalog : it.id }, out = [];
    out.push({ title: 'Play next', goes: () => act(() => kit.playNext(what), 'Plays next') }, { title: 'Add to queue', goes: () => act(() => kit.playLater(what), 'Added to the queue') });
    if (kind !== 'song') return out;
    out.push({ title: 'Go to artist', goes: async () => {
      const r = (await get(catalog(`songs/${it.catalog}`), { include: 'artists,albums' })).data[0], a = r.relationships?.artists?.data?.[0];
      if (!a) return told('No artist page');
      tabs[view].pop(); push(view, '', p => browse(p, { type: 'artists', id: a.id }));
    } }, { title: 'Go to album', goes: async () => {
      const r = (await get(catalog(`songs/${it.catalog}`), { include: 'albums' })).data[0], a = r.relationships?.albums?.data?.[0];
      if (!a) return told('No album page');
      tabs[view].pop(); push(view, a.attributes?.name || '', p => browse(p, { type: 'albums', id: a.id }));
    } });
    if (signedIn()) out.push(
      { title: 'Add to library', goes: () => act(() => change('/v1/me/library?ids[songs]=' + it.catalog, 'POST'), 'Library changed') },
      { title: 'Save to playlist', goes: () => push(view, 'Save to playlist', async p => {
        for (const l of (await get('/v1/me/library/playlists', { limit: 100 })).data || []) if (l.attributes?.canEdit) p.items.push({ title: l.attributes.name, goes: () =>
          act(() => change(`/v1/me/library/playlists/${l.id}/tracks`, 'POST', { data: [{ id: it.catalog, type: 'songs' }] }), 'Saved to ' + l.attributes.name, 2) });
        return p.items.length ? '' : 'You have no playlists of your own yet';
      }) });
    return out;
  },
};
run();
