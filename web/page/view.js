// view.js: from the server's answer to the few things the page shows. No drawing, no clock of its own: tested with node.
// Rule: what is old or missing is never shown as if it were now.

const PLACES = {
  front_left: "front left", front_right: "front right", rear_left: "rear left", rear_right: "rear right",
  front: "front", rear: "rear", left: "left", right: "right",
};

// Why the self-driven way ends or does not start, and why the chair waits or goes slowly: the words of chariot-intent
// (behaviour/domains/capacity.llp, types `end` and `cause`; the person's stop; nav_domain.llp).
const REASONS = {
  crossing: "A road crossing is ahead",
  road: "A road is ahead",
  unknown: "The way ahead is not known",
  over_edge: "Part of the chair is on a road",
  no_room: "There is not enough room",
  person: "A person drives",
  narrow: "The way is narrow",
  person_stop: "You said stop",
  person_ahead: "A person is close",
  group_ahead: "People block the way",
  blocked: "The way is blocked",
};

// Faults, `what:where`: the words of the fault handling in chariot-motion.
const FAULTS = {
  camera_lost: (place) => `${place ? cap(place) + " camera" : "A camera"} not working`,
  map_old: () => "The map is too old",
  objects_old: () => "Objects are not up to date",
  link_lost: () => "No connection to the chair's controller",
  planner_lost: () => "Route planning not working",
  position_lost: () => "The chair's position is not known",
};

const cap = (s) => s.charAt(0).toUpperCase() + s.slice(1);

export function reasonText(code) {
  if (code === null || code === undefined) return "No reason given";
  if (Object.hasOwn(REASONS, code)) return REASONS[code];
  const [what, where] = code.split(":");
  if (Object.hasOwn(FAULTS, what) && (where === undefined || Object.hasOwn(PLACES, where))) return FAULTS[what](where && PLACES[where]);
  return `Reason: ${code.replaceAll("_", " ").replace(":", ", ")}`;   // not a word this page knows: shown as it came
}

const NAMES = {mode: "Who drives", drive: "Drive level", chair: "Chair", map: "Map", objects: "Objects", path: "Planned path"};

export function ageText(ms) {
  if (ms < 10000) return `${(ms / 1000).toFixed(1)} s`;
  return ms < 120000 ? `${Math.round(ms / 1000)} s` : `${Math.round(ms / 60000)} min`;
}

// answer: the last good /state, or null; since_ms: the time since it was asked for.
export function view(answer, since_ms) {
  const limit = answer ? answer.old_after_ms : 1000;
  const lost = !answer || since_ms > limit;
  const now = {}, last = {}, troubles = [];
  let oldest = null;
  for (const part of Object.keys(NAMES)) {
    const p = answer && answer.parts[part];
    if (!p || p.data === null) {
      if (!lost) troubles.push(`${NAMES[part]}: missing`);
      continue;
    }
    const age = p.age_ms + since_ms;
    oldest = Math.max(oldest ?? 0, age);
    if (age > limit) {
      last[part] = {data: p.data, age};
      if (!lost) troubles.push(`${NAMES[part]}: old, ${ageText(age)}`);
    } else {
      now[part] = p.data;
    }
  }
  if (lost) troubles.unshift("No connection to the display program");
  if (answer && answer.refused.count) troubles.push(`Data refused ${answer.refused.count} times: ${answer.refused.last}`);
  const said = word(now, last);
  if (now.drive && now.drive.level !== "NORMAL") {        // a fault that the large words do not name
    const fault = reasonText(now.drive.reason);
    if (!said.line.toLowerCase().includes(fault.toLowerCase())) troubles.push(fault);
  }
  return {...said, ...origin(answer, now), now, troubles, age: oldest === null ? "No data" : `Data ${ageText(oldest)} old`,
          old: lost || oldest === null || oldest > limit};
}

// One large word, one line under it, and a tone: go, care, stop, person, none.
function word(now, last) {
  const mode = now.mode, drive = now.drive;
  if (!mode) {
    const l = last.mode;
    return {word: "Not known", tone: "none", line: l ? `${ageText(l.age)} ago: ${MODE_WORDS[l.data.name]}` : "No data about who drives"};
  }
  const moves = now.chair && Math.abs(now.chair.speed_mps) >= 0.05;
  const fault = drive && drive.level !== "NORMAL" ? reasonText(drive.reason) : null;
  switch (mode.name) {
    case "manual":
      return {word: MODE_WORDS.manual, tone: "person", line: fault ? `Self-driving is limited: ${lower(fault)}` : mode.reason ? reasonText(mode.reason) : ""};
    case "handed_over":
      return {word: MODE_WORDS.handed_over, tone: "stop", line: reasonText(mode.reason)};
    case "stopped":
      return {word: moves ? "Stopping" : MODE_WORDS.stopped, tone: "stop", line: mode.reason === null && fault ? fault : reasonText(mode.reason)};
    default:
      if (!drive) return {word: MODE_WORDS.self_driving, tone: "care", line: "Not known whether everything works"};
      if (drive.level === "STOP") return {word: now.chair && !moves ? "Stopped" : "Stopping", tone: "stop", line: fault};
      if (drive.level === "DEFENSIVE") return {word: "Driving carefully", tone: "care", line: fault};
      return {word: MODE_WORDS.self_driving, tone: "go", line: mode.reason ? reasonText(mode.reason) : ""};
  }
}
const MODE_WORDS = {manual: "You drive", self_driving: "Driving itself", stopped: "Stopped", handed_over: "Please take over"};
const lower = (s) => s.charAt(0).toLowerCase() + s.slice(1);

// The band at the top: never a real chair, and who made the picture.
function origin(answer, now) {
  const sources = new Set(answer ? Object.values(answer.parts).map((p) => p.source) : []);
  const band = sources.has("example") ? "EXAMPLE – made-up data, no simulation" : "SIMULATION – not a real chair";
  const made = new Set(["map", "objects"].filter((p) => now[p]).map((p) => now[p].made_by));
  let seen = "";
  if (made.has("simulator")) seen = "No visual model: the simulator tells what is there, no camera sees it";
  else if (made.has("depth")) seen = "No visual model: shapes only, from distance";
  return {band: sources.size > 1 ? band + " – mixed with simulation" : band, seen};
}
