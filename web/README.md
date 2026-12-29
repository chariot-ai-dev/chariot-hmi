# web

The display of the **simulated** chair: one large word (who drives, how), the reason, a map with clear, unknown and blocked ground,
objects, the planned path, and how old the data is.

```sh
web/example.py | web/display.py        # made-up data; then open http://127.0.0.1:8460/
```

- Data older than 1 s is not drawn and never shown as current; the page names what is old or missing.
- The page always says that it shows a simulation or an example, and when no visual model stands behind the picture.
- It only shows. Nothing here moves or stops the chair.
- **There is no login.** It listens on this machine only. `--bind` opens it to a network: everyone there can then see it.

What feeds it: [FEED.md](FEED.md). **No program of the chair writes this feed yet**; only `example.py` does.
Python 3.10 or newer, no packages, no build step. Cars, lanes and the simulator's truth are shown in chariot-workbench, not here.

Tests: `python3 -m unittest discover -s web/test` and `node --test web/test/view.test.mjs`.
