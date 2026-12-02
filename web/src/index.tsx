/**
 * Viser Client Entry Point - SolidJS
 *
 * This is the main entry point for the viser client.
 */

import { render } from "solid-js/web";
import { Root } from "./SolidApp.tsx";
import { enableMapSet } from "immer";
import { VISER_VERSION } from "./VersionInfo.ts";

// Per-build identifier injected by Vite (see vite.config.mts).
// Side-effect logging keeps the constant alive through tree-shaking, so the
// entry chunk content — and its hashed filename — changes on every build.
console.log(`[viser] client ${VISER_VERSION} (build ${__VISER_BUILD_ID__})`);

// Enable immer support for Map and Set
enableMapSet();

// Mount the application
const rootElement = document.getElementById("root");

if (!rootElement) {
  throw new Error("Root element not found");
}

render(() => <Root />, rootElement);
