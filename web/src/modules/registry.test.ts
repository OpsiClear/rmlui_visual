import { assertEquals } from "https://deno.land/std@0.224.0/assert/mod.ts";

import { createModuleRegistry } from "./registry.ts";

Deno.test("createModuleRegistry passes sendMessage through module mount context", () => {
  const sent: unknown[] = [];

  const registry = createModuleRegistry((message) => sent.push(message));

  registry.register({
    id: "typed-module-context",
    displayName: "Typed Module Context",
    initialState: { ready: true },
    onMount: (context) => {
      context.sendMessage({
        type: "ModuleActionMessage",
        module_id: "typed-module-context",
      });
    },
  });

  assertEquals(sent, [{
    type: "ModuleActionMessage",
    module_id: "typed-module-context",
  }]);
});
