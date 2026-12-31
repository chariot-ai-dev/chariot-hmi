// The page: shows the newest picture, state and log, and sends the stick 20 times a second while this browser drives.
import {KEYS, fromKeys, fromDrag, fromPad} from './stick.js';

const $ = id => document.getElementById(id);
const OLD_MS = 1000, SEND_MS = 50;
let view = 'egg', shown = {number: -1, at: 0, age: Infinity}, rate = 0, url = null;
let token = null, n = 0, flying = 0, driving = false;
let held = {}, drag = null, pressed = false;

const wait = ms => new Promise(r => setTimeout(r, ms));
const post = (path, body, more) => fetch(path, {method: 'POST', headers: {'Content-Type': 'application/json', ...(token ? {'X-Driver': token} : {})},
  body: JSON.stringify(body), ...more});
const age = () => shown.age + performance.now() - shown.at;

// ---- pictures: the next one is asked for when the last one is here, so none can queue up on a slow line
async function pictures() {
  for (;;) {
    const v = view, t0 = performance.now();
    try {
      const r = await fetch(`/picture/${v}?after=${shown.number}`);
      if (r.status === 200) {
        const body = await r.blob(), t = performance.now();
        if (v !== view) continue;
        const next = URL.createObjectURL(body);
        $('picture').src = next;
        if (url) URL.revokeObjectURL(url);
        url = next;
        rate = 0.9 * rate + 0.1 * 1000 / Math.max(1, t - shown.at);
        shown = {number: +r.headers.get('X-Number'), at: t, age: +r.headers.get('X-Age-Ms')};
      } else if (r.status !== 204) await wait(500);
    } catch (e) { await wait(500); }
    if (performance.now() - t0 < 5) await wait(5);
  }
}
function show(v) {
  view = v;
  shown = {number: -1, at: performance.now(), age: Infinity};
  for (const b of $('switch').children) b.classList.toggle('on', b.dataset.view === v);
}

// ---- state and log
let since = 0;
async function state() {
  for (;;) {
    try {
      const s = await (await fetch(`/state?after=${since}`, {headers: token ? {'X-Driver': token} : {}})).json();
      draw(s);
    } catch (e) { say('none', 'No connection', 'The cockpit does not answer'); }
    await wait(150);
  }
}
function say(tone, word, line) { $('say').dataset.tone = tone; $('word').textContent = word; $('line').textContent = line; }
function draw(s) {
  say(s.tone || 'none', s.word || 'Starting', s.why || '');
  const v = s.speed;
  $('numbers').textContent = v === undefined ? '' : `${v.toFixed(2)} m/s · brake ${s.brake ? 'on' : 'off'} · picture ${isFinite(age()) ? Math.round(age()) + ' ms old, ' + rate.toFixed(0) + ' /s' : 'none'}`;
  $('source').textContent = s.source ? `· Lines and objects: ${s.source}` : '';
  if (driving && s.driver !== 'you') { driving = false; token = null; }
  $('seat').hidden = driving;
  $('place').hidden = !driving;
  $('who').textContent = driving ? 'You drive' : refusal || (s.driver === 'other' ? 'Watching: someone else drives' : 'Watching: nobody drives');
  for (const id of ['stick', 'squeeze']) $(id).classList.toggle('off', !driving);
  const box = $('events').closest('div'), end = box.scrollTop + box.clientHeight > box.scrollHeight - 30;
  for (const e of s.events) {
    since = e.n;
    const row = $('events').insertRow();
    for (const k of ['time', 'who', 'asked', 'did', 'why']) row.insertCell().textContent = e[k];
    if ($('events').rows.length > 400) $('events').deleteRow(0);
  }
  if (s.events.length && end) box.scrollTop = box.scrollHeight;
}

// ---- the seat. The code comes after the # of the link: a browser never sends that part
let refusal = '';
$('code').value = decodeURIComponent(location.hash.slice(1));
$('seat').onsubmit = async e => {
  e.preventDefault();
  try {
    const r = await (await post('/drive', {code: $('code').value})).json();
    refusal = r.why ? 'Watching: ' + r.why : '';
    if (r.token) { token = r.token; n = 0; driving = true; release(); $('drive').blur(); }
  } catch (err) { refusal = 'Watching: no connection'; }
};
addEventListener('pagehide', () => { if (driving) post('/leave', {}, {keepalive: true}); });

// ---- the stick
function release() { held = {}; drag = null; pressed = false; }
function stick() {
  const pads = navigator.getGamepads ? [...navigator.getGamepads()].filter(Boolean) : [];
  let w = drag || fromKeys(held, performance.now()), squeeze = pressed;
  for (const p of pads) {
    const g = fromPad(p);
    squeeze = squeeze || g.squeeze;
    if (!drag && !Object.keys(held).length && (g.forward || g.right)) w = g;
  }
  return {forward: w.forward, right: w.right, squeeze};
}
setInterval(() => {
  const w = driving ? stick() : {forward: 0, right: 0, squeeze: false}, r = $('stick').clientWidth / 2 - $('knob').offsetWidth / 2;
  $('knob').style.transform = `translate(${w.right * r}px, ${-w.forward * r}px)`;
  $('stick').classList.toggle('squeezed', w.squeeze);
  $('old').hidden = age() < OLD_MS;
  $('old').textContent = isFinite(age()) ? `Old picture: ${(age() / 1000).toFixed(1)} s` : 'No picture';
  if (!driving || document.hidden || flying > 3) return;     // silence: the chair stops by itself
  ++flying;
  post('/stick', {n: ++n, ...w, seen: shown.number}, {signal: AbortSignal.timeout(1000)}).catch(() => {}).finally(() => --flying);
}, SEND_MS);

const typing = e => /^(INPUT|TEXTAREA)$/.test(e.target.tagName);
addEventListener('keydown', e => {
  if (!driving || typing(e)) return;
  if (e.code === 'Space') { pressed = true; e.preventDefault(); }
  else if (KEYS[e.code]) { held[e.code] ??= performance.now(); e.preventDefault(); }
});
addEventListener('keyup', e => { if (e.code === 'Space') pressed = false; delete held[e.code]; });
addEventListener('blur', release);
document.addEventListener('visibilitychange', release);

const pad = $('stick');
const follow = e => { const b = pad.getBoundingClientRect(); drag = fromDrag(e.clientX - b.x - b.width / 2, e.clientY - b.y - b.height / 2, b.width / 2 - $('knob').offsetWidth / 2); };
pad.onpointerdown = e => { pad.setPointerCapture(e.pointerId); follow(e); };
pad.onpointermove = e => { if (drag) follow(e); };
pad.onpointerup = pad.onpointercancel = pad.onlostpointercapture = () => { drag = null; };
$('squeeze').onpointerdown = e => { $('squeeze').setPointerCapture(e.pointerId); pressed = true; };
$('squeeze').onpointerup = $('squeeze').onpointercancel = $('squeeze').onlostpointercapture = () => { pressed = false; };
$('squeeze').oncontextmenu = e => e.preventDefault();
$('squeeze').onkeydown = $('squeeze').onkeyup = e => { if (e.code === 'Space') e.preventDefault(); };
$('switch').onclick = e => { if (e.target.dataset.view) { show(e.target.dataset.view); e.target.blur(); } };
$('place').onclick = () => { post('/place', {}).catch(() => {}); $('place').blur(); };

show('egg');
pictures();
state();
