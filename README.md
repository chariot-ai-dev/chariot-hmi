# chariot-hmi

Surround view, display server and the phone remote display.

| | |
|---|---|
| Boundary | L2/L3 human interface |
| Governing docs | [CH-DES-004-surround-and-human-interface](https://github.com/chariot-ai-dev/chariot-docs/blob/main/design/CH-DES-004-surround-and-human-interface.md) |
| Layout decision | [ADR-005](https://github.com/chariot-ai-dev/chariot-docs/blob/main/adr/ADR-005-repository-layout-and-locks.md), [CH-ARC-002](https://github.com/chariot-ai-dev/chariot-docs/blob/main/architecture/CH-ARC-002-platform-and-repositories.md) |
| Prototype provenance | viz (product part: surround engine, server, camera panel) |
| Status | `surround/` came from the prototype ([MIGRATION.md](MIGRATION.md)); `web/` is new and shows a simulation or an example only. `display/` is the chair's picture service ([README](display/README.md)), not yet run on a board. |

## Layout

| Path | Purpose |
|---|---|
| `surround/` | EGG surround engine, display only |
| `display/` | the picture service: egg and four views for the rider's screen |
| `cockpit/` | drive the simulated chair by hand from a browser ([README](cockpit/README.md)) |
| `web/` | the display of the simulated chair ([README](web/README.md)) |
| `test/` | unit and contract tests |

## Rules

- Depends only on `chariot-contracts`, the pinned platform (Theia/Artheia), the map shelf header of `chariot-spatial`, and libraries approved in `chariot/manifests/dependencies.yaml`. No production dependency on chariot-workbench, chariot-testing or chariot-learning.
- System compositions live in the `chariot` master, not here.
- No binaries, model weights, datasets or key material in Git: artefacts are referenced by id and hash.
