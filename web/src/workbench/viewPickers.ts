import { stripIcons } from "../icons/iconNames.ts";
import type { ActivityDestination, CollectionSnapshot, QuickPickItem, QuickPickPrompt } from "./types.ts";
import type { ViewLayout } from "./viewLayout.ts";

const docks = [
  ["PrimarySideBar", "Primary Side Bar"],
  ["SecondarySideBar", "Secondary Side Bar"],
  ["Panel", "Panel"],
] as const;

type DockArea = (typeof docks)[number][0];
type Move = { container: string; anchorId?: string; after?: boolean } | { area: DockArea };

function* moves(layout: ViewLayout, id: string): Generator<Move> {
  if (!layout.open(id)) return;
  const area = layout.area(id);
  if (area === "Editor" || area === "Floating") return;
  const container = layout.container(id);
  for (const target of layout.viewDestinations(id)) yield { container: target };
  for (const [target] of docks) {
    if (target !== area && layout.canPlaceContainer(container, target)) yield { area: target };
  }
  // Each relative position occurs once: before earlier siblings, after later ones.
  let after = false;
  for (const anchorId of layout.views(container, true)) {
    if (anchorId === id) after = true;
    else if (layout.canPlaceView(id, container, anchorId, after)) yield { container, anchorId, after };
  }
}

export function createViewPickers(
  readLayout: () => ViewLayout,
  activities: () => readonly ActivityDestination[],
  collections: () => Readonly<Record<string, CollectionSnapshot>>,
) {
  function groupName(layout: ViewLayout, container: string) {
    const label = layout.containerTitle(container);
    const caption = label === container ? activities().find((item) => item.id === container)?.title : label;
    return caption && caption !== container ? stripIcons(caption) : "";
  }

  function viewName(layout: ViewLayout, id: string) {
    const name = layout.viewTitle(id);
    const candidate = name === id ? collections()[id]?.label : name;
    return candidate && candidate !== id ? candidate : "";
  }

  function items(areaEnabled: (area: DockArea) => boolean, include: (id: string) => boolean) {
    const layout = readLayout();
    const items: QuickPickItem[] = [];
    for (const [area, region] of docks) {
      if (!areaEnabled(area)) continue;
      for (const container of layout.containers(area)) {
        const members = layout.views(container);
        const group = groupName(layout, container);
        for (const id of members) {
          if (!include(id)) continue;
          const title = viewName(layout, id) || (members.length === 1 && group ? group : `View ${items.length + 1}`);
          items.push({ id, title, detail: group && group !== title ? `${region} · ${group}` : region });
        }
      }
    }
    return items;
  }

  function movePrompt(id: string, accept: (move: Move) => void): QuickPickPrompt | undefined {
    const layout = readLayout();
    const items: (QuickPickItem & { move: Move })[] = [];
    const group = groupName(layout, layout.container(id));
    for (const move of moves(layout, id)) {
      if ("area" in move) {
        const region = docks.find(([area]) => area === move.area)![1];
        items.push({ id: `area:${move.area}`, title: `Move Container to ${region}`, detail: group || "All views", move });
      } else if (move.anchorId) {
        const name = viewName(layout, move.anchorId) || `View ${items.length + 1}`;
        const title = `${move.after ? "Move After" : "Move Before"} ${name}`;
        items.push({ id: `order:${move.anchorId}`, title, move });
      } else {
        const area = layout.containerArea(move.container);
        const region = docks.find(([target]) => target === area)![1];
        const name = groupName(layout, move.container) || `View Group ${items.length + 1}`;
        items.push({
          id: `group:${move.container}`, title: `Move View to ${name}`, detail: name === region ? undefined : region, move,
        });
      }
    }
    if (!items.length) return;
    const name = stripIcons(viewName(layout, id)) || group;
    return {
      title: "Move View", placeholder: name ? `Move ${name} to...` : "Select a destination",
      presentation: "Search", items, empty: "No matching destinations",
      onAccept(key) {
        const choice = items.find((item) => item.id === key);
        if (choice) accept(choice.move);
      },
    };
  }

  return { items, movePrompt, canMove: (id: string) => !moves(readLayout(), id).next().done };
}
