// app.js: asks the server five times a second and draws. What to show is decided in view.js.
import {view} from "./view.js";

const $ = (id) => document.getElementById(id);
const canvas = $("map"), g = canvas.getContext("2d");
const colour = Object.fromEntries(["clear", "unknown", "blocked", "thing", "path", "ink"].map((n) =>
  [n, getComputedStyle(document.documentElement).getPropertyValue("--" + n).trim()]));
let answer = null, asked = 0, busy = false;

async function ask() {
  if (busy) return;
  busy = true;
  const t = performance.now();
  try {
    const r = await fetch("state", {cache: "no-store", signal: AbortSignal.timeout(800)});
    if (r.ok) { answer = await r.json(); asked = t; }
  } catch { /* the age goes on: view() says that the connection is lost */ }
  busy = false;
}

function text(id, s) { if ($(id).textContent !== s) $(id).textContent = s; }

function show() {
  const v = view(answer, performance.now() - asked);
  text("band", v.band); text("word", v.word); text("line", v.line); text("seen", v.seen); text("age", v.age);
  $("say").dataset.tone = v.tone;
  $("age").classList.toggle("old", v.old);
  $("nomap").hidden = Boolean(v.now.map);
  if ($("troubles").textContent !== v.troubles.join(""))
    $("troubles").replaceChildren(...v.troubles.map((s) => Object.assign(document.createElement("li"), {textContent: s})));
  draw(v.now);
}

// 5 m to each side at least; the chair a third up from the bottom, facing up
function draw(now) {
  const r = devicePixelRatio || 1, W = Math.round(canvas.clientWidth * r), H = Math.round(canvas.clientHeight * r);
  if (canvas.width !== W || canvas.height !== H) { canvas.width = W; canvas.height = H; }
  const m = Math.min(W / 8, H / 8), px = (x, y) => [W / 2 - y * m, H * 0.68 - x * m];
  hatch(W, H, r);
  if (now.map) {
    const {cell_m: c, front_m, left_m, rows} = now.map, s = Math.ceil(c * m);
    rows.forEach((row, i) => { for (let j = 0; j < row.length; ++j) if (row[j] !== "?") {
      const [a, b] = px(front_m - i * c, left_m - j * c);
      g.fillStyle = row[j] === "." ? colour.clear : colour.blocked;
      g.fillRect(Math.floor(a), Math.floor(b), s, s);
    } });
  }
  if (now.path && now.path.points.length > 1) {
    g.strokeStyle = colour.path; g.lineWidth = 0.12 * m; g.lineJoin = g.lineCap = "round";
    g.beginPath();
    for (const [x, y] of now.path.points) g.lineTo(...px(x, y));
    g.stroke();
  }
  for (const o of now.objects ? now.objects.list : []) {
    box(px, o.x, o.y, o.yaw, o.length_m / 2, o.length_m / 2, o.width_m / 2, colour.thing);
    const [a, b] = px(o.x, o.y);
    g.fillStyle = colour.ink; g.font = `700 ${Math.round(18 * r)}px system-ui`; g.textAlign = "center";
    g.strokeStyle = "#fff"; g.lineWidth = 4 * r;
    const name = {person: "Person", vehicle: "Vehicle", mobility: "Wheels", other: "Object"}[o.kind];
    g.strokeText(name, a, b - (Math.max(o.length_m, o.width_m) / 2) * m - 6 * r);
    g.fillText(name, a, b - (Math.max(o.length_m, o.width_m) / 2) * m - 6 * r);
  }
  if (now.chair) {
    const c = now.chair;
    box(px, 0, 0, 0, c.front_m, c.rear_m, c.half_width_m, colour.path);
    g.fillStyle = "#fff"; g.beginPath();                       // which way is forward
    g.moveTo(...px(c.front_m * 0.85, 0)); g.lineTo(...px(c.front_m * 0.35, c.half_width_m * 0.7)); g.lineTo(...px(c.front_m * 0.35, -c.half_width_m * 0.7));
    g.fill();
  }
}

function box(px, x, y, yaw, front, rear, half, fill) {
  const c = Math.cos(yaw), s = Math.sin(yaw);
  g.beginPath();
  for (const [a, b] of [[front, half], [front, -half], [-rear, -half], [-rear, half]]) g.lineTo(...px(x + c * a - s * b, y + s * a + c * b));
  g.closePath();
  g.fillStyle = fill; g.fill(); g.strokeStyle = "#fff"; g.lineWidth = 2; g.stroke();
}

function hatch(W, H, r) {
  g.fillStyle = colour.unknown; g.fillRect(0, 0, W, H);
  g.strokeStyle = "#8d9299"; g.lineWidth = 2 * r; g.beginPath();
  for (let d = -H; d < W; d += 14 * r) { g.moveTo(d, H); g.lineTo(d + H, 0); }
  g.stroke();
}

setInterval(ask, 200);
setInterval(show, 100);
ask();
