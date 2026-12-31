# cockpit

A page in the browser to drive the **simulated** chair by hand: the egg (or one camera), a joystick, the chair's state and a log.
Whoever moves the chair serves it; for CARLA that is `cockpit/` in chariot-workbench, which also has the command to start it all.
Nothing here knows a simulator, and nothing here reaches a real chair.

| | |
|---|---|
| `cockpit.py` | who drives, what they ask, the log, the page's server. Python's standard library only |
| `egg.cc`, `egg.py` | the engine of `surround/` for Python, with lines on the ground. `g++ -std=c++20 -O3 -fPIC -shared -pthread cockpit/egg.cc surround/surround.cc -o libegg.so` |
| `forward.py` | passes one address and port on to the cockpit's Unix socket |
| `page/` | the page, no build step |

## The joystick

Two actions: **push** = a wish, **squeeze** = stop. Drag it, or use arrows / WASD and Space, or a gamepad (any button squeezes).

- It is sent 20 times a second. 0.3 s of silence counts as let go.
- Each message names the picture the driver sees. If that is older than 1 s there is no wish; a squeeze always counts.
- One browser drives, the others watch. After 5 s without a word the seat is free.
- Watching is open to everyone who reaches the address. Driving needs the code of this run. There is no encryption of its own: use it
  inside a private network only.

## The interface

```python
from cockpit import Cockpit, new_code, serve
c = Cockpit(new_code(), "session.jsonl")
serve(c, "/path/ui.sock")            # or a port: 127.0.0.1 only
w = c.wish()                         # .forward .right (-1..1, + right) .squeeze .why (None, or why there is no wish)
for view in c.wanted():              # of rl fl egg fr rr: what somebody looks at now
    c.picture(view, number, taken, jpeg)      # taken: time.monotonic() when the world was so
c.status(word=, tone=, why=, speed=, brake=, source=)      # tone: go care stop none; source: where lines and objects come from
c.event(who, asked=, did=, why=)     # one line of the log
c.new_place()                        # True once when the driver asked for another place
```

A page asks for the next picture when it has the last one. So none can queue up on a slow line, and each carries its age.

Tests: `python3 -m unittest discover -s cockpit/test` and `node --test cockpit/test/stick.test.mjs`.
