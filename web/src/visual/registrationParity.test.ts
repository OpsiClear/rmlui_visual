import {
  assert,
  assertEquals,
  assertThrows,
} from "https://deno.land/std@0.224.0/assert/mod.ts";
import {
  createWorkbenchController,
  type WorkbenchController,
  type WorkbenchManifest,
} from "./controller.ts";

const fixture = JSON.parse(Deno.readTextFileSync(
  new URL("../../../tests/parity/workbench_registration.json", import.meta.url),
)) as {
  manifest: WorkbenchManifest;
  host: { action: string; reveal: string; stack: string };
  invalidTarget: { id: string; container: string };
  registration: Record<string, unknown>;
  initial: Record<string, unknown>;
  steps: {
    id: string;
    accepted?: boolean;
    changes?: Record<string, unknown>;
  }[];
};

Deno.test("shared workbench registration and command effects", () => {
  const { manifest, host } = fixture;
  let calls = 0;
  const controller: WorkbenchController = createWorkbenchController(manifest, {
    commands: {
      [host.action]() {
        ++calls;
        assert(controller.store.revealView(host.reveal));
      },
    },
  });
  const { store, presentation, dispatch } = controller;
  const panelControl = manifest.layout?.layoutControls?.[0];
  assert(panelControl);
  const layout = store.viewLayout();
  const menu = store.actionsAt(store.titleBar().menus[0].surface);
  assertEquals({
    titleHeight: store.titleBarHeightDp(),
    menu: menu.map(({ definition }) => definition.id),
    editor: store.activeEditorGroup().activeTabId,
    extents: [
      layout.extent("PrimarySideBar").fraction,
      layout.extent("SecondarySideBar").fraction,
      layout.extent("Panel").fraction,
    ],
    stacked: store.containerStacked(host.stack),
    weights: store.viewsInContainer(host.stack).map(store.stackWeight),
  }, fixture.registration);

  const expected = { ...fixture.initial };
  const checkState = (step: string) => {
    const { regions, activity, panelCloseVisible, zen } = presentation();
    const control = store.describeAction(panelControl);
    assert(control, step);
    assertEquals({
      primary: regions.PrimarySideBar.selected,
      secondary: regions.SecondarySideBar.selected,
      panel: regions.Panel.selected,
      buttons: activity.items.map(({ id }) => id),
      panelContainers: store.containersInArea("Panel"),
      available: store.containerAvailable(host.stack),
      members: store.viewsInContainer(host.stack),
      preferred: store.preferredView(host.stack),
      position: activity.position.toLowerCase(),
      rail: activity.rail,
      inline: activity.inline,
      strip: activity.external,
      panelCollapsed: store.panelCollapsed(),
      panelVisible: panelCloseVisible,
      panelEnabled: control.status.enabled,
      panelChecked: control.status.checked,
      zen,
      calls,
    }, expected, step);
  };

  // Check the complete state after every delta, including rejected commands.
  checkState("initial");
  for (const { id, accepted = true, changes } of fixture.steps) {
    assertEquals(dispatch(id), accepted, id);
    Object.assign(expected, changes);
    checkState(id);
  }
});

Deno.test("shared registration rejects an unknown command target", () => {
  const { manifest, invalidTarget } = fixture;
  const policy = manifest.policy?.map((command) =>
    command.id === invalidTarget.id ? { ...command, ...invalidTarget } : command
  );
  assertThrows(
    () => createWorkbenchController({ ...manifest, policy }),
    Error,
    invalidTarget.container,
  );
});
