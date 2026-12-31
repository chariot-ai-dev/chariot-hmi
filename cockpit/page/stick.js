// The stick's own arithmetic, without a page: keys, a drag and a gamepad to {forward, right}, each -1..1.
export const KEYS = {
  ArrowUp: ['forward', 1], KeyW: ['forward', 1], ArrowDown: ['forward', -1], KeyS: ['forward', -1],
  ArrowRight: ['right', 1], KeyD: ['right', 1], ArrowLeft: ['right', -1], KeyA: ['right', -1]
};
const RAMP_MS = 800;                   // a held key pushes harder until then
const DEAD = 0.12;                     // of a gamepad's way: it never rests exactly in the middle

const clamp = v => Math.max(-1, Math.min(1, v));

export function fromKeys(held, now) {
  const f = {forward: 0, right: 0};
  for (const [code, since] of Object.entries(held)) f[KEYS[code][0]] += KEYS[code][1] * Math.min(1, 0.2 + (now - since) / RAMP_MS);
  return {forward: clamp(f.forward), right: clamp(f.right)};
}

export function fromDrag(dx, dy, radius) {
  const k = Math.max(radius, Math.hypot(dx, dy));
  return dead(-dy / k, dx / k);
}

export function fromPad(pad) {
  const button = [0, 1, 2, 3, 4, 5, 6, 7].some(i => pad.buttons[i] && (pad.buttons[i].pressed || pad.buttons[i].value > 0.5));   // face and shoulders
  return {...dead(-(pad.axes[1] || 0), pad.axes[0] || 0), button};
}

function dead(forward, right) {
  const n = Math.hypot(forward, right);
  if (n < DEAD) return {forward: 0, right: 0};
  const k = Math.min(1, (n - DEAD) / (1 - DEAD)) / n;
  return {forward: forward * k, right: right * k};
}
