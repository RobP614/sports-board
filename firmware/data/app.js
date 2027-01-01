/* Sports Board settings page. Plain JavaScript; talks to the board's own /api, and to the relay for ZIP codes. */
(function () {
'use strict';

function $(id) { return document.getElementById(id); }
function noop() {}

/* ---------- board connection ---------- */
var fails = 0;
function setReach(ok, now) {
  var was = fails >= 2;
  fails = ok ? 0 : (now ? 2 : fails + 1);
  $('offline').hidden = fails < 2;
  holdButtons();
  hearButtons();
  if (ok && was) refresh();
}
// Resolves {ok, status, data}; rejects when the board does not answer. A POST sends JSON, as the board's /api requires;
// a text body goes out as a form (only /cmd takes one).
function api(method, path, body, raw) {
  var opt = { method: method, cache: 'no-store' }, timer;
  if (method === 'POST') {
    var form = typeof body === 'string';
    opt.headers = { 'Content-Type': form ? 'application/x-www-form-urlencoded' : 'application/json' };
    opt.body = form ? body : JSON.stringify(body || {});
  }
  if (window.AbortController) {
    var ac = new AbortController();
    opt.signal = ac.signal;
    timer = setTimeout(function () { ac.abort(); }, 6000);
  }
  return fetch(path, opt).then(function (r) {
    return (raw && r.ok ? r.arrayBuffer() : r.text().then(function (t) {
      try { return JSON.parse(t); } catch (e) { return null; }
    })).then(function (d) { clearTimeout(timer); return { ok: r.ok, status: r.status, data: d }; });
  }, function (e) { clearTimeout(timer); throw e; });
}
// Settings reads and writes go one at a time, so a late reply can never put back an older value.
var queue = Promise.resolve();
function queued(job) {
  var p = queue.then(job);
  queue = p.catch(noop);
  return p;
}

/* ---------- settings controls ---------- */
var S = { settings: null, status: null, timeOffset: 0 };
var FIELDS = {
  'brightness.day': 'day', 'brightness.night': 'night', 'brightness.dayStart': 'dayStart',
  'brightness.nightStart': 'nightStart', 'brightness.stayBright': 'stayBright', 'clock.tz': 'tz', 'system.name': 'name',
  'page.theme': 'theme', 'place': 'zip', 'weather.show': 'weatherShow', 'sky.show': 'skyShow', 'alerts.show': 'alertsShow',
  'sound.on': 'soundOn', 'sound.own': 'soundOwn', 'sound.vol': 'vol', 'sound.quietStart': 'quietStart', 'sound.quietEnd': 'quietEnd'
};
var editing = {}, pending = {};   // a control being changed or saved is not overwritten by a refresh

function read(doc, key) { var p = key.split('.'); return p[1] ? (doc[p[0]] || {})[p[1]] : doc[p[0]]; }   // "place" is a whole group
function fieldOf(key) { return $(FIELDS[key]).closest('.field'); }
function say(key, text, kind) {
  var f = fieldOf(key), s = f.querySelector('.state');
  s.textContent = text;
  s.className = 'state' + (kind ? ' ' + kind : '');
  f.classList.toggle('bad', kind === 'err');
}
function show(key, v) {
  if (key === 'page.theme') return showTheme(v);   // a group of radios, not one control with a value
  if (key === 'place') return showPlace(v);
  var el = $(FIELDS[key]);
  if (el.type === 'checkbox') el.checked = !!v;
  else el.value = v;
  if (el.type === 'range') showPct(el);
  if (key === 'system.name') $('nameSave').disabled = true;
}
function showPct(el) { $(el.id + 'Out').textContent = el.value + '%'; }
function render() {
  if (!S.settings) return;
  Object.keys(FIELDS).forEach(function (key) {
    var el = $(FIELDS[key]);
    if (editing[key] || pending[key]) return;
    if (key === 'clock.tz' && !el.options.length) return;
    el.disabled = false;
    show(key, read(S.settings, key));
  });
  $('reset').disabled = false;
  hearButtons();
  showSky();
  showTime();
  showBrightness();
  renderTeams();
}

/* ---------- page colors ---------- */
// In display order; the first is the default. The colors are in style.css.
var THEMES = [
  ['black-orange', 'Black and Orange'],
  ['red-white-blue', 'Red, White and Blue'],
  ['blue-gold', 'Blue and Gold'],
  ['red-black', 'Red and Black'],
  ['orange-blue', 'Orange and Blue'],
  ['green-gold', 'Green and Gold'],
  ['purple-gold', 'Purple and Gold'],
  ['teal-white', 'Teal and White'],
  ['blue-white', 'Blue and White'],
  ['black-silver', 'Black and Silver'],
  ['red-gold', 'Red and Gold'],
  ['green-white', 'Green and White']
];
function themeName(id) {
  var found = THEMES.filter(function (t) { return t[0] === id; })[0];
  return found ? found[1] : '';
}
var radios = {};
function showTheme(v) {
  var id = themeName(v) ? v : THEMES[0][0], root = document.documentElement;
  if (root) {
    root.setAttribute('data-theme', id);
    $('themeColor').content = getComputedStyle(root).getPropertyValue('--bg').trim();
  }
  try { localStorage.setItem('theme', id); } catch (e) {}   // for the next load, before the board answers
  radios[id].checked = true;
  $('themeName').textContent = themeName(id);
}
THEMES.forEach(function (t) {
  var label = document.createElement('label'), input = radios[t[0]] = document.createElement('input'), chip = document.createElement('span');
  label.className = 'swatch';
  input.type = 'radio';
  input.name = 'theme';
  input.value = t[0];
  input.setAttribute('aria-label', t[1]);
  input.addEventListener('change', function () {
    showTheme(this.value);
    save('page.theme', this.value);
  });
  chip.className = 'chip';
  chip.setAttribute('data-theme', t[0]);
  chip.setAttribute('aria-hidden', 'true');
  for (var i = 0; i < 3; i++) chip.appendChild(document.createElement('i'));
  label.appendChild(input);
  label.appendChild(chip);
  $('swatches').appendChild(label);
});
showTheme(document.documentElement && document.documentElement.getAttribute('data-theme'));

/* ---------- brightness in use, and "Use this now" ---------- */
var LEVELS = { day: 'Day', night: 'Night' };
var holdBusy = false;
function bright() { return S.status && S.status.brightness; }
function heldLevel() { var b = bright(); return b && b.until ? b.use : ''; }
function holdButtons() {
  Object.keys(LEVELS).forEach(function (level) {
    var btn = $(level + 'Use'), text = heldLevel() === level ? 'Go back to the schedule' : 'Use this now';
    if (btn.textContent !== text) btn.textContent = text;
    btn.disabled = holdBusy || fails >= 2 || !bright();
  });
}
function clock12(hhmm) {
  var h = Number(hhmm.slice(0, 2));
  return (h % 12 || 12) + ':' + hhmm.slice(3, 5) + (h < 12 ? ' AM' : ' PM');
}
function boardClock(epoch) {   // in the board's time zone, not the phone's
  try {
    return new Date(epoch * 1000).toLocaleTimeString('en-US', { timeZone: S.settings.clock.tz, hour: 'numeric', minute: '2-digit' });
  } catch (e) { return ''; }
}
function nowText(b) {
  if (b.why === 'manual') return "Now: set by hand on the board's test page.";
  var text = 'Now: ' + b.use + ' brightness, ' + b.pct + '%';
  if (b.why === 'game') text += ', because a game is on';
  if (b.why === 'hold' && boardClock(b.until)) text += ', until ' + boardClock(b.until);
  return text + '.';
}
function showBrightness() {
  holdButtons();
  var b = bright(), el = $('brightNow');
  if (!b || !S.settings) return;
  var text = nowText(b);
  if (el.textContent !== text) el.textContent = text;   // unchanged text is not read out again
  el.hidden = false;
}
// What to say after saving the day or night percentage.
function savedText(level) {
  var b = bright(), s = S.settings.brightness;
  if (!b) return 'Saved';
  if (b.why === 'manual') return "Saved. The board is set by hand on its test page right now.";
  if (b.use === level) return 'Saved';
  if (b.until) return 'Saved. The board stays on ' + b.use + ' brightness until ' + boardClock(b.until) + '.';
  if (level === 'night' && s.dayStart === s.nightStart) return 'Saved. Night brightness is off because both start times are the same.';
  if (level === 'night' && b.why === 'game') return 'Saved. Night brightness starts when the game ends.';
  return 'Saved. ' + LEVELS[level] + ' brightness starts at ' + clock12(s[level + 'Start']) + '.';
}
// Asks for the status inside a queued job, so what the page says next matches the change just made.
function withStatus(r) {
  if (!r.ok) return r;
  function failed() { r.noStatus = true; return r; }
  return api('GET', '/api/status').then(function (s) {
    if (!s.ok || !s.data) return failed();
    showStatus(s.data);
    return r;
  }, failed);
}
function hold(level) {
  var use = heldLevel() === level ? 'schedule' : level, key = 'brightness.' + level;
  holdBusy = true;
  holdButtons();
  queued(function () { return api('POST', '/api/brightness-hold', { use: use }).then(withStatus); }).then(function (r) {
    holdBusy = false;
    setReach(true);
    if (r.ok && r.data) {
      if (S.status) S.status.brightness = r.data;
      ['brightness.day', 'brightness.night'].forEach(function (k) {   // an earlier "Saved. ... starts at" is out of date
        var f = fieldOf(k), old = f.querySelector('.state').textContent;   // a failed save stays on screen
        if (!pending[k] && (!f.classList.contains('bad') || old.indexOf('Not changed') === 0)) say(k, '');
      });
      if (use !== 'schedule' && !r.data.until) say(key, 'Not used yet. The board is using standard settings for now.');
    } else {
      say(key, 'Not changed. ' + ((r.data && r.data.error) || 'The board did not accept that.'), 'err');
    }
    render();
  }, function () {
    holdBusy = false;
    say(key, 'Not changed. The board did not answer.', 'err');
    setReach(false, true);
    render();
  });
}
Object.keys(LEVELS).forEach(function (level) {
  $(level + 'Use').addEventListener('click', function () { hold(level); });
});

function save(key, value) {
  var p = key.split('.'), body = {}, field = fieldOf(key);
  if (p[1]) (body[p[0]] = {})[p[1]] = value;
  else body[p[0]] = value;
  editing[key] = false;
  pending[key] = (pending[key] || 0) + 1;
  field.classList.add('saving');
  say(key, 'Saving…');
  function done() {
    if (--pending[key]) return false;
    field.classList.remove('saving');
    return true;
  }
  queued(function () { return api('POST', '/api/settings', body).then(withStatus); }).then(function (r) {
    setReach(true);
    var last = done();
    if (r.ok && r.data) {
      var renamed = key === 'system.name' && read(r.data, key) !== read(S.settings, key);
      S.settings = r.data;
      var level = key === 'brightness.day' ? 'day' : key === 'brightness.night' ? 'night' : '';
      if (last) say(key, level && !r.noStatus ? savedText(level) : 'Saved', 'ok');
      if (renamed) showAddress(r.data.system.name);
    } else if (last) {
      say(key, 'Not saved. ' + ((r.data && r.data.error) || 'The board did not accept that.'), 'err');
    }
    render();
  }, function () {
    if (done()) say(key, 'Not saved. The board did not answer.', 'err');
    setReach(false, true);
    render();   // puts the last saved value back
  });
}

/* sliders: save on release; the brightness ones preview on the board while dragging */
var previewAt = 0, previewTimer = null, previewBusy = false, previewPct = 0;
function preview(pct) {
  previewPct = pct;
  if (previewTimer) return;
  previewTimer = setTimeout(sendPreview, Math.max(0, previewAt + 150 - Date.now()));
}
function sendPreview() {
  previewTimer = null;
  if (previewBusy) { previewTimer = setTimeout(sendPreview, 150); return; }
  previewBusy = true;
  previewAt = Date.now();
  api('POST', '/api/brightness-preview', { pct: previewPct }).then(function () { previewBusy = false; }, function () { previewBusy = false; });
}
function slider(key, whileDragging) {
  var el = $(FIELDS[key]);
  el.addEventListener('input', function () {
    editing[key] = true;
    say(key, '');
    showPct(el);
    if (whileDragging) whileDragging(Number(el.value));
  });
  el.addEventListener('change', function () { save(key, Number(el.value)); });
  // A drag that ends where it began fires no change event.
  ['pointerup', 'pointercancel', 'blur'].forEach(function (ev) {
    el.addEventListener(ev, function () { setTimeout(function () { editing[key] = false; render(); }, 50); });
  });
}
slider('brightness.day', preview);
slider('brightness.night', preview);
slider('sound.vol');

/* times: phones and keyboards report every step, so wait for a short pause */
['brightness.dayStart', 'brightness.nightStart', 'sound.quietStart', 'sound.quietEnd'].forEach(function (key) {
  var el = $(FIELDS[key]), timer;
  function flush() {
    clearTimeout(timer);
    var v = el.value.slice(0, 5);
    editing[key] = false;
    if (v && v !== read(S.settings, key)) save(key, v);
    else render();
  }
  el.addEventListener('input', function () {
    editing[key] = true;
    say(key, '');
    clearTimeout(timer);
    timer = setTimeout(flush, 1200);
  });
  el.addEventListener('blur', function () { if (editing[key]) flush(); });
});

$('stayBright').addEventListener('change', function () { save('brightness.stayBright', this.checked); });
$('tz').addEventListener('change', function () { save('clock.tz', this.value); });

/* board name: saved with its button */
$('name').addEventListener('input', function () {
  var changed = this.value !== read(S.settings, 'system.name');
  editing['system.name'] = changed;
  $('nameSave').disabled = !changed;
  say('system.name', '');
});
function saveName() {
  if ($('nameSave').disabled) return;
  $('nameSave').disabled = true;
  save('system.name', $('name').value.trim());
}
$('nameSave').addEventListener('click', saveName);
$('name').addEventListener('keydown', function (e) { if (e.key === 'Enter') saveName(); });
function showAddress(name) {
  var url = 'http://' + name + '.local';
  $('newAddrLink').href = url;
  $('newAddrLink').textContent = url;
  $('newAddr').hidden = false;
}

/* ---------- weather and sky ---------- */
// The board never looks a ZIP code up: this page asks the relay for the town, then saves all of it in one change.
var lookup = 0;   // goes up when an answer still on its way must no longer be saved
var NO_PLACE = { zip: '', name: '', lat: 0, lon: 0 };
function savedZip() { var p = S.settings && S.settings.place; return (p && p.zip) || ''; }
function showPlace(v) {   // the box; the town under it follows the saved settings even while the box is being typed in
  $('zip').value = (v && v.zip) || '';
  $('zipSave').disabled = true;
}
function showSky() {
  var none = !savedZip(), town = $('town');
  setText(town, none ? '' : S.settings.place.name);   // the relay's words: text, never HTML
  town.hidden = none;
  $('zipRemove').hidden = none;
  $('weatherShow').disabled = $('skyShow').disabled = $('alertsShow').disabled = none;   // nothing without a ZIP code
  var first = 'Enter your ZIP code first.';
  setText($('weatherHelp'), none ? first : 'Shows the weather between games.');
  setText($('skyHelp'), none ? first : 'Shows sunrise, sunset and the moon between games.');
  setText($('alertsHelp'), none ? first : 'Shows National Weather Service warnings, watches and advisories for your ZIP code. ' +
    'During a game, only warnings show. This does not replace phone alerts or a weather radio.');
}
$('zip').addEventListener('input', function () {
  lookup++;
  var changed = this.value.trim() !== savedZip();
  editing.place = changed;
  $('zipSave').disabled = !changed || !this.value.trim();
  say('place', '');
});
function findPlace() {
  if ($('zipSave').disabled) return;
  var zip = $('zip').value.trim(), mine = ++lookup, relay = (S.status && S.status.relay) || '';
  if (!/^[0-9]{5}$/.test(zip)) return say('place', 'Enter a 5-digit ZIP code.', 'err');
  editing.place = true;
  $('zipSave').disabled = true;
  function failed(text) {
    if (mine !== lookup) return;
    $('zipSave').disabled = false;
    say('place', text || 'Could not look that up. Check your internet and try again.', 'err');
  }
  if (!relay) return failed();   // the board's status has not come in yet
  say('place', 'Looking up...');
  api('GET', relay + '/v2/place?zip=' + zip).then(function (r) {
    var d = r.data;
    if (mine !== lookup) return;   // the box was edited, or the settings reset, while we asked
    if (r.status === 404) return failed('No town found for that ZIP code.');
    if (!r.ok || !d || typeof d.name !== 'string' || typeof d.lat !== 'number' || typeof d.lon !== 'number') return failed();
    save('place', { zip: zip, name: d.name, lat: d.lat, lon: d.lon });
  }, function () { failed(); });
}
$('zipSave').addEventListener('click', findPlace);
$('zip').addEventListener('keydown', function (e) { if (e.key === 'Enter') findPlace(); });
$('zipRemove').addEventListener('click', function () {
  lookup++;
  save('place', NO_PLACE);
});
$('weatherShow').addEventListener('change', function () { save('weather.show', this.checked); });
$('skyShow').addEventListener('change', function () { save('sky.show', this.checked); });
$('alertsShow').addEventListener('change', function () { save('alerts.show', this.checked); });

/* ---------- sound ---------- */
$('soundOn').addEventListener('change', function () { save('sound.on', this.checked); });
$('soundOwn').addEventListener('change', function () { save('sound.own', this.checked); });
var hearList = [].slice.call($('hear').querySelectorAll('button'));
function hearButtons() {
  var st = S.status, off = fails >= 2 || !S.settings || !st || st.updating || st.safeMode;
  hearList.forEach(function (b) { b.disabled = !!off; });
  $('ownField').hidden = !(st && st.ownSounds);
}
hearList.forEach(function (b) {
  b.addEventListener('click', function () {
    // Behind a volume change that is still being saved, so it plays at the volume on the page.
    queued(function () { return api('POST', '/cmd', 'c=' + encodeURIComponent('N ' + b.getAttribute('data-sound'))); }).then(function (r) {
      setReach(true);
      if (r.ok) note('hearMsg', 'Playing on the board. If you hear nothing, check that the speaker is plugged in and turn up the volume.', 'ok');
      else note('hearMsg', 'The board could not play that.', 'err');
    }, function () {
      note('hearMsg', 'The board did not answer.', 'err');
      setReach(false, true);
    });
  });
});

/* ---------- my teams ---------- */
var MAX_TEAMS = 6;
var LEAGUES = [['nfl', 'NFL'], ['nhl', 'NHL'], ['ahl', 'AHL']];
var catalog = null, byId = Object.create(null), catalogBusy = false, catalogFailed = false;
var ops = [];         // team changes tapped but not saved yet, oldest first
var opsDropped = 0;   // goes up when a save fails: the changes tapped on top of it are not sent
var said = null;      // the line about the last change: {text, kind, id, index, undo, list}
var adding = false;   // the owner has opened or used the "Add a team" form (an empty list shows it anyway)
var teamRows = Object.create(null);   // by team id, kept so that a row keeps the focus when it moves

function loadCatalog() {
  if (catalog || catalogBusy) return;
  catalogBusy = true;
  function failed() { catalogBusy = false; catalogFailed = true; renderTeams(); }
  api('GET', '/teams.json').then(function (r) {
    if (!r.ok || !Array.isArray(r.data)) return failed();
    catalogBusy = false;
    catalog = r.data;
    catalog.forEach(function (t) { byId[t.id] = t; });
    renderTeams();
  }, failed);
}
function savedList() {
  var t = S.settings && S.settings.teams;
  return t && Array.isArray(t.list) ? t.list : [];
}
function place(list, id) {
  for (var i = 0; i < list.length; i++) if (list[i].id === id) return i;
  return -1;
}
// One tap, as a change to whatever the list is when it is saved, so another phone's change is not undone.
function applyOp(list, op) {
  var out = list.slice(), i = place(out, op.id), j, moved;
  if (op.kind === 'add') {
    if (i < 0) out.splice(Math.min(op.index, out.length), 0, { id: op.id, on: op.on });
  } else if (i >= 0) {
    if (op.kind === 'remove') out.splice(i, 1);
    else if (op.kind === 'on') out[i] = { id: op.id, on: op.on };
    else {
      j = i + op.step;
      if (j >= 0 && j < out.length) { moved = out[i]; out[i] = out[j]; out[j] = moved; }
    }
  }
  return out;
}
function viewList() { return ops.reduce(applyOp, savedList()); }   // what the page shows
function listKey(list) { return list.map(function (e) { return e.id + (e.on ? '+' : '-'); }).join(' '); }

// The line goes under the row of team `id`, or else where row number `index` was.
function tell(line) {
  said = { text: line.text, kind: line.kind || '', id: line.id, index: line.index, undo: line.undo, list: listKey(viewList()) };
  if (said.text !== 'Saving…') $('teamSay').textContent = said.text;
}
// Saves one change through the queue: reads the newest list, changes it and sends all of it back.
// `saved` gives the line for when it worked; `now` is the line to show meanwhile.
function changeTeams(op, saved, now) {
  var mine = opsDropped;
  function notSaved(why) {
    opsDropped++;
    ops = [];   // back to the last list the board confirmed
    tell({ text: 'Not saved. ' + why, kind: 'err', id: op.id, index: op.index });
    render();
  }
  ops.push(op);
  $('teamSay').textContent = '';
  tell(now || { text: 'Saving…', id: op.id, index: op.index });
  renderTeams();
  queued(function () {
    if (mine !== opsDropped) return;
    return api('GET', '/api/settings').then(function (r) {
      if (!r.ok || !r.data) return r;
      S.settings = r.data;
      return api('POST', '/api/settings', { teams: { list: applyOp(savedList(), op) } });
    }).then(function (r) {
      setReach(true);
      if (!r.ok || !r.data) return notSaved((r.data && r.data.error) || 'The board did not accept that.');
      S.settings = r.data;
      ops.shift();
      if (!ops.length) tell(saved());
      render();
    }, function () {
      notSaved('The board did not answer.');
      setReach(false, true);
    });
  });
}

function make(tag, cls, text) {
  var el = document.createElement(tag);
  if (cls) el.className = cls;
  if (text) el.textContent = text;
  return el;
}
function setText(el, text) { if (el.textContent !== text) el.textContent = text; }
function iconButton(cls, sign, label, act) {
  var b = make('button', 'btn icon ' + cls, sign);
  b.type = 'button';
  b.setAttribute('aria-label', label);
  b.addEventListener('click', act);
  return b;
}
function moveTeam(id, step) {
  var name = byId[id].name;
  changeTeams({ kind: 'move', id: id, step: step }, function () {
    var i = place(viewList(), id);
    return { text: i < 0 ? 'Saved' : name + ' is now number ' + (i + 1) + '.', kind: 'ok', id: id };
  });
}
function removeTeam(id) {
  var list = viewList(), i = place(list, id), team = byId[id];
  if (i < 0) return;
  var line = {
    text: team ? 'Removed ' + team.name + '.' : 'Removed the team this version does not know.',
    kind: 'ok', index: i,
    undo: team ? { id: id, on: list[i].on, index: i } : null   // the board would refuse an unknown team put back
  };
  changeTeams({ kind: 'remove', id: id, index: i }, function () { return line; }, line);
  if (line.undo) undoButton.focus();
  else if (!$('addOpen').hidden) $('addOpen').focus();
}
function makeRow(id) {
  var team = byId[id], name = team ? team.name : 'A team this version does not know';
  var row = { li: make('li', 'team') }, head = make('div', 'teamHead'), ctl = make('div', 'teamCtl');
  row.pos = make('span', 'pos');
  row.pos.setAttribute('aria-hidden', 'true');   // the list itself already counts
  head.appendChild(row.pos);
  head.appendChild(make('span', 'tname', name));
  if (team) head.appendChild(make('span', 'league', team.league.toUpperCase()));
  if (team) {
    var label = make('label', 'switch'), track = make('span', 'track');
    row.sw = make('input');
    row.sw.type = 'checkbox';
    row.sw.setAttribute('aria-label', 'Show ' + name);
    row.sw.addEventListener('change', function () {
      var on = this.checked;
      changeTeams({ kind: 'on', id: id, on: on }, function () {
        return { text: on ? name + ' is on.' : name + ' is off. The board will not show it.', kind: 'ok', id: id };
      });
    });
    track.setAttribute('aria-hidden', 'true');
    row.onoff = make('span', 'onoff');
    row.onoff.setAttribute('aria-hidden', 'true');
    label.appendChild(row.sw);
    label.appendChild(track);
    label.appendChild(row.onoff);
    row.up = iconButton('up', '\u25B2', 'Move ' + name + ' up', function () { moveTeam(id, -1); });
    row.down = iconButton('down', '\u25BC', 'Move ' + name + ' down', function () { moveTeam(id, 1); });
    ctl.appendChild(label);
    ctl.appendChild(row.up);
    ctl.appendChild(row.down);
  }
  row.remove = iconButton('rm', '\u2715', 'Remove ' + (team ? name : 'a team this version does not know'), function () { removeTeam(id); });
  ctl.appendChild(row.remove);
  row.li.appendChild(head);
  row.li.appendChild(ctl);
  return row;
}

var noteRow = make('li', 'teamNote'), noteText = make('span', 'state'), undoButton = make('button', 'btn', 'Undo');
noteRow.setAttribute('role', 'presentation');
undoButton.type = 'button';
noteRow.appendChild(noteText);
noteRow.appendChild(undoButton);
undoButton.addEventListener('click', function () {
  var u = said && said.undo;
  if (!u) return;
  var name = byId[u.id].name;
  adding = false;
  changeTeams({ kind: 'add', id: u.id, on: u.on, index: u.index }, function () {
    return { text: name + ' is back.', kind: 'ok', id: u.id };
  });
  if (teamRows[u.id]) teamRows[u.id].remove.focus();
});

function renderTeams() {
  var ready = !!(catalog && S.settings);
  $('teamsLoad').hidden = ready;
  $('teamsBody').hidden = !ready;
  if (!ready) {
    if (catalogFailed && !catalog) setText($('teamsLoad'), 'The team list did not load. Trying again every few seconds.');
    return;
  }
  var list = viewList(), box = $('teamList'), focused = document.activeElement;
  if (!box.contains(focused)) focused = null;
  if (said && said.list !== listKey(list)) said = null;   // another phone changed the list since

  var nodes = list.map(function (e, i) {
    var row = teamRows[e.id] || (teamRows[e.id] = makeRow(e.id));
    setText(row.pos, String(i + 1));
    if (row.sw) {
      row.sw.checked = !!e.on;
      setText(row.onoff, e.on ? 'On' : 'Off');
      row.up.disabled = i === 0;
      row.down.disabled = i === list.length - 1;
    }
    var cls = 'team' + (row.sw && !e.on ? ' off' : '') + (ops.some(function (op) { return op.id === e.id; }) ? ' saving' : '');
    if (row.li.className !== cls) row.li.className = cls;
    return row.li;
  });
  if (said) {
    setText(noteText, said.text);
    noteText.className = 'state' + (said.kind ? ' ' + said.kind : '');
    undoButton.hidden = !said.undo || list.length >= MAX_TEAMS || place(list, said.undo.id) >= 0;
    var at = place(list, said.id);
    nodes.splice(at >= 0 ? at + 1 : Math.min(said.index >= 0 ? said.index : list.length, list.length), 0, noteRow);
  }
  nodes.forEach(function (n, i) { if (box.children[i] !== n) box.insertBefore(n, box.children[i] || null); });
  while (box.children.length > nodes.length) box.removeChild(box.lastChild);
  // Moving a row, or turning its button off, loses the focus: give it back.
  if (focused && box.contains(focused)) {
    var p = focused.parentNode;
    if (focused.disabled) focused = p.querySelector('.up:not(:disabled), .down:not(:disabled)') || p.querySelector('input');
    if (focused && document.activeElement !== focused) focused.focus();
  }

  var known = list.filter(function (e) { return byId[e.id]; });
  $('allOff').hidden = !known.length || known.some(function (e) { return e.on; });
  showAdd(list);
}

/* add a team */
// Rebuilt only when the choices change, so an open list is left alone.
function setOptions(select, prompt, items) {
  var key = items.map(function (it) { return it.id; }).join(' ');
  if (select.getAttribute('data-key') === key) return;
  var was = select.value;
  select.textContent = '';
  select.add(new Option(prompt, ''));
  items.forEach(function (it) { select.add(new Option(it.name, it.id)); });
  select.value = items.some(function (it) { return it.id === was; }) ? was : '';
  select.setAttribute('data-key', key);
}
// Every league the board has, also one with nothing left to add: `teams` is what is left, `all` what there is.
function leaguesOf(list) {
  var ahl = !!(S.status && S.status.ahl);
  return LEAGUES.map(function (l) {
    var all = catalog.filter(function (t) { return t.league === l[0] && (l[0] !== 'ahl' || ahl); });
    var teams = all.filter(function (t) { return place(list, t.id) < 0; });
    teams.sort(function (a, b) { return a.name.localeCompare(b.name); });
    return { id: l[0], name: l[1], teams: teams, all: all };
  }).filter(function (l) { return l.all.length; });
}
function showAdd(list) {
  var empty = !list.length, full = list.length >= MAX_TEAMS;
  if (full) adding = false;
  var open = adding || empty;
  $('noTeams').hidden = !empty;
  $('teamsFull').hidden = !full;
  $('addOpen').hidden = full || open;
  $('addForm').hidden = !open;
  $('addCancel').hidden = empty;
  if (!open) return;
  var leagues = leaguesOf(list), picked = byId[$('addPick').value];
  setOptions($('addLeague'), 'Choose a league', leagues);
  if (!$('addLeague').value && picked) $('addLeague').value = picked.league;
  var league = leagues.filter(function (l) { return l.id === $('addLeague').value; })[0], none = !!league && !league.teams.length;
  setOptions($('addPick'), 'Choose a team', league ? league.teams : []);
  $('addPick').disabled = !league || none;
  $('addPickRow').hidden = none;
  setText($('addNone'), !none ? '' : league.all.length > 1
    ? 'All the ' + league.name + ' teams this board has are already on your list.'
    : 'The ' + league.all[0].name + ' are already on your list. They are the only ' + league.name + ' team this board has so far.');
  $('addGo').disabled = !$('addPick').value;
}
function clearPicks() { $('addLeague').value = ''; $('addPick').value = ''; }
// A form the owner is using stays open, even if it first showed only because the list was empty.
['focusin', 'change'].forEach(function (ev) { $('addForm').addEventListener(ev, function () { adding = true; }); });
$('addOpen').addEventListener('click', function () {
  adding = true;
  clearPicks();
  renderTeams();
  $('addLeague').focus();
});
$('addCancel').addEventListener('click', function () { adding = false; renderTeams(); $('addOpen').focus(); });
$('addLeague').addEventListener('change', function () { $('addPick').value = ''; renderTeams(); });
$('addPick').addEventListener('change', function () { $('addGo').disabled = !this.value; });
$('addGo').addEventListener('click', function () {
  var id = $('addPick').value;
  if (!id) return;
  adding = false;
  clearPicks();
  changeTeams({ kind: 'add', id: id, on: true, index: MAX_TEAMS }, function () {
    return { text: 'Added. Its next game shows on the board in a few seconds.', kind: 'ok', id: id };
  });
  if (!$('addOpen').hidden) $('addOpen').focus();
  else if (teamRows[id]) teamRows[id].sw.focus();
});

/* ---------- update and reset ---------- */
function note(id, text, kind) { $(id).textContent = text; $(id).className = 'state' + (kind ? ' ' + kind : ''); }
var updateCooling = false;   // one check at a time
$('update').addEventListener('click', function () {
  var btn = this;
  btn.disabled = updateCooling = true;
  note('updateMsg', 'Asking the board…');
  api('POST', '/api/update-check').then(function (r) {
    setReach(true);
    if (r.ok) note('updateMsg', 'Checking now. If there is a new version, the board installs it and restarts, but not during a game or close to one. Leave it plugged in.', 'ok');
    else note('updateMsg', (r.data && r.data.error) || 'The board could not check for an update.', 'err');
    setTimeout(function () { btn.disabled = updateCooling = false; }, 10000);
  }, function () {
    btn.disabled = updateCooling = false;
    note('updateMsg', 'The board did not answer.', 'err');
    setReach(false, true);
  });
});

function confirming(on) { $('confirm').hidden = !on; $('reset').hidden = on; }
$('reset').addEventListener('click', function () { note('resetMsg', ''); confirming(true); $('resetNo').focus(); });
$('resetNo').addEventListener('click', function () { confirming(false); $('reset').focus(); });
$('resetYes').addEventListener('click', function () {
  confirming(false);
  note('resetMsg', 'Resetting…');
  queued(function () { return api('POST', '/api/settings/reset').then(withStatus); }).then(function (r) {
    setReach(true);
    if (!r.ok || !r.data) { note('resetMsg', 'Not reset. ' + ((r.data && r.data.error) || 'The board did not accept that.'), 'err'); return; }
    var renamed = r.data.system.name !== S.settings.system.name;
    S.settings = r.data;
    editing = {};
    lookup++;
    Object.keys(FIELDS).forEach(function (k) { say(k, ''); });
    said = null;
    adding = false;
    clearPicks();
    $('teamSay').textContent = '';
    render();
    if (renamed) showAddress(r.data.system.name);
    note('resetMsg', 'Settings are back to how they were when new, and the teams are removed.', 'ok');
  }, function () {
    note('resetMsg', 'The board did not answer, so it may not have reset.', 'err');
    setReach(false, true);
  });
});

/* ---------- status ---------- */
function showTime() {
  var st = S.status, el = $('boardTime');
  if (!st || !S.settings) return;
  if (st.time < 1e9) { el.textContent = 'not set yet'; return; }
  var d = new Date(Date.now() + S.timeOffset);
  try {
    el.textContent = d.toLocaleTimeString('en-US', { timeZone: S.settings.clock.tz, weekday: 'short', hour: 'numeric', minute: '2-digit' });
  } catch (e) { el.textContent = 'not available on this phone'; }
}
function signal(rssi) { return rssi > -60 ? 'Strong' : rssi > -75 ? 'Good' : 'Weak'; }
function running(s) {
  var m = Math.floor(s / 60), h = Math.floor(m / 60), d = Math.floor(h / 24);
  return d ? d + (d === 1 ? ' day ' : ' days ') + h % 24 + ' h' : h ? h + ' h ' + m % 60 + ' min' : m + ' min';
}
function showStatus(st) {
  S.status = st;
  S.timeOffset = st.time * 1000 - Date.now();
  var tz = $('tz');
  if (!tz.options.length) (st.zones || []).forEach(function (z) { tz.add(new Option(z.label, z.id)); });
  var rows = [['Version', st.version + (st.channel === 'beta' ? ' (test version)' : '')], ['Address', st.ip], ['Wi-Fi signal', signal(st.rssi)], ['Running for', running(st.uptimeS)]];
  var info = $('info');
  info.textContent = '';
  rows.forEach(function (r) {
    var dt = document.createElement('dt'), dd = document.createElement('dd');
    dt.textContent = r[0];
    dd.textContent = r[1];
    info.append(dt, dd);
  });
  var msg = st.updating ? 'The board is updating. Leave it plugged in.'
    : st.safeMode ? 'The board had trouble starting, so it is using standard settings for now. Changes here may not show on it for about half an hour.' : '';
  $('notice').textContent = msg;
  $('notice').hidden = !msg;
  if (!updateCooling) $('update').disabled = !!st.updating;
  hearButtons();
  showBrightness();
}
// Status first (it carries the time zone list), then the settings, which another phone may have changed. Both are
// queued, so an old answer never replaces what a save or a button just brought back.
var refreshing = false;
function refresh() {
  if (refreshing) return;
  refreshing = true;
  queued(function () { return api('GET', '/api/status'); }).then(function (r) {
    if (!r.ok || !r.data) throw new Error('bad reply');
    showStatus(r.data);
    return queued(function () { return api('GET', '/api/settings'); });
  }).then(function (r) {
    if (!r.ok || !r.data) throw new Error('bad reply');
    S.settings = r.data;
    refreshing = false;
    setReach(true);
    loadCatalog();
    render();
  }).catch(function () { refreshing = false; setReach(false); });
}

/* ---------- live picture ---------- */
var cx = $('preview').getContext('2d');
function drawFrame(buf) {
  var d = new DataView(buf), x, y;
  cx.fillStyle = '#000';
  cx.fillRect(0, 0, 640, 320);
  for (y = 0; y < 32; y++) for (x = 0; x < 64; x++) {
    var v = d.getUint16((y * 64 + x) * 2, true);
    var r = v >> 11, g = (v >> 5) & 63, b = v & 31;
    cx.fillStyle = v ? 'rgb(' + (r << 3 | r >> 2) + ',' + (g << 2 | g >> 4) + ',' + (b << 3 | b >> 2) + ')' : '#0d0d0d';
    cx.beginPath();
    cx.arc(x * 10 + 5, y * 10 + 5, 4.2, 0, 6.2832);
    cx.fill();
  }
}
var frameBusy = false;
function framePoll() {
  if (document.hidden || frameBusy || fails >= 2) return;
  frameBusy = true;
  api('GET', '/api/frame', null, true).then(function (r) {
    frameBusy = false;
    if (r.ok && r.data.byteLength === 4096) { setReach(true); drawFrame(r.data); }
  }, function () { frameBusy = false; setReach(false); });
}

/* ---------- start ---------- */
setInterval(framePoll, 1000);
setInterval(function () { if (!document.hidden) refresh(); }, 5000);
setInterval(showTime, 1000);
document.addEventListener('visibilitychange', function () { if (!document.hidden) { refresh(); framePoll(); } });
loadCatalog();
refresh();
framePoll();
})();
