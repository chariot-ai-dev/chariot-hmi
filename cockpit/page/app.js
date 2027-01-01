// The page: shows the newest picture, state and log, and sends the stick 20 times a second while this browser drives.
import {KEYS, fromKeys, fromDrag, fromPad} from './stick.js';
import {Ear, WORDS, lamps, play} from './signals.js';

const $ = id => document.getElementById(id);
const OLD_MS = 1000, SEND_MS = 50;
let view = 'egg', shown = {number: -1, at: 0, age: Infinity}, rate = 0, url = null;
let token = null, n = 0, flying = 0, driving = false;
let held = {}, drag = null, from = null, away = false, run = null;
const down = {space: false, wheel: false, touch: false, mouse: false};       // who holds the button on the stick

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
    const mine = token;                                        // an answer to a question from before the seat was taken says nothing of it
    try {
      const s = await (await fetch(`/state?after=${since}`, {headers: mine ? {'X-Driver': mine} : {}, signal: AbortSignal.timeout(1500)})).json();
      if (mine === token) draw(s);
    } catch (e) { $('next').textContent = ''; }                 // silence() says it
    await wait(100);
  }
}
// The state is the chair's own, word for word. Here it only gets its sign; its colour is in style.css
const SIGNS = {brake: 'P', ready: '✓', hand: '▲', back: '▼', let_go: '◎', automatic: 'A', waiting: 'A', stopping: '▮▮', stopped: '✕', handed: '⇄', none: '?'};
const NEWS_MS = 500;                                           // without news for so long the last state is not shown any more
let heard = -Infinity;
function say(state, word, small) {
  if ($('say').dataset.state !== state) $('say').dataset.state = state;
  if ($('word').textContent !== word) $('word').textContent = word;
  $('sign').textContent = SIGNS[state] || '…';
  $('numbers').textContent = small;
}
function numbers(s) {
  const out = [];
  if (s.state === 'automatic' || s.state === 'waiting') {
    const held = s.speed < s.wished - 0.05 && s.why;
    out.push(`Speed ${s.speed.toFixed(1)} m/s, wished ${s.wished.toFixed(1)}${held ? '. Slower: ' + s.why : ''}`);
    out.push(`${s.fork ? `Fork in ${s.fork.in.toFixed(0)} m (${s.fork.ways.join(', ')})` : 'Next fork'}: ${s.choice || 'straight on'}`, `Drives: ${s.drives}`);
  } else out.push(`Speed ${s.speed.toFixed(1)} m/s${s.why && ['hand', 'back', 'let_go'].includes(s.state) ? '. Slower: ' + s.why : ''}`);
  out.push(`Parking brake ${s.brake ? 'closed' : 'open'} · picture ${isFinite(age()) ? Math.round(age()) + ' ms old, ' + rate.toFixed(0) + ' /s' : 'none'}`);
  return out.join('\n');
}
function silence() {
  if (performance.now() - heard > NEWS_MS) { say('none', 'NO CONNECTION', 'No news from the chair. What it does now is not known here'); $('fill').style.setProperty('--ready', 0); }
}
function draw(s) {
  if (run && s.run !== run) return location.reload();          // another run, and maybe another page
  run = s.run;
  if (s.speed === undefined) { heard = performance.now(); say('starting', 'STARTING', s.why || ''); }
  else if (s.news_ms < NEWS_MS) {
    heard = performance.now() - s.news_ms;
    say(s.state, s.word, numbers(s));
    $('fill').style.setProperty('--ready', s.state === 'hand' ? s.ready : 0);
  }
  $('source').textContent = s.source ? `· Lines and objects: ${s.source}` : '';
  if (driving && s.driver !== 'you') { driving = false; token = null; }
  $('code').hidden = driving;
  $('drive').textContent = driving ? 'You drive · give back' : 'Drive';
  $('drive').classList.toggle('mine', driving);
  $('does').textContent = s.press || '';
  $('next').textContent = driving ? s.next || '' : s.driver === 'other' ? 'Someone else drives. You can watch' : 'Press Drive to take the stick';
  $('place').hidden = !driving;
  $('who').textContent = driving ? 'Your hand is on the stick' : refusal || (s.driver === 'other' ? 'Watching: someone else drives' : 'Watching: nobody drives');
  for (const id of ['stick', 'press']) $(id).classList.toggle('off', !driving);
  parking(s);
  signals(s);
  const box = $('events').closest('div'), end = !box.held;
  // It follows the news unless somebody scrolled up in it. (Asked by the distance to the end alone, a few lines at once stopped it for good.)
  box.onwheel = box.onpointerup = box.onkeyup = () => setTimeout(() => { box.held = box.scrollTop + box.clientHeight < box.scrollHeight - 30; }, 150);
  for (const e of s.events) {
    since = e.n;
    const row = $('events').insertRow();
    for (const k of ['time', 'who', 'asked', 'did', 'why']) row.insertCell().textContent = e[k];
    if ($('events').rows.length > 400) $('events').deleteRow(0);
  }
  if (s.events.length && end) box.scrollTop = box.scrollHeight;
}

// ---- parking, and wishes in words: the way a voice assistant takes too (POST /ask)
let touched = null;
const ask = m => { post('/ask', m).catch(() => {}); touched = null; };
function parking(s) {
  const q = s.parking || {};
  $('park').hidden = !driving;
  if (q.asks) touched = null;
  $('ask').textContent = q.asks || (q.busy ? (s.word === 'PARKING' ? 'I am parking' : 'I look …') : touched ? 'How shall I stand there?' : 'Touch a place in the EGG picture to park there');
  $('answer').hidden = !q.asks;
  $('stands').hidden = !touched;
  $('mark').hidden = !touched;
}
$('picture').onclick = e => {
  const box = $('picture'), b = box.getBoundingClientRect(), w = box.naturalWidth, h = box.naturalHeight, k = Math.min(b.width / w, b.height / h);
  const u = (e.clientX - b.x - (b.width - w * k) / 2) / (w * k), v = (e.clientY - b.y - (b.height - h * k) / 2) / (h * k);
  if (!driving || view !== 'egg' || !(u > 0 && u < 1 && v > 0 && v < 1)) return;
  touched = {u, v, seen: shown.number};
  $('mark').style.left = `${e.clientX - b.x}px`; $('mark').style.top = `${e.clientY - b.y}px`;
};
$('park').onsubmit = e => {
  e.preventDefault();
  const b = e.submitter;
  if (b && b.dataset.stand) ask({intent: 'PARK', spot: 'TOUCHED', stand: b.dataset.stand, ...touched});
  else if (b && b.dataset.intent) ask({intent: b.dataset.intent});
  else if ($('words').value) { ask({say: $('words').value, ...touched}); $('words').value = ''; }
  if (document.activeElement) document.activeElement.blur();
};

// ---- lamps and sounds. A browser plays nothing before the first press or key on the page
let shining = null, sounded = '', until = 0, audio = null, mute = false;
const ear = new Ear();
function signals(s) {
  const q = s.signals && s.news_ms < NEWS_MS ? s.signals : null;
  shining = q && {...q, at: performance.now() - s.news_ms};
  const sound = q && ear.hears(q);
  if (sound) {
    sounded = WORDS[sound]; until = performance.now() + 1200;
    if (audio && !mute) play(audio, sound);
  }
  $('sound').textContent = !q ? (s.speed === undefined ? '' : 'No lamps here') : performance.now() < until ? '♪ ' + sounded : q.why;
  $('horn').disabled = !driving || !q;
  for (const b of $('light').children) { b.disabled = !driving || !q; b.classList.toggle('on', b.dataset.light === s.light); }
}
function shine() {
  const ms = shining ? performance.now() - shining.at : Infinity, on = ms < NEWS_MS ? lamps(shining, ms) : {};
  for (const i of $('lamps').children) i.classList.toggle('on', !!on[i.dataset.lamp]);
}
const honk = () => { if (driving) post('/horn', {}).catch(() => {}); };
// at the press, and without the focus: Space is the button on the stick
$('horn').onpointerdown = e => { if (e.button === 0) honk(); };
$('horn').onmousedown = e => e.preventDefault();
$('horn').onclick = e => { if (e.detail === 0) honk(); $('horn').blur(); };
$('light').onclick = e => { if (e.target.dataset.light) { post('/light', {light: e.target.dataset.light}).catch(() => {}); e.target.blur(); } };
$('mute').onclick = () => { mute = !mute; $('mute').textContent = mute ? 'Sound off' : 'Sound on'; $('mute').blur(); };
for (const k of ['pointerdown', 'keydown']) addEventListener(k, () => { try { audio ??= new AudioContext(); if (audio.state === 'suspended') audio.resume(); } catch (e) { /* it stays silent */ } }, true);

// ---- the seat. The code comes after the # of the link: a browser never sends that part
let refusal = '';
$('code').value = decodeURIComponent(location.hash.slice(1));
$('seat').onsubmit = async e => {
  e.preventDefault();
  if (driving) {
    driving = false;
    release();
    await post('/leave', {}).catch(() => {});
    token = null;
    return;
  }
  try {
    const r = await (await post('/drive', {code: $('code').value})).json();
    refusal = r.why ? 'Watching: ' + r.why : '';
    if (r.token) { token = r.token; n = 0; driving = true; release(); away = false; $('drive').blur(); }
  } catch (err) { refusal = 'Watching: no connection'; }
};
addEventListener('pagehide', () => { if (driving) post('/leave', {}, {keepalive: true}); });

// ---- the stick and the one button on it
function release() { held = {}; drag = from = null; for (const k in down) down[k] = false; }
function stick() {
  const pads = navigator.getGamepads ? [...navigator.getGamepads()].filter(Boolean) : [];
  let w = drag || fromKeys(held, performance.now()), button = Object.values(down).some(Boolean);
  for (const p of pads) {
    const g = fromPad(p);
    button = button || g.button;
    if (!drag && !Object.keys(held).length && (g.forward || g.right)) w = g;
  }
  return {forward: w.forward, right: w.right, button};
}
setInterval(() => {
  silence();
  shine();
  const w = driving ? stick() : {forward: 0, right: 0, button: false}, r = $('stick').clientWidth / 2 - $('knob').offsetWidth / 2;
  $('knob').style.transform = `translate(${w.right * r}px, ${-w.forward * r}px)`;
  $('stick').classList.toggle('pressed', w.button);
  $('old').hidden = age() < OLD_MS;
  $('old').textContent = isFinite(age()) ? `Old picture: ${(age() / 1000).toFixed(1)} s` : 'No picture';
  if (!driving || flying > 3) return;                          // silence: the chair stops by itself, in automatic too
  ++flying;
  post('/stick', {n: ++n, ...w, seen: shown.number, away: away || document.hidden}, {signal: AbortSignal.timeout(1000)}).catch(() => {}).finally(() => --flying);
}, SEND_MS);

const typing = e => /^(INPUT|TEXTAREA)$/.test(e.target.tagName);
addEventListener('keydown', e => {
  if (!driving || typing(e)) return;
  if (e.code === 'Space') { down.space = true; e.preventDefault(); }
  else if (e.code === 'KeyH' && !e.ctrlKey && !e.metaKey && !e.altKey) { if (!e.repeat) honk(); }
  else if (KEYS[e.code]) { held[e.code] ??= performance.now(); e.preventDefault(); }
});
addEventListener('keyup', e => { if (e.code === 'Space') { down.space = false; if (driving && !typing(e)) e.preventDefault(); } delete held[e.code]; });
// the page is not in front: the chair stops, and the next touch, key or click here ends that
const back = () => { away = false; };
addEventListener('blur', () => { release(); away = true; });
document.addEventListener('visibilitychange', () => { release(); away = document.hidden; });
for (const k of ['focus', 'pointerdown', 'mousedown', 'keydown']) addEventListener(k, back, true);

const pad = $('stick');
const throwOf = () => pad.getBoundingClientRect().width / 2 - $('knob').offsetWidth / 2;
const follow = e => { const b = pad.getBoundingClientRect(); drag = fromDrag(e.clientX - b.x - b.width / 2, e.clientY - b.y - b.height / 2, throwOf()); };
// A mouse: the wheel button held is the hand on the stick with its button pressed: the stick goes with the mouse, from where it was pressed,
// anywhere on the page; let go, both are let go. The left button drags the stick alone, for the wishes in automatic. The two buttons come as mousedown and mouseup each;
// pointerdown would come only for the first. `buttons` (1 left, 4 wheel) in every move mends what was let go where no event reached us.
let mouse = false;                                             // and `from`: where the wheel button took the stick
pad.addEventListener('mousedown', e => { if (e.button === 0) { mouse = driving; if (mouse) follow(e); e.preventDefault(); } });
$('press').addEventListener('mousedown', e => { if (e.button === 0) down.mouse = driving; });
addEventListener('mousedown', e => { if (e.button === 1 && driving) { down.wheel = true; if (!mouse) from = [e.clientX, e.clientY]; e.preventDefault(); } }, {capture: true, passive: false});
addEventListener('mouseup', e => {
  if (e.button === 0) { if (mouse) { drag = null; from = down.wheel ? [e.clientX, e.clientY] : null; } mouse = down.mouse = false; }
  if (e.button === 1) { down.wheel = false; if (from) drag = from = null; if (driving) e.preventDefault(); }
}, true);
addEventListener('mousemove', e => {
  if (mouse && !(e.buttons & 1)) { mouse = false; drag = null; }
  if (!(e.buttons & 1)) down.mouse = false;
  down.wheel = driving && !!(e.buttons & 4);
  if (from && !down.wheel) drag = from = null;
  if (mouse) follow(e);
  else if (from) drag = fromDrag(e.clientX - from[0], e.clientY - from[1], throwOf());
}, true);
for (const k of ['auxclick', 'paste']) addEventListener(k, e => { if (driving && (k === 'paste' || e.button === 1)) e.preventDefault(); }, true);
// Fingers and pens: one on the stick, another on the button
const finger = (el, on, move, off) => {
  let id = null;
  el.addEventListener('pointerdown', e => {
    if (e.pointerType === 'mouse' || id !== null || !driving) return;
    id = e.pointerId; el.setPointerCapture(id); e.preventDefault(); on(e);
  });
  el.addEventListener('pointermove', e => { if (e.pointerId === id) move(e); });
  for (const k of ['pointerup', 'pointercancel', 'lostpointercapture']) el.addEventListener(k, e => { if (e.pointerId === id) { id = null; off(); } });
};
finger(pad, follow, e => { if (drag) follow(e); }, () => { drag = null; });
finger($('press'), () => { down.touch = true; }, () => {}, () => { down.touch = false; });
for (const el of [pad, $('press')]) el.oncontextmenu = e => e.preventDefault();
$('press').onkeydown = $('press').onkeyup = e => { if (e.code === 'Space') e.preventDefault(); };
$('switch').onclick = e => { if (e.target.dataset.view) { show(e.target.dataset.view); e.target.blur(); } };
$('place').onclick = () => { post('/place', {}).catch(() => {}); $('place').blur(); };

show('egg');
pictures();
state();
