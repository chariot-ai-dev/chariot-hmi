# The feed of the display, version 1

One JSON object per line, UTF-8. Each line carries **one part**, so different programs can feed the display: motion the mode and the
path, the map its cells.

```json
{"schema": 1, "part": "mode", "source": "simulation", "age_ms": 40, "data": {"name": "handed_over", "reason": "crossing"}}
```

| key | |
|---|---|
| `schema` | 1 |
| `part` | one of the parts below |
| `source` | `simulation`, or `example` for made-up data. There is no value for a real chair: this display is not made for one |
| `age_ms` | how old the data was when the line was written, in real time. Not a time stamp: the display never compares clocks |
| `data` | the part, or `null`: "I have nothing now" |

Send every part again at least **twice a second**, also when it has not changed. A part older than 1 s is not drawn any more and is named as old.
A line that breaks a rule is refused as a whole, counted, and shown on the page; unknown keys count as broken.
`web/display.py --check < feed.jsonl` says what is wrong with a feed. The rules are in `display.py`, function `parse`.

Frame of all positions: the chair's `base_link`, the middle of the driven axle, x forward, y **left**, metres and radians.

| part | data |
|---|---|
| `mode` | `name`: `manual`, `self_driving`, `stopped`, `handed_over`. `reason`: a word or `null` |
| `drive` | `level`: `NORMAL`, `DEFENSIVE`, `STOP`. `reason`: a word or `null` |
| `chair` | `speed_mps`; the outline `front_m`, `rear_m`, `half_width_m`, from the master's `config/geometry/plant/chair_plant.geometry.json` |
| `map` | `cell_m`; `front_m`, `left_m`: x of the first row's front edge and y of the first column's left edge; `rows`: texts of one length, the first row farthest ahead, the first cell farthest left: `.` clear, `?` unknown, `#` blocked; `made_by`. At most 400 x 400 |
| `objects` | `made_by`; `list` of `kind` (`person`, `vehicle`, `mobility`, `other`), `x`, `y`, `yaw`, `length_m`, `width_m`. An empty list means: looked, and there is nothing |
| `path` | `points`: `[[x, y], ...]` from the chair on. An empty list: no path planned |

`made_by` says who knows this: `simulator` (its own truth), `depth` (shapes from distance, no visual model), `visual_model` (a **fitted** model).
A cell is clear only when it was seen and found clear; what is old in the map is `?`.

## Reasons

A word of small letters, digits and `_`, or `what:where`. The page has plain words for these and shows any other as it comes.

| word | the page says | from |
|---|---|---|
| `crossing` | A road crossing is ahead | chariot-intent, `leg_end` / `no_start` |
| `road` | A road is ahead | the same |
| `unknown` | The way ahead is not known | the same |
| `over_edge` | Part of the chair is on a road | the same |
| `no_room` | There is not enough room | the same |
| `person` | A person drives | the same |
| `narrow` | The way is narrow | chariot-intent, `slow_for` |
| `person_stop` | You said stop | its `veto` |
| `person_ahead` | A person is close | its `walker_close`, `slow_for(person)` |
| `group_ahead` | People block the way | its `group_ahead` |
| `blocked` | The way is blocked | its `blocked` |
| `camera_lost:front_left` | Front left camera not working | faults, **proposed**; also `front_right`, `rear_left`, `rear_right` |
| `map_old`, `objects_old`, `link_lost`, `planner_lost`, `position_lost` | see `page/view.js` | faults, **proposed** |

chariot-intent's `slow_for(person)` must be sent as `person_ahead`: its `leg_end(person)` is another thing, and both are called `person`.
The words for faults are a proposal until the fault handling in chariot-motion has its own.
