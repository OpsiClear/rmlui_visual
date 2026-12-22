import { stripIcons } from "../icons/iconNames.ts";
import { message, t } from "./locale.ts";
import type { ActivityDestination, CollectionSnapshot, QuickPickItem, QuickPickPrompt } from "./types.ts";
import type { ViewLayout } from "./viewLayout.ts";

const docks = [
  ["PrimarySideBar", message("Primary Side Bar"), message("Move Container to Primary Side Bar")],
  ["SecondarySideBar", message("Secondary Side Bar"), message("Move Container to Secondary Side Bar")],
  ["Panel", message("Panel"), message("Move Container to Panel")],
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
  viewLabel: (id: string) => string,
  containerLabel: (id: string) => string,
) {
  function groupName(layout: ViewLayout, container: string) {
    if (layout.containerTitle(container) !== container) return stripIcons(containerLabel(container));
    const caption = activities().find((item) => item.id === container)?.title;
    return caption && caption !== container ? stripIcons(t(caption)) : "";
  }

  function viewName(layout: ViewLayout, id: string) {
    if (layout.viewTitle(id) !== id) return viewLabel(id);
    const label = collections()[id]?.label;
    return label && label !== id ? label : "";
  }

  function items(areaEnabled: (area: DockArea) => boolean, include: (id: string) => boolean) {
    const layout = readLayout();
    const items: QuickPickItem[] = [];
    for (const [area, region] of docks) {
      if (!areaEnabled(area)) continue;
      const place = t(region);
      for (const container of layout.containers(area)) {
        const members = layout.views(container);
        const group = groupName(layout, container);
        for (const id of members) {
          if (!include(id)) continue;
          const name = viewName(layout, id);
          const title = name || (members.length === 1 && group ? group : t("View {number}", { number: items.length + 1 }));
          const alias = name && layout.viewTitle(id) !== name ? layout.viewTitle(id) : undefined;
          items.push({ id, title, alias, detail: group && group !== title ? `${place} · ${group}` : place });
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
        const title = t(docks.find(([area]) => area === move.area)![2]);
        items.push({ id: `area:${move.area}`, title, detail: group || t("All views"), move });
      } else if (move.anchorId) {
        const view = viewName(layout, move.anchorId) || t("View {number}", { number: items.length + 1 });
        const title = move.after ? t("Move After {view}", { view }) : t("Move Before {view}", { view });
        items.push({ id: `order:${move.anchorId}`, title, move });
      } else {
        const area = layout.containerArea(move.container);
        const region = t(docks.find(([target]) => target === area)![1]);
        const name = groupName(layout, move.container) || t("View Group {number}", { number: items.length + 1 });
        items.push({
          id: `group:${move.container}`, title: t("Move View to {container}", { container: name }),
          detail: name === region ? undefined : region, move,
        });
      }
    }
    if (!items.length) return;
    const name = stripIcons(viewName(layout, id)) || group;
    return {
      get title() { return t("Move View"); },
      get placeholder() { return name ? t("Move {view} to...", { view: name }) : t("Select a destination"); },
      presentation: "Search", items,
      get empty() { return t("No matching destinations"); },
      onAccept(key) {
        const choice = items.find((item) => item.id === key);
        if (choice) accept(choice.move);
      },
    };
  }

  return { items, movePrompt, canMove: (id: string) => !moves(readLayout(), id).next().done };
}
