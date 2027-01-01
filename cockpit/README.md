# cockpit

A page in the browser to drive the **simulated** chair by hand: the egg (or one camera), a joystick, the chair's state and a log.
Whoever moves the chair serves it; for CARLA that is `cockpit/` in chariot-workbench, which also has the command to start it all.
Nothing here knows a simulator, and nothing here reaches a real chair.

| | |
|---|---|
| `cockpit.py` | who drives, what they ask, the log, the page's server. Python's standard library only |
| `egg.cc`, `egg.py` | the engine of `surround/` for Python, with lines on the ground and a coloured map over the floor: yellow little room, red none, violet where people may be within 2 s, grey what no camera sees. `g++ -std=c++20 -O3 -fPIC -shared -pthread cockpit/egg.cc surround/surround.cc -o libegg.so` |
| `forward.py` | passes one address and port on to the cockpit's Unix socket |
| `page/` | the page, no build step |

## The joystick

A stick with one push button on top. The page only sends both; what they mean is decided by whoever moves the chair.

| | stick | button |
|---|---|---|
| mouse | drag with the left button: the stick alone | the wheel button, anywhere on the page while you drive; held, the stick goes with the mouse |
| keys | arrows or WASD | Space |
| gamepad | left stick | any face or shoulder button |
| touch | one thumb | a button beside the stick, shown only where there is no mouse |

- It is sent 20 times a second. 0.3 s of silence counts as let go.
- Each message names the picture the driver sees. If that is older than 1 s there is no wish; the button always counts.
- Page hidden or window left: a last message says so, and the chair stops.
- One browser drives, the others watch. After 5 s without a word the seat is free.
- Watching is open to everyone who reaches the address. Driving needs the code of this run. There is no encryption of its own: use it
  inside a private network only.

## Lamps and sounds

Under the state stand the chair's lamps as `status(signals=)` has them: `left right` (this side blinks; the page counts `phase_ms` on, modulo `period_ms`, lit for
`on_ms`), `stop tail back`, `why`, and `sound` (`chime horn back`) with `sound_seq`: a new number is one sound. The page makes the sounds itself, after the
first press or key on it (a browser's rule); "Sound on" turns them off for this page only. The driver alone has the horn (button, H) and the switch of the tail light.

## The interface

```python
from cockpit import Cockpit, new_code, serve
c = Cockpit(new_code(), "session.jsonl")
serve(c, "/path/ui.sock")            # or a port: 127.0.0.1 only
w = c.wish()                         # .forward .right (-1..1, + right) .button .why (None, or why there is no wish)
for at, w in c.wishes():             # every message since the last call, so that no short press is lost
for view in c.wanted():              # of rl fl egg fr rr: what somebody looks at now
    c.picture(view, number, taken, jpeg)      # taken: time.monotonic() when the world was so
c.status(state=, word=, why=, speed=, brake=, source=, ...)      # source: where lines and objects come from
c.event(who, asked=, did=, why=)     # one line of the log
c.horn, c.light                      # how often the horn was pressed; "auto", "off" or "on"
c.new_place()                        # True once when the driver asked for another place
```

`state` is one of `brake ready hand back let_go automatic stopping stopped handed` and gives the colour and the sign; `word` is shown as it
comes. The page never works out a state: after 0.5 s without news it says NO CONNECTION. More for the page: `ready` (0..1, the 2 s),
`next` (the next possible step), `press` (what the button does now), and in automatic `wished`, `choice`, `fork`, `drives`.

A page asks for the next picture when it has the last one. So none can queue up on a slow line, and each carries its age.

Tests: `python3 -m unittest discover -s cockpit/test` and `node --test cockpit/test/*.test.mjs`.
