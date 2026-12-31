import test from 'node:test';
import assert from 'node:assert/strict';
import {fromKeys, fromDrag, fromPad} from '../page/stick.js';

test('a held key pushes harder, two opposite ones not at all', () => {
  assert.ok(fromKeys({KeyW: 0}, 100).forward < 0.5);
  assert.equal(fromKeys({KeyW: 0}, 900).forward, 1);
  assert.equal(fromKeys({KeyW: 0, ArrowDown: 0}, 900).forward, 0);
  assert.equal(fromKeys({ArrowRight: 0}, 900).right, 1);
});
test('a drag up is forward, and never more than all of it', () => {
  assert.deepEqual(fromDrag(0, -500, 50), {forward: 1, right: 0});
  assert.deepEqual(fromDrag(2, 2, 50), {forward: 0, right: 0});
});
test('a gamepad at rest does nothing, a face or shoulder button is the button', () => {
  assert.deepEqual(fromPad({axes: [0.05, -0.05], buttons: [{pressed: false, value: 0}]}), {forward: 0, right: 0, button: false});
  assert.ok(fromPad({axes: [0, -1], buttons: [{pressed: true, value: 1}]}).button);
  assert.ok(!fromPad({axes: [0, 0], buttons: [...Array(8).fill({pressed: false, value: 0}), {pressed: true, value: 1}]}).button);
});
