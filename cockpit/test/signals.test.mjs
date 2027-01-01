import test from 'node:test';
import assert from 'node:assert/strict';
import {Ear, NOTES, WORDS, lamps, play} from '../page/signals.js';

const S = {left: true, right: false, stop: true, tail: false, back: false, sound: 'none', sound_seq: 0, period_ms: 667, on_ms: 333, phase_ms: 300};

test('a blinker follows the phase of the state, counted on by its age', () => {
  assert.ok(lamps(S, 0).left);
  assert.ok(!lamps(S, 50).left);
  assert.ok(lamps(S, 400).left);
  assert.ok(!lamps(S, 0).right);
  assert.ok(lamps(S, 50).stop);                                // no other lamp blinks
  assert.ok(!lamps({...S, period_ms: 0}, 0).left);
});
test('a new sound is heard once, and none from before the page looked', () => {
  const ear = new Ear();
  assert.equal(ear.hears({...S, sound: 'chime', sound_seq: 7}), null);
  assert.equal(ear.hears({...S, sound: 'horn', sound_seq: 8}), 'horn');
  assert.equal(ear.hears({...S, sound: 'horn', sound_seq: 8}), null);
  assert.equal(ear.hears({...S, sound: 'none', sound_seq: 9}), null);
});
test('each sound has a word and short notes, and the notes end', () => {
  const ended = [];
  const param = () => ({setValueAtTime() {}, exponentialRampToValueAtTime(v) { assert.ok(v > 0); }});
  const audio = {currentTime: 5, destination: {}, createGain: () => ({gain: param(), connect: x => x}),
    createOscillator: () => ({frequency: {}, connect: g => g, start() {}, stop(t) { ended.push(t); }})};
  assert.deepEqual(Object.keys(NOTES).sort(), Object.keys(WORDS).sort());
  for (const sound in NOTES) play(audio, sound);
  assert.equal(ended.length, Object.values(NOTES).flat().length);
  assert.ok(Math.max(...ended) < 6.5);
});
