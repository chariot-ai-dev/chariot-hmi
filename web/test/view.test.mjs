// node --test web/test/view.test.mjs
import assert from "node:assert/strict";
import {readFileSync} from "node:fs";
import test from "node:test";
import {ageText, reasonText, view} from "../page/view.js";

const data = {
  mode: {name: "self_driving", reason: null}, drive: {level: "NORMAL", reason: null},
  chair: {speed_mps: 0.5, front_m: 1, rear_m: 1, half_width_m: 1}, map: {cell_m: 1, front_m: 1, left_m: 1, rows: ["."], made_by: "simulator"},
  objects: {made_by: "simulator", list: []}, path: {points: []},
};
function answer(change = {}, age = {}, source = "simulation") {
  const parts = {};
  for (const [n, d] of Object.entries({...data, ...change})) if (d !== undefined) parts[n] = {age_ms: age[n] ?? 50, source, data: d};
  return {schema: 1, old_after_ms: 1000, parts, refused: {count: 0, last: null}};
}
const mode = (name, reason = null) => ({mode: {name, reason}});
const drive = (level, reason = null) => ({drive: {level, reason}});
const speed = (v) => ({chair: {...data.chair, speed_mps: v}});
const says = (change, age) => { const v = view(answer(change, age), 0); return [v.word, v.line, v.tone]; };

test("each mode has one large word and its reason", () => {
  assert.deepEqual(says(), ["Driving itself", "", "go"]);
  assert.deepEqual(says(mode("manual")), ["You drive", "", "person"]);
  assert.deepEqual(says(mode("handed_over", "crossing")), ["Please take over", "A road crossing is ahead", "stop"]);
  assert.deepEqual(says({...mode("stopped", "person_stop"), ...speed(0)}), ["Stopped", "You said stop", "stop"]);
  assert.deepEqual(says({...mode("stopped"), ...speed(0)}), ["Stopped", "No reason given", "stop"]);
});
test("a chair that still moves is not called stopped", () => {
  assert.equal(says({...mode("stopped", "person_stop"), ...speed(0.5)})[0], "Stopping");
  assert.equal(says({...drive("STOP", "map_old"), ...speed(-0.3)})[0], "Stopping");
  assert.equal(says({...drive("STOP", "map_old"), chair: null})[0], "Stopping");
  assert.equal(says({...drive("STOP", "map_old"), ...speed(0)})[0], "Stopped");
});
test("the drive level", () => {
  assert.deepEqual(says(drive("DEFENSIVE", "camera_lost:front_left")), ["Driving carefully", "Front left camera not working", "care"]);
  assert.deepEqual(says({...mode("manual"), ...drive("STOP", "map_old")})[1], "Self-driving is limited: the map is too old");
  assert.deepEqual(says({drive: undefined}), ["Driving itself", "Not known whether everything works", "care"]);
  const v = view(answer({...mode("handed_over", "road"), ...drive("DEFENSIVE", "camera_lost:rear_left")}), 0);
  assert.equal(v.line, "A road is ahead");
  assert.deepEqual(v.troubles, ["Rear left camera not working"], "a fault is not lost behind another reason");
});
test("an old mode is never shown as the present one", () => {
  const v = view(answer({}, {mode: 4000}), 0);
  assert.equal(v.word, "Not known");
  assert.equal(v.line, "4.0 s ago: Driving itself");
  assert.equal(v.tone, "none");
  assert.ok(v.troubles.includes("Who drives: old, 4.0 s") && v.old);
  assert.equal(says({mode: null})[0], "Not known");
});
test("old or missing parts are not handed to the drawing, and are named", () => {
  const v = view(answer({path: undefined, chair: null}, {map: 1001, objects: 999}), 0);
  assert.deepEqual(Object.keys(v.now).sort(), ["drive", "mode", "objects"]);
  assert.deepEqual(v.troubles, ["Chair: missing", "Map: old, 1.0 s", "Planned path: missing"]);
  assert.equal(v.age, "Data 1.0 s old");
});
test("the age goes on when the server is silent", () => {
  assert.equal(view(answer(), 500).word, "Driving itself");
  const v = view(answer(), 1001);
  assert.deepEqual([v.word, v.now, v.troubles[0], v.old], ["Not known", {}, "No connection to the display program", true]);
  const n = view(null, 0);
  assert.deepEqual([n.word, n.age, n.old, n.band], ["Not known", "No data", true, "SIMULATION – not a real chair"]);
});
test("the band and the missing visual model", () => {
  assert.equal(view(answer(), 0).seen, "No visual model: the simulator tells what is there, no camera sees it");
  const made = (m, o) => view(answer({map: {...data.map, made_by: m}, objects: {list: [], made_by: o}}), 0).seen;
  assert.equal(made("visual_model", "simulator").startsWith("No visual model"), true);
  assert.equal(made("depth", "visual_model"), "No visual model: shapes only, from distance");
  assert.equal(made("visual_model", "visual_model"), "");
  assert.ok(view(answer({}, {}, "example"), 0).band.startsWith("EXAMPLE"));
  const mix = answer(); mix.parts.map.source = "example";
  assert.equal(view(mix, 0).band, "EXAMPLE – made-up data, no simulation – mixed with simulation");
});
test("refused data is reported", () => {
  const a = answer(); a.refused = {count: 3, last: "not a JSON line"};
  assert.ok(view(a, 0).troubles.includes("Data refused 3 times: not a JSON line"));
});
test("reasons: every word of FEED.md has plain words; others are shown as they come", () => {
  const rows = readFileSync(new URL("../FEED.md", import.meta.url), "utf8").split("## Reasons")[1].matchAll(/^\| `([a-z_:]+)` \| ([^|]+) \|/gm);
  let n = 0;
  for (const [, code, words] of rows) { assert.equal(reasonText(code), words.trim()); ++n; }
  assert.equal(n, 12);
  for (const c of ["map_old", "objects_old", "link_lost", "planner_lost", "position_lost"]) assert.ok(!reasonText(c).startsWith("Reason:"), c);
  assert.equal(reasonText("wheel_stuck:left"), "Reason: wheel stuck, left");
  assert.equal(reasonText("camera_lost:roof"), "Reason: camera lost, roof");
  assert.equal(reasonText("constructor"), "Reason: constructor");
  assert.equal(reasonText("camera_lost:constructor"), "Reason: camera lost, constructor");
});
test("ages", () => assert.deepEqual([90, 9990, 15000, 200000].map(ageText), ["0.1 s", "10.0 s", "15 s", "3 min"]));
