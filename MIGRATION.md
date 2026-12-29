# Migration record

`web/` is new; nothing of the prototype's page or its built output was taken over.

## 2026-12-29: the surround view from viz@434d7db

| Field | Content |
|---|---|
| Source | The prototype viz, `main` at `434d7db`: `src/surround/`, `src/util/jpeg.*`. Its branch `chariot` does not hold the surround view. |
| Destination | `surround/`. |
| Split method | A clean snapshot, without history: the old commit messages name people and unpublished results. |
| Changed | Namespace `viz` -> `chariot_hmi`. libjpeg is the pinned libjpeg-turbo 3.1.3 instead of the host's. The chair's outline has no default any more. A picture larger than JPEG allows is refused; libjpeg would have ended the process. |
| New tests | `jpeg_test`; one case in `surround_test`: no outline given, no pictures given. |
| Left behind | The prototype's server, page, bridge nodes, lane and truth views. |
| Licence | Project-owned; no licence file for these files in the source. Apache-2.0 here. Third party: [NOTICE](NOTICE). |
| Archive pointer | The prototype repository stays as it is until migration acceptance. |
