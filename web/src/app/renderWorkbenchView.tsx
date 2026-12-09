import { Match, Switch } from "solid-js";
import type { PropertyField, PropertyKeyState } from "../workbench/types.ts";
import type { WorkbenchStore } from "../workbench/workbenchStore.ts";
import type { createLayer1ViewInteractions } from "../protocol/layer1Handler.ts";
import {
  type CollectionInteraction,
  CollectionView,
} from "../modules/scene/CollectionView.tsx";
import { LogView } from "../workbench/views/LogView.tsx";
import { TableView } from "../workbench/views/TableView.tsx";
import { JobsView } from "../workbench/views/JobsView.tsx";
import { DocumentGuiPanel } from "../modules/inspector/DocumentGuiPanel.tsx";
import { PropertyPanelView } from "../modules/inspector/PropertyPanelView.tsx";
import { Viewport2DView } from "../modules/viewport2d/Viewport2DView.tsx";

const noInvalidations = {};

const toggleKey = (key?: PropertyKeyState): PropertyKeyState | undefined => {
  if (!key || key === "None") return key;
  return key === "Keyed" ? "Animated" : "Keyed";
};

export function createWorkbenchViewRenderer(
  store: WorkbenchStore,
  standalone: boolean,
  live?: ReturnType<typeof createLayer1ViewInteractions>,
  server: () => string = () => "",
) {
  function editField(
    viewId: string,
    id: string,
    edit: (field: PropertyField) => PropertyField,
  ) {
    store.setPropertyPanels((panels) => {
      const fields = panels[viewId];
      if (!fields) return panels;
      return {
        ...panels,
        [viewId]: fields.map((field) => field.id === id ? edit(field) : field),
      };
    });
  }

  function interact(viewId: string, interaction: CollectionInteraction) {
    if (interaction.type === "action") {
      store.invokeAction(interaction.id, {
        view: viewId,
        scope: store.collections()[viewId]?.scope,
      });
    } else {
      live?.interact(
        viewId,
        interaction.id,
        interaction.type === "expand",
        interaction.type === "select" ? Boolean(interaction.additive) : false,
      );
    }
    if (standalone && interaction.type === "expand") {
      store.setCollections((collections) => {
        const collection = collections[viewId];
        if (!collection) return collections;
        return {
          ...collections,
          [viewId]: {
            ...collection,
            rows: collection.rows.map((row) =>
              row.id === interaction.id
                ? { ...row, expanded: interaction.expanded }
                : row
            ),
          },
        };
      });
    }
  }

  return (id: string) => {
    const collection = () =>
      Object.hasOwn(store.collections(), id)
        ? store.collections()[id]
        : undefined;
    const fields = () =>
      Object.hasOwn(store.propertyPanels(), id)
        ? store.propertyPanels()[id]
        : undefined;
    const lines = () =>
      Object.hasOwn(store.logs(), id) ? store.logs()[id] : undefined;
    const changeField = (fieldId: string, value: unknown, draft: string) => {
      editField(id, fieldId, (field) => ({
        ...field,
        draft,
        ...(value === undefined ? {} : { value }),
      }));
      live?.changeProperty(id, fieldId, value, draft);
    };
    const changeComponent = (
      fieldId: string,
      index: number,
      value: number | undefined,
      draft: string,
    ) => {
      editField(id, fieldId, (field) => ({
        ...field,
        value: value === undefined
          ? field.value
          : field.components?.map((component, position) => {
            if (position === index) return value;
            if (Array.isArray(field.value)) {
              return field.value[position] ?? null;
            }
            const current = Number(component.draft);
            return component.draft.trim() !== "" && Number.isFinite(current)
              ? current
              : null;
          }),
        components: field.components?.map((component, position) =>
          position === index ? { ...component, draft } : component
        ),
      }));
      const field = fields()?.find((field) => field.id === fieldId);
      const component = field?.components?.[index];
      if (live?.isExplicitPanel(id) && component?.suffix) {
        live.changeProperty(
          id,
          `${fieldId}-${component.suffix}`,
          value,
          draft,
        );
      } else {
        live?.changeProperty(
          id,
          fieldId,
          value === undefined ? undefined : field?.value,
          draft,
        );
      }
    };
    const changeKey = (fieldId: string, index?: number) => {
      const field = fields()?.find((item) => item.id === fieldId);
      const component = index === undefined
        ? undefined
        : field?.components?.[index];
      editField(
        id,
        fieldId,
        (field) =>
          index === undefined ? { ...field, key: toggleKey(field.key) } : {
            ...field,
            components: field.components?.map((component, position) =>
              position === index
                ? { ...component, key: toggleKey(component.key) }
                : component
            ),
          },
      );
      if (live?.enabled()) {
        live.keyProperty(
          id,
          component?.suffix
            ? `${fieldId}-${component.suffix}-key`
            : `${fieldId}-key`,
        );
      }
    };
    return (
      <Switch fallback={<span>{store.viewLayout().viewTitle(id)}</span>}>
        <Match when={store.viewKinds()[id] === "viewport2d"}>
          <Switch fallback={<span>{store.viewLayout().viewTitle(id)}</span>}>
            <Match when={Object.hasOwn(store.viewport2d(), id)}>
              <Viewport2DView
                state={store.viewport2d()[id]}
                consumeInvalidations={() => store.consumeViewport2dInvalidations(id)}
                invalidations={Object.hasOwn(store.viewport2dInvalidations(), id)
                  ? store.viewport2dInvalidations()[id]
                  : noInvalidations}
                server={server()}
                sendViewport2DCommand={(command) => live?.sendViewport2DCommand(command)}
              />
            </Match>
          </Switch>
        </Match>
        <Match when={store.viewKinds()[id] === "table" && store.tables()[id]}>
          {(snapshot) => <TableView snapshot={snapshot()} interactTable={(value) => live?.interactTable(value)} />}
        </Match>
        <Match when={store.viewKinds()[id] === "jobs" && store.jobs()[id]}>
          {(snapshot) => <JobsView snapshot={snapshot()} sendJobCommand={(value) => live?.sendJobCommand(value)} />}
        </Match>
        <Match when={id === "inspector.controls"}>
          <DocumentGuiPanel emptyMessage="No controls in document." />
        </Match>
        <Match when={collection()}>
          {(snapshot) => (
            <CollectionView
              collection={snapshot()}
              standalone={live?.localExpansion(id)}
              selectedRow={live?.selectedRow(id)}
              selectedRows={live?.selectedRows(id)}
              onInteract={(interaction) => interact(id, interaction)}
            />
          )}
        </Match>
        <Match when={fields()}>
          {(properties) => (
            <PropertyPanelView
              fields={properties()}
              readOnly={!standalone && !live?.enabled()}
              timeUnit={live?.timeUnit(id)}
              onFieldChange={changeField}
              onComponentChange={changeComponent}
              onKey={changeKey}
            />
          )}
        </Match>
        <Match when={lines()}>
          {(entries) => <LogView lines={entries()} />}
        </Match>
      </Switch>
    );
  };
}
