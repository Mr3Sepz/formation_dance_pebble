// Handy-Teil: Einstellungsseite mit Textfeld, Text parsen, an die Uhr schicken.
// Es sind KEINE Choreo-Daten im Code – sie liegen nur lokal in der Pebble-App.

var STORE_KEY = 'formation_text';
var MAX_FIGS = 40;
var MAX_PAIRS = 8;

// ---- Textformat ----
// Eine Zeile (oder durch | getrennt) pro Bild:
//   Name; nr x y; nr x y; ...
// Bei getrennten Paaren zwei Punkte:  nr x1 y1 x2 y2
// Halbe Schritte mit Komma oder Punkt: -4,5 oder -4.5
// Zeilen mit # am Anfang werden ignoriert.
function parse(text) {
  var figs = [], errors = [];
  var lines = String(text || '').split(/\r?\n|\|/);
  for (var li = 0; li < lines.length; li++) {
    var line = lines[li].trim();
    if (!line || line.charAt(0) === '#') continue;
    var parts = line.split(';');
    var name = parts[0].trim();
    if (!name) { errors.push('Zeile ' + (li + 1) + ': Name fehlt'); continue; }
    var fig = { name: name, count: 0, split: 0, p: [] };
    for (var n = 0; n < MAX_PAIRS; n++) fig.p.push([[0, 0], [0, 0]]);
    var seen = {};
    for (var pi = 1; pi < parts.length; pi++) {
      var tok = parts[pi].trim();
      if (!tok) continue;
      var nums = tok.split(/\s+/).map(function (s) { return parseFloat(s.replace(',', '.')); });
      var nr = nums[0];
      var bad = nums.some(function (v) { return isNaN(v); });
      if (bad || (nums.length !== 3 && nums.length !== 5) || nr < 1 || nr > MAX_PAIRS || nr % 1) {
        errors.push('Zeile ' + (li + 1) + ' (' + name + '): "' + tok + '" verstehe ich nicht');
        continue;
      }
      if (seen[nr]) errors.push('Zeile ' + (li + 1) + ' (' + name + '): Nummer ' + nr + ' doppelt');
      seen[nr] = true;
      var h = function (v) { return Math.max(-16, Math.min(16, Math.round(v * 2))); };
      var a = [h(nums[1]), h(nums[2])];
      var b = nums.length === 5 ? [h(nums[3]), h(nums[4])] : a;
      if (nums.length === 5) fig.split = 1;
      fig.p[nr - 1] = [a, b];
      if (nr > fig.count) fig.count = nr;
    }
    if (fig.count === 0) { errors.push('Zeile ' + (li + 1) + ' (' + name + '): keine Positionen'); continue; }
    figs.push(fig);
  }
  if (figs.length > MAX_FIGS) {
    errors.push('Zu viele Bilder (' + figs.length + '), nur die ersten ' + MAX_FIGS + ' werden übertragen');
    figs = figs.slice(0, MAX_FIGS);
  }
  return { figs: figs, errors: errors };
}

// Name auf max. 39 Bytes UTF-8 kürzen (Speicher auf der Uhr)
function clipName(s) {
  while (unescape(encodeURIComponent(s)).length > 39) s = s.slice(0, -1);
  return s;
}

// ---- An die Uhr senden (nacheinander, mit Wiederholung) ----
function sendToWatch(figs) {
  var queue = [{ Total: figs.length }];
  figs.forEach(function (f, i) {
    var data = [f.count, f.split];
    for (var n = 0; n < MAX_PAIRS; n++)
      for (var k = 0; k < 2; k++)
        for (var a = 0; a < 2; a++) data.push(f.p[n][k][a] & 0xFF);
    queue.push({ Index: i, Name: clipName(f.name), Data: data });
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
  if (text) sendToWatch(parse(text).figs);
}

Pebble.addEventListener('ready', function () {
  Pebble.sendAppMessage({ Cmd: 2 });  // "Handy ist da" – Uhr fragt nach, falls leer
});

Pebble.addEventListener('appmessage', function (e) {
  if (e.payload && e.payload.Cmd === 1) sendStored();
});

// ---- Einstellungsseite (lokal erzeugt, nichts wird hochgeladen) ----
function configPage(text) {
  var parseSrc = parse.toString();
  return '<!DOCTYPE html><html><head><meta charset="utf-8">' +
    '<meta name="viewport" content="width=device-width,initial-scale=1">' +
    '<title>Formation</title><style>' +
    'body{font-family:sans-serif;margin:0;padding:14px;background:#f2f2f2;color:#111}' +
    'h1{font-size:20px;margin:0 0 8px}p,li{font-size:14px;line-height:1.35}' +
    'textarea{width:100%;box-sizing:border-box;height:45vh;font:13px monospace;padding:8px;border:1px solid #999;border-radius:6px}' +
    'button{width:100%;padding:14px;font-size:17px;border:0;border-radius:8px;background:#111;color:#fff;margin-top:10px}' +
    '#st{font-size:14px;margin:8px 0;white-space:pre-wrap}.ok{color:#080}.err{color:#b00}' +
    'code{background:#ddd;padding:1px 4px;border-radius:3px}' +
    '</style></head><body>' +
    '<h1>Formation – Positionen</h1>' +
    '<p>Eine Zeile pro Bild: <code>Name; nr x y; nr x y; …</code><br>' +
    'Getrennte Paare: <code>nr x1 y1 x2 y2</code> (A = weiter vorne)<br>' +
    'Halbe Schritte: <code>-4,5</code>. Zahlen wie im Plan – auf welcher Seite die Jury sitzt, stellst du auf der Uhr ein.</p>' +
    '<textarea id="t" spellcheck="false" autocapitalize="off" autocorrect="off"></textarea>' +
    '<div id="st"></div>' +
    '<button id="s">Speichern &amp; an Uhr senden</button>' +
    '<script>var MAX_FIGS=' + MAX_FIGS + ',MAX_PAIRS=' + MAX_PAIRS + ';' + parseSrc +
    'var t=document.getElementById("t"),st=document.getElementById("st");' +
    't.value=' + JSON.stringify(text || '') + ';' +
    'function chk(){var r=parse(t.value);st.className=r.errors.length?"err":"ok";' +
    'st.textContent=r.figs.length+" Bilder erkannt"+(r.errors.length?"\\n"+r.errors.join("\\n"):" ✓");}' +
    't.addEventListener("input",chk);chk();' +
    'document.getElementById("s").onclick=function(){' +
    'location.href="pebblejs://close#"+encodeURIComponent(t.value);};' +
    '</script></body></html>';
}

Pebble.addEventListener('showConfiguration', function () {
  var text = localStorage.getItem(STORE_KEY) || '';
  Pebble.openURL('data:text/html;charset=utf-8,' + encodeURIComponent(configPage(text)));
});

Pebble.addEventListener('webviewclosed', function (e) {
  if (!e || !e.response) return;  // abgebrochen
  var text;
  try { text = decodeURIComponent(e.response); } catch (err) { text = e.response; }
  localStorage.setItem(STORE_KEY, text);
  sendToWatch(parse(text).figs);
});
