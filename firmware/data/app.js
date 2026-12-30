/* Sports Board settings page. Plain JavaScript; talks only to the board's own /api. */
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
  if (ok && was) refresh();
}
// Resolves {ok, status, data}; rejects when the board does not answer. Every POST sends JSON, as the board requires.
function api(method, path, body, raw) {
  var opt = { method: method, cache: 'no-store' }, timer;
  if (method === 'POST') { opt.headers = { 'Content-Type': 'application/json' }; opt.body = JSON.stringify(body || {}); }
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
  'brightness.nightStart': 'nightStart', 'brightness.stayBright': 'stayBright', 'clock.tz': 'tz', 'system.name': 'name'
};
var editing = {}, pending = {};   // a control being changed or saved is not overwritten by a refresh

function read(doc, key) { var p = key.split('.'); return (doc[p[0]] || {})[p[1]]; }
function fieldOf(key) { return $(FIELDS[key]).closest('.field'); }
function say(key, text, kind) {
  var f = fieldOf(key), s = f.querySelector('.state');
  s.textContent = text;
  s.className = 'state' + (kind ? ' ' + kind : '');
  f.classList.toggle('bad', kind === 'err');
}
function show(key, v) {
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
  showTime();
  showBrightness();
}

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
  body[p[0]] = {};
  body[p[0]][p[1]] = value;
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

/* sliders: preview on the board while dragging, save on release */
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
function slider(key) {
  var el = $(FIELDS[key]);
  el.addEventListener('input', function () {
    editing[key] = true;
    say(key, '');
    showPct(el);
    preview(Number(el.value));
  });
  el.addEventListener('change', function () { save(key, Number(el.value)); });
  // A drag that ends where it began fires no change event.
  ['pointerup', 'pointercancel', 'blur'].forEach(function (ev) {
    el.addEventListener(ev, function () { setTimeout(function () { editing[key] = false; render(); }, 50); });
  });
}
slider('brightness.day');
slider('brightness.night');

/* times: phones and keyboards report every step, so wait for a short pause */
['brightness.dayStart', 'brightness.nightStart'].forEach(function (key) {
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
    Object.keys(FIELDS).forEach(function (k) { say(k, ''); });
    render();
    if (renamed) showAddress(r.data.system.name);
    note('resetMsg', 'Settings are back to how they were when new.', 'ok');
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
refresh();
framePoll();
})();
