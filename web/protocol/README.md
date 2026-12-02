# Web Protocol & Component Specifications

Extracted from `https://github.com/OpsiClear/viser.git` (`main`, commit `50adc60ffc155887c0b22e4c91666b14fe6ab76c`).

## Contents

- `viser_message_defs/` — Python dataclass definitions from `src/viser/_message_defs/*.py` documenting the existing Layer 2 wire protocol (MessagePack over WebSocket).
- `component_specs/` — JSON Schema component specifications from `src/viser/design/specs/*.json`.

## Active TypeScript Contract

`web/src/WebsocketMessages.ts` is the active TypeScript wire contract matching `viser_message_defs/`. Keep `WebsocketMessages.ts` aligned with external Python `viser` servers until unified generation is wired in Phase 3/4.

## Scope & Future Phases

Viser's Python server implementation is intentionally excluded from this repository. External Python `viser` servers continue to communicate using this Layer 2 protocol, while Phases 3 and 4 add:

- A language-neutral Layer 1 unified workbench UI configuration and runtime sync schema (`schemaVersion: 1`) shared with `core/model`, `core/extensions`, and `core/operators`.
- An opt-in headless C++ `core/web_bridge` target speaking MessagePack over WebSocket via `nlohmann_json`.
