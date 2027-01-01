/* A mock board for trying the settings page in a browser. Loaded before app.js; it answers /api/* and /cmd in memory.
   ?mock=refuse    every settings change is refused (400)
   ?mock=savefail  every settings change and reset fails to save (500)
   ?mock=offline   the board stops answering after 6 s and comes back 20 s later
   ?mock=empty     a new board: no teams, the Amerks not offered
   ?mock=full      six teams
   ?mock=locked    the Amerks not offered (Bills and Sabres)
   ?mock=unknown   a saved team this version does not know
   It also pretends to be the relay's ZIP lookup: 10001 is found, 00000 does not answer, any other (99999) is unknown.
   In the console, mockBoard.offline = true or false unplugs and replugs it. mockBoard.game = true is a game in
   progress, mockBoard.manual = true is + / - on the test page, mockBoard.noClock = true a board without the time,
   mockBoard.lookupMs a slower lookup. */
(function () {
'use strict';
var mode = new URLSearchParams(location.search).get('mock');
var board = window.mockBoard = { offline: false, game: false, manual: false, noClock: false, log: [], lookups: [], lookupMs: 80,
  ahl: mode !== 'locked' && mode !== 'empty' };
var realFetch = window.fetch.bind(window);
var RELAY = 'https://relay.invalid';   // never reached: the lookup is answered here
var knownIds = [];   // from the same list the page reads
var catalog = realFetch('../data/teams.json').then(function (r) { return r.json(); })
  .then(function (list) { knownIds = list.map(function (t) { return t.id; }); })
  .catch(function () {});   // without the list the mock knows no team; the other settings still work
var STARTS = {
  empty: [],
  full: ['ahl.roc', 'nfl.buf', 'nhl.buf', 'nhl.chi', 'nhl.vgk', 'nhl.cbj'],
  locked: ['nfl.buf', 'nhl.buf'],
  unknown: ['nhl.buf', 'nhl.xyz', 'nfl.buf']
};
var t0 = Date.now();
if (mode === 'offline') {
  setTimeout(function () { board.offline = true; }, 6000);
  setTimeout(function () { board.offline = false; }, 26000);
}

var ZONES = [
  { id: 'America/New_York', label: 'Eastern' }, { id: 'America/Chicago', label: 'Central' },
  { id: 'America/Denver', label: 'Mountain' }, { id: 'America/Phoenix', label: 'Arizona' },
  { id: 'America/Los_Angeles', label: 'Pacific' }, { id: 'America/Anchorage', label: 'Alaska' },
  { id: 'Pacific/Honolulu', label: 'Hawaii' }
];
function noPlace() { return { zip: '', name: '', lat: 0, lon: 0 }; }
// "place" changes only as a whole, as the board holds it (model/settings.cpp). null = refused.
function placeOf(p) {
  if (!p || typeof p !== 'object' || typeof p.zip !== 'string' || p.name === undefined || p.lat === undefined || p.lon === undefined) return null;
  if (!p.zip) return noPlace();
  function degrees(v, max) { return typeof v === 'number' && v >= -max && v <= max; }
  if (!/^[0-9]{5}$/.test(p.zip) || typeof p.name !== 'string' || !/^[ -~]{1,40}$/.test(p.name) ||
      !degrees(p.lat, 90) || !degrees(p.lon, 180)) return null;
  return { zip: p.zip, name: p.name, lat: Math.round(p.lat * 100) / 100, lon: Math.round(p.lon * 100) / 100 };
}
function defaults() {
  return { v: 1, brightness: { day: 90, night: 33, dayStart: '07:00', nightStart: '22:00', stayBright: true },
    clock: { tz: 'America/New_York' }, system: { name: 'sports-board' }, page: { theme: 'black-orange' },
    weather: { show: true }, sky: { show: true }, alerts: { show: true },
    sound: { on: false, vol: 40, quietStart: '22:00', quietEnd: '08:00', own: true }, place: noPlace(), teams: { list: [] } };
}
var settings = defaults();
settings.teams.list = (STARTS[mode] || ['ahl.roc', 'nfl.buf', 'nhl.buf']).map(function (id) { return { id: id, on: true }; });
var previewPct = 0, previewUntil = 0;
var held = '', heldAt = 0;   // "use this now": 'day' or 'night', as the board keeps it

function pct(v) { return Number.isInteger(v) && v >= 10 && v <= 100; }
function time(v) { return typeof v === 'string' && /^([01]\d|2[0-3]):[0-5]\d$/.test(v); }
var RULES = {
  'brightness.day': [pct, 'Day brightness must be from 10 to 100.'],
  'brightness.night': [pct, 'Night brightness must be from 10 to 100.'],
  'brightness.dayStart': [time, 'Use a time like 7:00 AM.'],
  'brightness.nightStart': [time, 'Use a time like 10:00 PM.'],
  'brightness.stayBright': [function (v) { return typeof v === 'boolean'; }, 'This must be on or off.'],
  'weather.show': [function (v) { return typeof v === 'boolean'; }, 'This setting can only be on or off.'],
  'sky.show': [function (v) { return typeof v === 'boolean'; }, 'This setting can only be on or off.'],
  'alerts.show': [function (v) { return typeof v === 'boolean'; }, 'This setting can only be on or off.'],
  'sound.on': [function (v) { return typeof v === 'boolean'; }, 'This setting can only be on or off.'],
  'sound.own': [function (v) { return typeof v === 'boolean'; }, 'This setting can only be on or off.'],
  'sound.vol': [pct, 'Volume must be a whole number from 10 to 100.'],
  'sound.quietStart': [time, 'Enter the time as HH:MM, from 00:00 to 23:59.'],
  'sound.quietEnd': [time, 'Enter the time as HH:MM, from 00:00 to 23:59.'],
  'clock.tz': [function (v) { return ZONES.some(function (z) { return z.id === v; }); }, 'Pick a time zone from the list.'],
  'system.name': [function (v) { return typeof v === 'string' && /^[a-z0-9]([a-z0-9-]{0,22}[a-z0-9])?$/.test(v.toLowerCase()); },
    'Use letters, numbers and dashes, up to 24. It cannot start or end with a dash.'],
  'page.theme': [function (v) { return typeof v === 'string' && /^[a-z0-9]([a-z0-9-]{0,22}[a-z0-9])?$/.test(v.toLowerCase()); },
    'Pick page colors from the list.']
};
// As the board refuses a team list (model/settings.cpp, same texts); '' = fine.
var UNREADABLE = 'The board could not read that change.';
function teamsError(list) {
  if (!Array.isArray(list)) return UNREADABLE;
  if (list.length > 6) return 'The board can follow up to 6 teams.';
  var saved = settings.teams.list.map(function (e) { return e.id; }), seen = [];
  for (var i = 0; i < list.length; i++) {
    var e = list[i];
    if (!e || typeof e.id !== 'string' || !e.id || (e.on !== undefined && typeof e.on !== 'boolean')) return UNREADABLE;
    if (seen.indexOf(e.id) >= 0) return 'That team is on the list twice.';
    seen.push(e.id);
    if (saved.indexOf(e.id) >= 0) continue;   // saved already: a newer version's team, or the Amerks on a locked board
    if (knownIds.indexOf(e.id) < 0) return 'The board does not know that team.';
    if (e.id === 'ahl.roc' && !board.ahl) return 'The Rochester Americans are not offered on this board.';
  }
  return '';
}
function patch(body) {
  var next = JSON.parse(JSON.stringify(settings)), bad = null;
  Object.keys(body).forEach(function (sec) {
    var part = body[sec];
    if (sec === 'place') {
      var place = placeOf(part);
      if (place && mode !== 'refuse') next.place = place;
      else if (!bad) bad = { key: 'place.zip', error: place ? 'The board refused this change (mock).' : 'Enter a 5-digit ZIP code.' };
      return;
    }
    if (sec === 'teams' && (!part || typeof part !== 'object' || Array.isArray(part))) {
      if (!bad) bad = { key: 'teams.list', error: UNREADABLE };
      return;
    }
    if (!part || typeof part !== 'object') { next[sec] = part; return; }
    next[sec] = next[sec] || {};
    Object.keys(part).forEach(function (k) {
      var key = sec + '.' + k, rule = RULES[key], v = part[k];
      var error = key === 'teams.list' ? teamsError(v) : rule && !rule[0](v) ? rule[1] : '';
      if (mode === 'refuse' && (rule || key === 'teams.list')) error = 'The board refused this change (mock).';
      if (!bad && error) bad = { key: key, error: error };
      next[sec][k] = (key === 'system.name' || key === 'page.theme') && typeof v === 'string' ? v.toLowerCase() : v;
    });
  });
  if (bad) return reply(400, bad);
  if (mode === 'savefail') return reply(500, { error: 'The board could not save that. Nothing was changed.' });
  next.teams.list.forEach(function (e) { if (e.on === undefined) e.on = true; });
  settings = next;
  return reply(200, settings);
}

/* ---------- the picture: the clock card, at the brightness in use ---------- */
/* Glyph rows as numbers, then "/width". Taken from tools/mockups/font_big.py. */
var B8 = {" ":"0,0,0,0,0,0,0,0/3","A":"14,31,27,31,31,27,27,27/5","B":"30,31,27,30,31,27,31,30/5","E":"31,31,24,30,30,24,31,31/5","G":"15,31,24,27,27,27,31,15/5","I":"15,15,6,6,6,6,15,15/4","K":"27,27,30,28,28,30,27,27/5","L":"24,24,24,24,24,24,31,31/5","M":"99,119,127,107,99,99,99,99/7","O":"14,31,27,27,27,27,31,14/5","P":"30,31,27,31,30,24,24,24/5","R":"30,31,27,31,30,27,27,27/5","S":"15,31,24,30,15,3,31,30/5"};
var B12 = {"0":"127,127,99,99,99,99,99,99,99,99,127,127/7","1":"24,120,120,24,24,24,24,24,24,24,126,126/7","2":"127,127,3,3,3,127,127,96,96,96,127,127/7","3":"127,127,3,3,3,127,127,3,3,3,127,127/7","4":"99,99,99,99,99,127,127,3,3,3,3,3/7","5":"127,127,96,96,96,127,127,3,3,3,127,127/7","6":"127,127,96,96,96,127,127,99,99,99,127,127/7","7":"127,127,3,3,3,3,3,3,3,3,3,3/7","8":"127,127,99,99,99,127,127,99,99,99,127,127/7","9":"127,127,99,99,99,127,127,3,3,3,127,127/7",":":"0,0,3,3,0,0,0,0,3,3,0,0/2"};
var BLUE = [0, 72, 235], GOLD = [255, 180, 0], RED = [235, 20, 45], WHITE = [235, 235, 235], YELLOW = [255, 205, 0];
var CARDS = [['SABRES', GOLD, BLUE, GOLD], ['BILLS', BLUE, RED, BLUE], ['AMERKS', RED, BLUE, RED]];

function glyph(font, ch) { var p = font[ch].split('/'); return { rows: p[0].split(','), w: Number(p[1]) }; }
function width(font, s) { return s.split('').reduce(function (w, c) { return w + glyph(font, c).w + 1; }, -1); }
function minutes(hhmm) { return Number(hhmm.slice(0, 2)) * 60 + Number(hhmm.slice(3)); }

/* ---------- the brightness in use (model/brightness.cpp) ---------- */
function zoneClock() {
  var f = new Intl.DateTimeFormat('en-US', { timeZone: settings.clock.tz, hour: 'numeric', minute: '2-digit', hourCycle: 'h23' });
  return function (ms) {
    var p = {};
    f.formatToParts(new Date(ms)).forEach(function (x) { p[x.type] = Number(x.value); });
    return { hour: p.hour, minute: p.minute };
  };
}
// The first whole minute after `after` (ms) at which the board's clock reaches `target`.
function nextTimeOfDay(after, target) {
  var clock = zoneClock(), t = Math.floor(after / 60000) * 60000, c = clock(t), prev = c.hour * 60 + c.minute;
  for (var i = 0; i < 3000; i++) {
    t += 60000;
    c = clock(t);
    var now = c.hour * 60 + c.minute, step = (now - prev + 1440) % 1440, gap = (target - prev + 1440) % 1440 || 1440;
    if (step <= 120 && gap <= step) return t;   // a bigger "step" is the fall change going back an hour
    prev = now;
  }
  return after;
}
function brightness() {
  var b = settings.brightness, clock = zoneClock()(Date.now()), now = clock.hour * 60 + clock.minute;
  var from = minutes(b.dayStart), to = minutes(b.nightStart);
  var day = board.noClock || from === to || (from < to ? now >= from && now < to : now >= from || now < to);
  var use = day ? 'day' : 'night', why = 'schedule', until = 0;
  if (!day && board.game && b.stayBright) { use = 'day'; why = 'game'; }
  if (held) {
    var end = nextTimeOfDay(heldAt, held === 'night' ? from : to);
    if (Date.now() >= end) held = '';
    else { use = held; why = 'hold'; until = Math.round(end / 1000); }
  }
  return { use: use, pct: b[use], why: board.manual ? 'manual' : why, until: until };
}
function frame() {
  var buf = new ArrayBuffer(4096), view = new DataView(buf);
  var parts = zoneClock()(Date.now());
  var level = (Date.now() < previewUntil ? previewPct : brightness().pct) / 100;
  function set(x, y, c) {
    var r = Math.round(c[0] * level) >> 3, g = Math.round(c[1] * level) >> 2, bl = Math.round(c[2] * level) >> 3;
    view.setUint16((y * 64 + x) * 2, r << 11 | g << 5 | bl, true);
  }
  function text(font, s, x, y, c) {
    s.split('').forEach(function (ch) {
      var g = glyph(font, ch);
      g.rows.forEach(function (row, gy) {
        for (var gx = 0; gx < g.w; gx++) if (row >> (g.w - 1 - gx) & 1) set(x + gx, y + gy, c);
      });
      x += g.w + 1;
    });
  }
  var card = CARDS[Math.floor((Date.now() - t0) / 10000) % CARDS.length];
  var x = 32 - (width(B8, 'GO ' + card[0]) >> 1);
  text(B8, 'GO', x, 3, card[1]);
  text(B8, card[0], x + width(B8, 'GO ') + 1, 3, card[1]);
  for (var i = 0; i < 64; i++) { set(i, 13, card[i < 32 ? 2 : 3]); set(i, 14, card[i < 32 ? 2 : 3]); }
  var clock = (parts.hour % 12 || 12) + ':' + String(parts.minute).padStart(2, '0');
  var ampm = parts.hour < 12 ? 'AM' : 'PM';
  x = 32 - ((width(B12, clock) + 3 + width(B8, ampm)) >> 1);
  text(B12, clock, x, 18, WHITE);
  text(B8, ampm, x + width(B12, clock) + 3, 22, YELLOW);
  return buf;
}

/* ---------- the API ---------- */
function reply(status, body) {
  if (status === 204) return new Response(null, { status: status });
  return new Response(body instanceof ArrayBuffer ? body : JSON.stringify(body), { status: status,
    headers: { 'Content-Type': body instanceof ArrayBuffer ? 'application/octet-stream' : 'application/json' } });
}
function handle(method, path, opt) {
  var body = {};
  if (path === '/cmd') {   // the sound tests; makes no sound here, see mockBoard.log
    var ok = method === 'POST' && /^c=N%20(td|fg|goal|win)$/.test(opt.body || '');
    return ok ? reply(204) : reply(400, { error: 'not allowed from the web' });
  }
  if (method === 'POST') {
    if (!/^application\/json/.test((opt.headers || {})['Content-Type'] || '')) return reply(415, { error: 'Send JSON.' });
    if ((opt.body || '').length > 3000) return reply(413, { error: 'That is too much to save.' });
    try { body = JSON.parse(opt.body); } catch (e) { return reply(400, { error: 'That was not valid.' }); }
  }
  switch (method + ' ' + path) {
    case 'GET /api/settings': return reply(200, settings);
    case 'POST /api/settings': return patch(body);
    case 'POST /api/settings/reset':
      if (mode === 'savefail') return reply(500, { error: 'The board could not save that. Nothing was changed.' });
      settings = defaults();
      held = '';
      return reply(200, settings);
    case 'POST /api/brightness-preview':
      previewPct = Math.min(100, Math.max(10, Number(body.pct) || 10));
      previewUntil = Date.now() + 5000;
      return reply(204);
    case 'POST /api/brightness-hold':
      if (['day', 'night', 'schedule'].indexOf(body.use) < 0) return reply(400, { error: 'Pick day, night or schedule.', key: 'use' });
      if (body.use !== 'schedule' && board.noClock) return reply(409, { error: 'The board does not know the time yet. Try again in a minute.' });
      held = body.use === 'schedule' ? '' : body.use;
      heldAt = Date.now();
      return reply(200, brightness());
    case 'POST /api/update-check': return reply(202, {});
    case 'GET /api/status': return reply(200, { version: '0.1.0', channel: 'beta', name: settings.system.name, ip: '192.168.100.100',
      rssi: -58, uptimeS: 93784 + Math.round((Date.now() - t0) / 1000), safeMode: false, updating: false, relay: RELAY,
      time: board.noClock ? 0 : Math.floor(Date.now() / 1000), zones: ZONES, brightness: brightness(), ahl: board.ahl, ownSounds: mode === 'own' });
    case 'GET /api/frame': return reply(200, frame());
  }
  return reply(404, { error: 'Not found.' });
}
// The relay's GET /v2/place.
function lookUp(url) {
  var zip = url.slice(url.indexOf('zip=') + 4);
  board.lookups.push(zip);
  return new Promise(function (resolve, reject) {
    setTimeout(function () {
      if (zip === '00000') return reject(new TypeError('Failed to fetch'));
      if (zip === '10001') return resolve(reply(200, { v: 1, zip: zip, name: 'New York, NY', lat: 40.71, lon: -74.01 }));
      resolve(reply(404, { error: 'No town found for that ZIP code.' }));
    }, board.lookupMs);
  });
}
window.fetch = function (path, opt) {
  if (String(path).indexOf(RELAY + '/v2/place?') === 0) return lookUp(String(path));
  var teams = String(path) === '/teams.json';   // the board serves it at the root; here it is in data/
  if (!teams && String(path).indexOf('/api/') !== 0 && path !== '/cmd') return realFetch(path, opt);
  opt = opt || {};
  var method = opt.method || 'GET';
  return new Promise(function (resolve, reject) {
    setTimeout(function () {
      if (board.offline) return reject(new TypeError('Failed to fetch'));
      if (teams) return resolve(realFetch('../data/teams.json'));
      if (method === 'POST') board.log.push({ at: Date.now(), path: path, body: opt.body });
      catalog.then(function () { resolve(handle(method, path, opt)); });
    }, 80);
  });
};
})();
