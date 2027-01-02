# display

The chair's pictures for the rider's screen: the egg (view from above) and the views front, left, right, rear, as JPEG over the
local socket of `chair/picture.hh` (chariot-contracts). **To look at only**: nothing that drives reads them or waits for them.

## Driving comes first

- Nothing is looked at, computed or copied unless somebody asks; at most `max_per_s` (5) pictures a second, all views together.
- The process sets its niceness, and that of its scheduling group, to 19 (`nice`). Not the idle class: the supervisor's heartbeat
  must still get through on a busy computer.
- Camera pictures come from the camera shelf (`chair/camera_shelf.hh`): the camera process never waits and holds no lock; this
  process copies a picture out and computes from its copy. It maps the shelf read-only.
- The ground map comes from its shelf (chariot-spatial `ground/map_shelf.hh`), read only; messages are sent without waiting.
- One asker at a time. A half question, a silent connection or a reader that does not take the answer is dropped after 1 s.
- Killed at any moment: the shelves and every other process go on as before.

## What a picture shows

- A camera older than `max_age_ms` (500) or lost gives a **hatched** part, never its old picture. Dark: no camera ever sees it.
- The egg is a metric view of flat ground, 3 m each way from the chair's middle; what stands up leans away from its camera.
- Over it, each only while fresh and of the pose's odometry frame: ground free now (green), free when last seen (faint green),
  blocked (red), road or bike lane (orange), **not seen** (dark, dotted); people (magenta) and other moving things (yellow)
  with where they are in 1 s; the way planned (blue), or the way to stop (red). Without a fresh pose nothing is drawn but the chair.
- The four views: a level pinhole 100 degrees wide, ground out to 3 m, a wall beyond. Near things may show twice at a seam.
- No text.

## How

`views.cc` works out once for each view which camera, pixel and weight make each output pixel; a picture is then integer
arithmetic on the cameras' own YCbCr, encoded without colour conversion (`jpeg420.cc`). `service.cc` answers a question,
`server.cc` is the socket, `runner.cc` joins them with the newest messages, `impl/` is the Theia node (`system/display`).
`bazel test //display:display_test`; run the binary with a folder as argument for a sample of each view (drawn pictures).

On the chair it runs as a part of its own: `deploy/part/README.md`.
