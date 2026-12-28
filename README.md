# chariot-hmi

Surround view, display server and the phone remote display.

| | |
|---|---|
| Boundary | L2/L3 human interface |
| Governing docs | [CH-DES-004-surround-and-human-interface](https://github.com/chariot-ai-dev/chariot-docs/blob/main/design/CH-DES-004-surround-and-human-interface.md) |
| Layout decision | [ADR-005](https://github.com/chariot-ai-dev/chariot-docs/blob/main/adr/ADR-005-repository-layout-and-locks.md), [CH-ARC-002](https://github.com/chariot-ai-dev/chariot-docs/blob/main/architecture/CH-ARC-002-platform-and-repositories.md) |
| Prototype provenance | viz (product part: surround engine, server, camera panel) |
| Status | Skeleton. No code migrated yet; each move is its own PR with a [migration record](https://github.com/chariot-ai-dev/chariot-docs/blob/main/migration/README.md). |

## Layout

| Path | Purpose |
|---|---|
| `surround/` | EGG surround engine, display only |
| `display/` | display server: per-client streams, stale/lost state |
| `web/` | phone web client |
| `test/` | unit and contract tests |

## Rules

- Depends only on `chariot-contracts`, the pinned platform (Theia/Artheia), and libraries approved in `chariot/manifests/dependencies.yaml`. No production dependency on chariot-workbench, chariot-testing or chariot-learning.
- System compositions live in the `chariot` master, not here.
- No binaries, model weights, datasets or key material in Git: artefacts are referenced by id and hash.
