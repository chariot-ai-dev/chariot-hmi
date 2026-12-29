# surround

One picture of the surroundings, computed from the chair's four cameras: `egg` (from above, bent up at the edges) or `strip`.

**Only to look at.** Distances are right only on flat floor close to the chair. Nothing may measure in this picture. Where no camera
sees, the picture is hatched; near the seams a thing can appear twice.

- `surround.hh`: the engine. The caller gives the cameras' places, the chair's outline and the pictures. It does not know a picture's
  age: pass `nullptr` for a camera whose picture is old. The chair's geometry comes from the chariot master, `config/geometry`.
- `jpeg.hh`: a picture as JPEG, with libjpeg-turbo from the Bazel registry.
- `surround_preview`: the view from four stored pictures.

`bazel test //surround/...`. The tests use an earlier estimate of the chair and a car as fixtures. Not tested: the current geometry,
real pictures. No program feeds the engine yet, and `web/` does not show its picture.
