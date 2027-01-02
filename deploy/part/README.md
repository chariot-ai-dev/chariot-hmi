# The picture service as a part

The node ChairDisplay as a program of its own, laid under `/usr/lib/chariot/display/<version>/` with the tree file
`/var/lib/theia/tree.d/display.json`, so that an update restarts it alone.

## Build the part

1. `bazel build //deploy/part:display //deploy/part:picture_get` for ai64, with `-O2` (chariot_contracts, chariot_spatial
   and pero_theia at the chair's release).
2. Lay out a folder as `files.txt` says. Programs 0755, the rest 0644, no links.
3. Hand it to the part tool: `part display VERSION --from FOLDER` (theia-runtime 0.3.12). The tool fills `@VERSION@`;
   the board fills `@DIR@`.

## What the chair's whole package must bring, once

The part cannot do these itself: it runs as the user `display` (an installed group must run as its own user), and may not
make anything in `/run`.

| file of this folder | where | why |
|---|---|---|
| `chariot-view.sysusers` | `/usr/lib/sysusers.d/chariot-view.conf` | group `chariot-view`: `display`, `link`, `theia` |
| `chariot-view.tmpfiles` | `/usr/lib/tmpfiles.d/chariot-view.conf` | `/run/chair` 2770 and the three shelves, readable by that group |

Both act at the next start of the board (by hand: `systemd-sysusers`, `systemd-tmpfiles --create`, then restart Theia so
that it has its new group). And in the base package:

- cam_ctrl's parameter `"shelf": "/chariot.cameras"` (chariot-perception). Without it the views are hatched and the egg has
  no camera ground.
- chariot-perception and chariot-contracts at a commit that has the camera shelf.
- `rig_poses.json` and `lenses.json` in `share/perception/` of the release. The part READS them there
  (`/opt/theia/current/share/perception/`, named in `display.json`), so there is one rig. Never in the part.
- No `ChairDisplay` in the base tree: its name and address `0xD07D2D01` are the part's.

## When something is missing

The node starts all the same, says once what is missing (`no rig (...)`, `may not read /dev/shm/...`, `cannot listen on ...`)
and tries again every 5 s. Without the rig the four views answer "unavailable"; the egg still shows what the chair knows.
After a new rig in a new release, restart the part (`theia restart display-pictures`): a rig once read is kept.

## It hears the chair without being in the base tree

Pose, map, people and way come by Theia's process groups. `Supervisor::ctl_pg_join` (platform/supervisor/impl/core/
runtime.cpp, v0.3.12) records the member by process and node name and does not look at the supervision tree ("tree
independent"); the senders' `broadcast_*` watch the group and are told of every later member. Read from the source, not
yet seen on a board.

## Try it on the chair

    sudo /usr/lib/chariot/display/*/picture_get egg /tmp/egg.jpg

`egg`, `front`, `left`, `right`, `rear`. It says which cameras are in the picture and how old the oldest is.
