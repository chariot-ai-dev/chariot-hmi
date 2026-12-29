#!/usr/bin/env python3
"""example.py: a made-up feed, to look at the display without a simulation:  web/example.py | web/display.py

Every line says source "example" and the page then says EXAMPLE. The scene is invented, the chair's outline too. It goes through all
the states: driving, carefully with a failed camera, no map for a while, a road and the hand-over, a person driving, the person's stop.
--once prints one line per part and state, without waiting."""
import argparse
import json
import math
import time

SCENE = (   # seconds, mode, reason, level, reason, speed, map
    (6, "self_driving", None, "NORMAL", None, 0.8, True),
    (6, "self_driving", None, "DEFENSIVE", "camera_lost:front_left", 0.4, True),
    (4, "self_driving", None, "STOP", "map_old", 0.0, False),
    (6, "handed_over", "crossing", "NORMAL", None, 0.0, True),
    (6, "manual", None, "NORMAL", None, 0.6, True),
    (5, "stopped", "person_stop", "NORMAL", None, 0.0, True),
)
CELL = 0.1


def rows():
    """A path 2.4 m wide with a wall on the left; to the right and far ahead nobody looked."""
    out = []
    for i in range(90):
        x, line = 7.0 - i * CELL, ""
        for j in range(80):
            y = 4.0 - j * CELL
            line += "#" if 1.2 <= y < 1.4 else "." if -1.2 <= y < 1.2 and x < 6 + math.sin(3 * y) * 0.3 else "?"
        out.append(line)
    return out


def parts(t, state):
    _, mode, why, level, fault, speed, has_map = state
    yield "mode", {"name": mode, "reason": why}
    yield "drive", {"level": level, "reason": fault}
    yield "chair", {"speed_mps": speed, "front_m": 0.8, "rear_m": 0.2, "half_width_m": 0.3}
    if has_map:
        yield "map", {"cell_m": CELL, "front_m": 7.0, "left_m": 4.0, "rows": rows(), "made_by": "simulator"}
    yield "objects", {"made_by": "simulator", "list": [
        {"kind": "person", "x": 3.5, "y": 0.6 + 0.2 * math.sin(t), "yaw": 0.0, "length_m": 0.5, "width_m": 0.5}]}
    drives = mode == "self_driving" and level != "STOP"
    yield "path", {"points": [[0.4 * k, -0.35 * math.sin(min(1.0, k / 8) * math.pi / 2)] for k in range(14)] if drives else []}


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--once", action="store_true")
    once = ap.parse_args().once
    start = time.monotonic()
    while True:
        for state in SCENE:
            end = time.monotonic() + state[0]
            while True:
                for part, data in parts(time.monotonic() - start, state):
                    print(json.dumps({"schema": 1, "part": part, "source": "example", "age_ms": 0, "data": data}, separators=(",", ":")), flush=True)
                if once or time.monotonic() > end:
                    break
                time.sleep(0.2)
        if once:
            return


if __name__ == "__main__":
    try:
        main()
    except (BrokenPipeError, KeyboardInterrupt):
        pass
