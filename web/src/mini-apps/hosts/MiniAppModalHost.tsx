/**
 * MiniAppModalHost — renders the active modal mini-app.
 *
 * The mini-app's content component is responsible for its own dialog shell
 * (ViserDialog, etc).  This host simply renders it when active and passes
 * a `close` callback.
 *
 * Place at the root level (in ViewerContents).
 */

import { createMemo, Show } from "solid-js";
import { Dynamic } from "solid-js/web";
import { useMiniAppRegistry } from "../hooks.ts";

export default function MiniAppModalHost() {
  const registry = useMiniAppRegistry();

  const activeId = () => registry.getActiveForTarget("modal");
  const activeApp = createMemo(() => {
    const id = activeId();
    return id ? registry.get(id) : undefined;
  });

  return (
    <Show when={activeApp()}>
      {(app) => (
        <Dynamic
          component={app().content}
          close={() => registry.deactivate(app().id)}
        />
      )}
    </Show>
  );
}
