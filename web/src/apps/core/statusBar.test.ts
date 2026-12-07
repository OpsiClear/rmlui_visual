import { assertEquals } from "https://deno.land/std@0.224.0/assert/mod.ts";

import { createServerStateStore } from "../stores/index.ts";
import { StatusBarApp, type StatusBarServerState } from "./statusBar.ts";

type StatusBarServerRecord = StatusBarServerState & Record<string, unknown>;

function createStatusBarStore() {
  return createServerStateStore<StatusBarServerRecord>(
    StatusBarApp.composition.server! as never,
  );
}

Deno.test("StatusBarApp stores and sorts status items by order", () => {
  const store = createStatusBarStore();

  store.applyMessage({
    type: "GuiStatusMessage",
    uuid: "second",
    value: false,
    container_uuid: "status",
    props: {
      order: 2,
      label: "Second",
      hint: null,
      visible: true,
      disabled: false,
      control_layout: "horizontal",
      color: "blue",
      _icon_name: null,
    },
  } as never);

  store.applyMessage({
    type: "GuiStatusMessage",
    uuid: "first",
    value: true,
    container_uuid: "status",
    props: {
      order: 1,
      label: "First",
      hint: "tip",
      visible: true,
      disabled: false,
      control_layout: "horizontal",
      color: "green",
      _icon_name: "<svg />",
    },
  } as never);

  assertEquals(store.state.sortedIds, ["first", "second"]);
  assertEquals(store.state.itemsById.first.label, "First");
  assertEquals(store.state.itemsById.second.value, false);
});

Deno.test("StatusBarApp resorts items when an existing item changes order", () => {
  const store = createStatusBarStore();

  store.applyMessage({
    type: "GuiStatusMessage",
    uuid: "a",
    value: false,
    container_uuid: "status",
    props: {
      order: 1,
      label: "A",
      hint: null,
      visible: true,
      disabled: false,
      control_layout: "horizontal",
      color: "blue",
      _icon_name: null,
    },
  } as never);

  store.applyMessage({
    type: "GuiStatusMessage",
    uuid: "b",
    value: false,
    container_uuid: "status",
    props: {
      order: 2,
      label: "B",
      hint: null,
      visible: true,
      disabled: false,
      control_layout: "horizontal",
      color: "blue",
      _icon_name: null,
    },
  } as never);

  store.applyMessage({
    type: "GuiStatusMessage",
    uuid: "b",
    value: true,
    container_uuid: "status",
    props: {
      order: 0,
      label: "B",
      hint: null,
      visible: true,
      disabled: false,
      control_layout: "horizontal",
      color: "red",
      _icon_name: null,
    },
  } as never);

  assertEquals(store.state.sortedIds, ["b", "a"]);
  assertEquals(store.state.itemsById.b.value, true);
  assertEquals(store.state.itemsById.b.color, "red");
});

Deno.test("StatusBarApp removes tracked items on GuiRemoveMessage", () => {
  const store = createStatusBarStore();

  store.applyMessage({
    type: "GuiStatusMessage",
    uuid: "item",
    value: true,
    container_uuid: "status",
    props: {
      order: 1,
      label: "Item",
      hint: null,
      visible: true,
      disabled: false,
      control_layout: "horizontal",
      color: null,
      _icon_name: null,
    },
  } as never);

  store.applyMessage({
    type: "GuiRemoveMessage",
    uuid: "item",
  } as never);

  assertEquals(store.state.sortedIds, []);
  assertEquals(store.state.itemsById.item, undefined);
});
