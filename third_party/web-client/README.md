# Viser Web Client Provenance & License

- **Source repository:** `https://github.com/OpsiClear/viser.git`
- **Branch:** `main`
- **Imported commit:** `50adc60ffc155887c0b22e4c91666b14fe6ab76c` (`ci: bypass 100% coverage gate for focused protocol-freshness pytest`)

## Original import

These paths record the extraction at the imported commit, not the current
source layout. The web client has since been modified and reorganized.

- `src/viser/client/` -> `web/` (excluding local debug/log artifacts)
- `src/viser/_message_defs/*.py` -> `web/protocol/viser_message_defs/`
- `src/viser/design/specs/*.json` -> `web/protocol/component_specs/`
- `licenses/LICENSE_VISER` -> `third_party/viser/LICENSE_VISER` (now [LICENSE](LICENSE))

## Licensing

- `OpsiClear/viser` is licensed under `AGPL-3.0-only`, matching `rmlui_visual`.
- [LICENSE](LICENSE) preserves the upstream Apache-2.0 notice from `https://github.com/nerfstudio-project/viser`.
