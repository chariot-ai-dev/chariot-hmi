// The chair's lamps and sounds, without a page: which lamp is lit now, and what a sound is made of. What is shown and heard decides the chair.

// A blinker is on while the phase, counted on from when the state was so, is in the first ON_MS of each period. MS: how old the state is
export const lit = (s, ms) => s.period_ms > 0 && (s.phase_ms + ms) % s.period_ms < s.on_ms;
export const lamps = (s, ms) => ({left: s.left && lit(s, ms), right: s.right && lit(s, ms), stop: s.stop, tail: s.tail, back: s.back});

export const WORDS = {chime: 'CHIME: may I pass?', horn: 'HORN', back: 'BEEP: backing'};
// [{at s, for s, hz, loud 0..1, wave}]
export const NOTES = {
  chime: [{at: 0, for: 0.5, hz: 659, loud: 0.22, wave: 'sine'}, {at: 0.18, for: 0.7, hz: 880, loud: 0.2, wave: 'sine'}],
  horn: [{at: 0, for: 0.4, hz: 392, loud: 0.16, wave: 'square'}, {at: 0, for: 0.4, hz: 494, loud: 0.16, wave: 'square'}],
  back: [{at: 0, for: 0.18, hz: 1000, loud: 0.07, wave: 'sine'}]
};

// Tells each new sound once. What was sounded before this page looked is not made up for.
export class Ear {
  constructor() { this.seq = null; }
  hears(s) {
    const fresh = this.seq !== null && s.sound_seq !== this.seq && s.sound in NOTES;
    this.seq = s.sound_seq;
    return fresh ? s.sound : null;
  }
}

export function play(audio, sound) {
  for (const n of NOTES[sound]) {
    const o = audio.createOscillator(), g = audio.createGain(), t = audio.currentTime + n.at;
    o.type = n.wave; o.frequency.value = n.hz;
    g.gain.setValueAtTime(0.0001, t);
    g.gain.exponentialRampToValueAtTime(n.loud, t + 0.02);                 // no click
    if (n.wave === 'square') g.gain.setValueAtTime(n.loud, t + n.for - 0.03);      // a horn holds, a chime rings out
    g.gain.exponentialRampToValueAtTime(0.0001, t + n.for);
    o.connect(g).connect(audio.destination);
    o.start(t); o.stop(t + n.for + 0.02);
  }
}
