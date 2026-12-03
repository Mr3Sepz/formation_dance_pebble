// Handy-Teil: Einstellungsseite mit Textfeld, Text/Code parsen, an die Uhr schicken,
// Änderungen von der Uhr zurück in den gespeicherten Text übernehmen.
// Es sind KEINE Choreo-Daten im Code – sie liegen nur lokal in der Pebble-App.

var STORE_KEY = 'formation_text';
var MIRROR_KEY = 'formation_mirror';
var MAX_FIGS = 48;
var MAX_PAIRS = 8;
var NAME_BYTES = 23;

// ---- Textformat ----
// Eine Zeile pro Bild:   Name; @49,86; nr x y; nr x y; ...
//   @… = Zeitpunkt in der Musik (Sekunden, optional)
//   getrennte Paare:     nr x1 y1 x2 y2
//   Halbe Schritte mit Komma oder Punkt: -4,5 oder -4.5
// Farben (optional):     !Farben; 1 #e0a336; 2 #4fa3a0; ...
// Zeilen mit # am Anfang werden ignoriert.
// Alternativ kann der JSON-Code aus der Choreo-App eingefügt werden.
function parse(text) {
  var figs = [], errors = [], colors = [];
  var src = String(text || '').trim();
  if (src.charAt(0) === '{') return fromJson(src);
  var lines = src.split(/\r?\n|\|/);
  function num(s) { return parseFloat(String(s).replace(',', '.')); }
  for (var li = 0; li < lines.length; li++) {
    var line = lines[li].trim();
    if (!line || line.charAt(0) === '#') continue;
    var parts = line.split(';');
    var name = parts[0].trim();
    if (/^!farben$/i.test(name)) {
      for (var ci = 1; ci < parts.length; ci++) {
        var ct = parts[ci].trim().split(/\s+/);
        var cn = parseInt(ct[0], 10);
        if (cn >= 1 && cn <= MAX_PAIRS && /^#?[0-9a-f]{6}$/i.test(ct[1] || '')) colors[cn - 1] = ct[1].replace('#', '');
        else if (parts[ci].trim()) errors.push('Zeile ' + (li + 1) + ' (Farben): "' + parts[ci].trim() + '" verstehe ich nicht');
      }
      continue;
    }
    if (!name) { errors.push('Zeile ' + (li + 1) + ': Name fehlt'); continue; }
    var fig = { name: name, count: 0, split: 0, t: -1, p: [] };
    for (var n = 0; n < MAX_PAIRS; n++) fig.p.push([[0, 0], [0, 0]]);
    var seen = {};
    for (var pi = 1; pi < parts.length; pi++) {
      var tok = parts[pi].trim();
      if (!tok) continue;
      if (tok.charAt(0) === '@') {
        var sec = num(tok.slice(1));
        if (isNaN(sec) || sec < 0) errors.push('Zeile ' + (li + 1) + ' (' + name + '): Zeit "' + tok + '" verstehe ich nicht');
        else fig.t = Math.round(sec * 1000);
        continue;
      }
      var nums = tok.split(/\s+/).map(num);
      var nr = nums[0];
      var bad = nums.some(function (v) { return isNaN(v); });
      if (bad || (nums.length !== 3 && nums.length !== 5) || nr < 1 || nr > MAX_PAIRS || nr % 1) {
        errors.push('Zeile ' + (li + 1) + ' (' + name + '): "' + tok + '" verstehe ich nicht');
        continue;
      }
      if (seen[nr]) errors.push('Zeile ' + (li + 1) + ' (' + name + '): Nummer ' + nr + ' doppelt');
      seen[nr] = true;
      var a = [half(nums[1]), half(nums[2])];
      var b = nums.length === 5 ? [half(nums[3]), half(nums[4])] : a;
      if (nums.length === 5) fig.split = 1;
      fig.p[nr - 1] = [a, b];
      if (nr > fig.count) fig.count = nr;
    }
    if (fig.count === 0) { errors.push('Zeile ' + (li + 1) + ' (' + name + '): keine Positionen'); continue; }
    figs.push(fig);
  }
  return finish(figs, errors, colors);
}

function half(v) { return Math.max(-16, Math.min(16, Math.round(v * 2))); }

function finish(figs, errors, colors) {
  if (figs.length > MAX_FIGS) {
    errors.push('Zu viele Bilder (' + figs.length + '), nur die ersten ' + MAX_FIGS + ' passen auf die Uhr');
    figs = figs.slice(0, MAX_FIGS);
  }
  var last = -1;
  for (var i = 0; i < figs.length; i++) {
    if (figs[i].t < 0) continue;
    if (figs[i].t < last) errors.push('Zeit von "' + figs[i].name + '" liegt vor dem Bild davor');
    last = figs[i].t;
  }
  return { figs: figs, errors: errors, colors: colors };
}

// JSON-Code aus der Choreo-App -> gleiche Struktur
function fromJson(src) {
  var errors = [], figs = [], colors = [];
  var obj;
  try { obj = JSON.parse(src); } catch (e) {
    return { figs: [], errors: ['Code unvollständig oder kaputt (JSON-Fehler)'], colors: [] };
  }
  var ch = obj.choreo || obj;
  var dancers = ch.dancers || [];
  var idToNr = {}, used = {};
  dancers.forEach(function (d, i) {
    var nr = parseInt(d.name, 10);
    if (!(nr >= 1 && nr <= MAX_PAIRS) || used[nr]) nr = i + 1;
    if (nr > MAX_PAIRS) { errors.push('Tänzer "' + d.name + '": mehr als ' + MAX_PAIRS + ' Nummern geht nicht'); return; }
    used[nr] = true;
    idToNr[d.id] = nr;
    if (/^#[0-9a-f]{6}$/i.test(d.color || '')) colors[nr - 1] = d.color.slice(1);
  });
  var splitWarned = false;
  (ch.formations || []).forEach(function (f) {
    var fig = { name: String(f.name || 'Bild').trim(), count: 0, split: 0, t: -1, p: [] };
    for (var n = 0; n < MAX_PAIRS; n++) fig.p.push([[0, 0], [0, 0]]);
    if (typeof f.time === 'number' && f.time >= 0) fig.t = Math.round(f.time * 1000);
    var pos = f.pos || {};
    Object.keys(pos).forEach(function (id) {
      var nr = idToNr[id];
      if (!nr || typeof pos[id].x !== 'number' || typeof pos[id].y !== 'number') return;
      var a = [half(pos[id].x), half(pos[id].y)];
      fig.p[nr - 1] = [a, a];
      if (nr > fig.count) fig.count = nr;
    });
    if (f.splitPairs && f.splitPairs.length && !splitWarned) {
      splitWarned = true;
      errors.push('Hinweis: getrennte Paare aus dem Code werden noch nicht unterstützt (z. B. "' + fig.name + '")');
    }
    if (fig.count) figs.push(fig);
  });
  if (!figs.length) errors.push('Im Code wurden keine Bilder gefunden');
  return finish(figs, errors, colors);
}

// Struktur -> Text (zum Anzeigen/Bearbeiten und Speichern)
function fmtNum(h) { return String(h / 2).replace('.', ','); }
function serialize(r) {
  var out = [];
  var cols = [];
  for (var i = 0; i < MAX_PAIRS; i++) if (r.colors[i]) cols.push((i + 1) + ' #' + r.colors[i]);
  if (cols.length) out.push('!Farben; ' + cols.join('; '));
  r.figs.forEach(function (f) {
    var parts = [f.name];
    if (f.t >= 0) parts.push('@' + String(Math.round(f.t / 10) / 100).replace('.', ','));
    for (var n = 0; n < f.count; n++) {
      var a = f.p[n][0], b = f.p[n][1];
      var s = (n + 1) + ' ' + fmtNum(a[0]) + ' ' + fmtNum(a[1]);
      if (f.split) s += ' ' + fmtNum(b[0]) + ' ' + fmtNum(b[1]);
      parts.push(s);
    }
    out.push(parts.join('; '));
  });
  return out.join('\n');
}

// Name auf max. 23 Bytes UTF-8 kürzen (Speicher auf der Uhr)
function clipName(s) {
  while (unescape(encodeURIComponent(s)).length > NAME_BYTES) s = s.slice(0, -1);
  return s;
}

function hexToGColor(hex) {
  var r = parseInt(hex.substr(0, 2), 16), g = parseInt(hex.substr(2, 2), 16), b = parseInt(hex.substr(4, 2), 16);
  return 0xC0 | (Math.round(r / 85) << 4) | (Math.round(g / 85) << 2) | Math.round(b / 85);
}

function encodeFig(f) {
  var data = [f.count, f.split];
  for (var n = 0; n < MAX_PAIRS; n++)
    for (var k = 0; k < 2; k++)
      for (var a = 0; a < 2; a++) data.push(f.p[n][k][a] & 0xFF);
  var t = f.t >= 0 ? f.t : -1;
  data.push(t & 0xFF, (t >> 8) & 0xFF, (t >> 16) & 0xFF, (t >> 24) & 0xFF);
  return data;
}

// ---- An die Uhr senden (nacheinander, mit Wiederholung) ----
function sendToWatch(r) {
  var cols = [];
  for (var i = 0; i < MAX_PAIRS; i++) cols.push(r.colors[i] ? hexToGColor(r.colors[i]) : 0);
  var queue = [{ Total: r.figs.length, Colors: cols, Mirror: localStorage.getItem(MIRROR_KEY) === '1' ? 1 : 0 }];
  r.figs.forEach(function (f, i) {
    queue.push({ Index: i, Name: clipName(f.name), Data: encodeFig(f) });
  });
  var tries = 0;
  function next() {
    if (!queue.length) return;
    Pebble.sendAppMessage(queue[0], function () {
      queue.shift(); tries = 0; next();
    }, function () {
      if (++tries < 5) setTimeout(next, 300);
      else console.log('Senden fehlgeschlagen');
    });
  }
  next();
}

function sendStored() {
  var text = localStorage.getItem(STORE_KEY);
  if (text) sendToWatch(parse(text));
}

// Änderung von der Uhr in den gespeicherten Text übernehmen
function applyWatchEdit(p) {
  var text = localStorage.getItem(STORE_KEY);
  if (!text) return;
  var r = parse(text);
  var i = p.Index, f = r.figs[i];
  if (!f || clipName(f.name) !== p.Name || !p.Data) return;
  var d = p.Data;
  var s8 = function (v) { return v > 127 ? v - 256 : v; };
  f.count = d[0];
  f.split = d[1];
  var k = 2;
  for (var n = 0; n < MAX_PAIRS; n++)
    for (var j = 0; j < 2; j++) { f.p[n][j] = [s8(d[k]), s8(d[k + 1])]; k += 2; }
  localStorage.setItem(STORE_KEY, serialize(r));
}

Pebble.addEventListener('ready', function () {
  Pebble.sendAppMessage({ Cmd: 2 });  // "Handy ist da" – Uhr fragt nach Daten / schickt Änderungen
});

Pebble.addEventListener('appmessage', function (e) {
  var p = e.payload || {};
  if (p.Cmd === 1) sendStored();
  if (p.Cmd === 3) applyWatchEdit(p);
});

// ---- Einstellungsseite (lokal erzeugt, nichts wird hochgeladen) ----
function configPage(text, mirror) {
  var fns = [parse, half, finish, fromJson, fmtNum, serialize].map(function (f) { return f.toString(); }).join('\n');
  return '<!DOCTYPE html><html><head><meta charset="utf-8">' +
    '<meta name="viewport" content="width=device-width,initial-scale=1">' +
    '<title>Formation</title><style>' +
    'body{font-family:sans-serif;margin:0;padding:14px;background:#f2f2f2;color:#111}' +
    'h1{font-size:20px;margin:0 0 8px}p,li,label{font-size:14px;line-height:1.35}' +
    'textarea{width:100%;box-sizing:border-box;height:45vh;font:13px monospace;padding:8px;border:1px solid #999;border-radius:6px}' +
    'button{width:100%;padding:14px;font-size:17px;border:0;border-radius:8px;background:#111;color:#fff;margin-top:10px}' +
    '#st{font-size:14px;margin:8px 0;white-space:pre-wrap}.ok{color:#080}.err{color:#b00}' +
    'code{background:#ddd;padding:1px 4px;border-radius:3px}label{display:block;margin:8px 0}' +
    '</style></head><body>' +
    '<h1>Formation – Positionen</h1>' +
    '<p>Code aus der Choreo-App einfügen <b>oder</b> eine Zeile pro Bild:<br><code>Name; @49,86; nr x y; …</code><br>' +
    '<code>@…</code> = Zeit in Sekunden (optional). Getrennte Paare: <code>nr x1 y1 x2 y2</code>. ' +
    'Halbe Schritte: <code>-4,5</code>. Farben: <code>!Farben; 1 #e0a336; …</code></p>' +
    '<textarea id="t" spellcheck="false" autocapitalize="off" autocorrect="off"></textarea>' +
    '<div id="st"></div>' +
    '<label><input type="checkbox" id="m"> Links/rechts spiegeln (wenn die Karte auf der Uhr seitenverkehrt ist)</label>' +
    '<button id="s">Speichern &amp; an Uhr senden</button>' +
    '<script>var MAX_FIGS=' + MAX_FIGS + ',MAX_PAIRS=' + MAX_PAIRS + ';' + fns +
    'var t=document.getElementById("t"),st=document.getElementById("st"),m=document.getElementById("m");' +
    't.value=' + JSON.stringify(text || '') + ';m.checked=' + (mirror ? 'true' : 'false') + ';' +
    'function chk(){var v=t.value.trim();var r=parse(v);var msg="";' +
    'if(v.charAt(0)==="{"&&r.figs.length){t.value=serialize(r);msg="Code umgewandelt. ";}' +
    'var timed=r.figs.filter(function(f){return f.t>=0}).length;' +
    'st.className=r.figs.length&&!r.errors.some(function(e){return e.indexOf("Hinweis")!==0})?"ok":"err";' +
    'st.textContent=msg+r.figs.length+" Bilder erkannt"+(timed?", "+timed+" mit Zeit":"")+' +
    '(r.errors.length?"\\n"+r.errors.join("\\n"):" ✓");}' +
    't.addEventListener("input",chk);chk();' +
    'document.getElementById("s").onclick=function(){' +
    'location.href="pebblejs://close#"+encodeURIComponent(JSON.stringify({text:t.value,mirror:m.checked}));};' +
    '</script></body></html>';
}

Pebble.addEventListener('showConfiguration', function () {
  var text = localStorage.getItem(STORE_KEY) || '';
  var mirror = localStorage.getItem(MIRROR_KEY) === '1';
  Pebble.openURL('data:text/html;charset=utf-8,' + encodeURIComponent(configPage(text, mirror)));
});

Pebble.addEventListener('webviewclosed', function (e) {
  if (!e || !e.response) return;  // abgebrochen
  var raw;
  try { raw = decodeURIComponent(e.response); } catch (err) { raw = e.response; }
  var text = raw, mirror = localStorage.getItem(MIRROR_KEY) === '1';
  try {
    var o = JSON.parse(raw);
    if (o && typeof o.text === 'string') { text = o.text; mirror = !!o.mirror; }
  } catch (err) { /* alter Stand: nur Text */ }
  var r = parse(text);
  if (text.trim().charAt(0) === '{' && r.figs.length) text = serialize(r);  // Code als Text speichern
  localStorage.setItem(STORE_KEY, text);
  localStorage.setItem(MIRROR_KEY, mirror ? '1' : '0');
  sendToWatch(r);
});
