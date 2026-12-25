import "./index.css";
import { render } from "solid-js/web";
import { Root } from "./app/StudioApp.tsx";
import { PROTOCOL_VERSION } from "./protocol/version.ts";

// Logging keeps the build ID in the entry chunk so it affects the filename hash.
console.log(
  `[workbench] client ${PROTOCOL_VERSION} (build ${__RMLUI_VISUAL_BUILD_ID__})`,
);

const rootElement = document.getElementById("root");

if (!rootElement) {
  throw new Error("Root element not found");
}

render(() => <Root />, rootElement);
