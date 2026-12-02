import {
  Component,
  createEffect,
  createMemo,
  createSignal,
  For,
  JSX,
  Show,
} from "solid-js";
import { propsWrapper, tableWrapper } from "./SceneTreeTable.css.ts";
import { useViewer } from "../context/ViewerContext.tsx";
import { Popover } from "@kobalte/core/popover";
import { LucideIcon } from "../utils/LucideIcon.tsx";
import HoverTooltip from "../solid-components/HoverTooltip.tsx";
import {
  ExpansionIndicator,
  TreeBase,
  TreeNodeData,
  TreeRowRenderContext,
  useExclusiveState,
  usePaintingMode,
} from "../solid-components/tree/index.ts";
import {
  PROPS_EDITOR,
  SIZES,
  TREE,
} from "../solid-components/StyleConstants.ts";
import {
  BooleanPropertyInput,
  ColorPropertyInput,
  TextPropertyInput,
} from "../solid-components/PropertyInput.tsx";
import type { RgbTuple } from "../solid-components/colorUtils.ts";
import { toolbarButton } from "../solid-components/ComponentStyles.css.ts";
import type { SceneNodeMessage } from "../WebsocketMessages.ts";
import { mergePropertyFormValues } from "./propertyFormSync.ts";

// Extra data stored on each scene tree node
interface SceneNodeExtra {
  nodeName: string;
}

// ============================================================================
// EditNodeProps components (unchanged from original)
// ============================================================================

interface EditNodePropsProps {
  nodeName: string;
  closePopoverFn: () => void;
}

function stringify(value: unknown) {
  if (value == Number.POSITIVE_INFINITY) {
    return "Infinity";
  } else {
    return JSON.stringify(value);
  }
}

function parse(value: string) {
  if (value === "Infinity") {
    return Number.POSITIVE_INFINITY;
  } else {
    return JSON.parse(value);
  }
}

function EditNodeProps(props: EditNodePropsProps) {
  const viewer = useViewer();
  const nodeMessage = () =>
    viewer.sceneTreeStore.domainState[props.nodeName]?.message;
  const updateSceneNode = viewer.sceneTreeStore.actions.updateSceneNodeProps;

  return (
    <Show when={nodeMessage()} fallback={null}>
      {(message) => (
        <EditNodePropsInner
          message={message()}
          nodeName={props.nodeName}
          updateSceneNode={updateSceneNode}
          closePopoverFn={props.closePopoverFn}
        />
      )}
    </Show>
  );
}

interface EditNodePropsInnerProps {
  message: SceneNodeMessage;
  nodeName: string;
  updateSceneNode: (nodeName: string, props: Record<string, unknown>) => void;
  closePopoverFn: () => void;
}

function EditNodePropsInner(props: EditNodePropsInnerProps) {
  const messageProps = createMemo(() => props.message.props);

  const initialValues = createMemo(() =>
    Object.fromEntries(
      Object.entries(messageProps())
        .filter(([, value]) => !(value instanceof Uint8Array))
        .map(([key, value]) => [key, stringify(value)]),
    )
  );

  const [formValues, setFormValues] = createSignal<Record<string, string>>({});

  createEffect<Record<string, string> | undefined>((previousInitialValues) => {
    const nextInitialValues = initialValues();
    setFormValues((currentValues) =>
      mergePropertyFormValues({
        currentValues,
        nextInitialValues,
        previousInitialValues,
      })
    );
    return nextInitialValues;
  }, undefined);

  // Save a single field
  const saveField = (key: string) => {
    const value = formValues()[key];
    const initial = initialValues()[key];
    if (value !== initial) {
      try {
        const parsedValue = parse(value);
        props.updateSceneNode(props.nodeName, { [key]: parsedValue });
        setFormValues((prev) => ({ ...prev, [key]: stringify(parsedValue) }));
      } catch (e) {
        console.error("Failed to parse JSON:", e);
      }
    }
  };

  const handleFieldChange = (key: string, value: string) => {
    setFormValues((prev) => ({ ...prev, [key]: value }));
  };

  const messageType = () =>
    props.message.type
      .replace("Message", "")
      .replace(/([a-z])(\d[A-Z])/g, "$1 $2")
      .replace(/([a-z])([A-Z])/g, "$1 $2")
      .trim();

  // Icon size from design tokens
  const iconSize = SIZES.iconSizeTiny;

  // Helper to determine property type
  const getPropertyType = (
    key: string,
    value: unknown,
  ): "color" | "boolean" | "text" => {
    // Color detection: key contains "color" and value is RGB array
    if (
      key.toLowerCase().includes("color") &&
      Array.isArray(value) &&
      value.length === 3 &&
      value.every((v: unknown) => typeof v === "number")
    ) {
      return "color";
    }
    // Boolean detection
    if (typeof value === "boolean") {
      return "boolean";
    }
    // Default to text
    return "text";
  };

  const formatLabel = (s: string) => {
    return s.charAt(0).toUpperCase() + s.slice(1).split("_").join(" ");
  };

  return (
    <div
      class={propsWrapper}
      style={{ width: PROPS_EDITOR.width }}
    >
      {/* Header */}
      <div
        style={{
          "padding-bottom": "var(--viser-spacing-sm)",
          "border-bottom": "1px solid var(--vscode-editorWidget-border)",
          "margin-bottom": "var(--viser-spacing-sm)",
        }}
      >
        <div
          style={{
            display: "flex",
            "align-items": "center",
            "margin-bottom": "var(--viser-spacing-xs)",
          }}
        >
          <div
            style={{
              "font-weight": "var(--viser-typography-fontWeight-medium)",
              "flex-grow": "1",
              "font-size": "var(--viser-typography-fontSize-md)",
              color: "var(--vscode-foreground)",
            }}
          >
            {messageType()} Props
          </div>
          <HoverTooltip text="Close" popup>
            <span
              style={{
                width: iconSize,
                height: iconSize,
                cursor: "pointer",
                display: "flex",
                "align-items": "center",
                "justify-content": "center",
                opacity: "var(--viser-opacity-disabled)",
                "flex-shrink": "0",
              }}
              onClick={(evt: MouseEvent) => {
                evt.stopPropagation();
                props.closePopoverFn();
              }}
            >
              <LucideIcon name="x" stroke-width={2} size={iconSize} />
            </span>
          </HoverTooltip>
        </div>
        <div
          style={{
            color: "var(--vscode-descriptionForeground)",
            "font-size": "var(--viser-typography-fontSize-sm)",
            "font-family": "var(--viser-typography-fontFamily-mono)",
          }}
        >
          {props.nodeName}
        </div>
      </div>

      {/* Properties list */}
      <div
        style={{
          "max-height": PROPS_EDITOR.maxHeight,
          overflow: "auto",
        }}
      >
        <div
          style={{
            display: "flex",
            "flex-direction": "column",
            gap: "var(--viser-spacing-sm)",
          }}
        >
          <For each={Object.entries(messageProps())}>
            {([key, rawValue]) => {
              if (rawValue instanceof Uint8Array || key.startsWith("_")) {
                return null;
              }

              const propType = getPropertyType(key, rawValue);

              // Helper to try parsing current form value
              const tryParseValue = () => {
                try {
                  return parse(formValues()[key]);
                } catch {
                  return null;
                }
              };

              // Color helpers
              const getColorValue = (): RgbTuple => {
                const parsedValue = tryParseValue();
                if (Array.isArray(parsedValue) && parsedValue.length === 3) {
                  return parsedValue as RgbTuple;
                }
                return [0, 0, 0];
              };

              const getInitialColorValue = (): RgbTuple => {
                try {
                  const parsed = parse(initialValues()[key]);
                  if (Array.isArray(parsed) && parsed.length === 3) {
                    return parsed as RgbTuple;
                  }
                } catch { /* ignore parse errors */ }
                return [0, 0, 0];
              };

              const handleColorChange = (newColor: RgbTuple) => {
                handleFieldChange(key, stringify(newColor));
              };

              // Boolean helpers
              const getBooleanValue = (): boolean => {
                const parsedValue = tryParseValue();
                return typeof parsedValue === "boolean" ? parsedValue : false;
              };

              const getInitialBooleanValue = (): boolean => {
                try {
                  const parsed = parse(initialValues()[key]);
                  return typeof parsed === "boolean" ? parsed : false;
                } catch { /* ignore parse errors */ }
                return false;
              };

              const handleBooleanChange = (newValue: boolean) => {
                handleFieldChange(key, stringify(newValue));
              };

              return (
                <div
                  style={{
                    display: "flex",
                    "align-items": "center",
                    gap: "var(--viser-spacing-sm)",
                  }}
                >
                  <div
                    style={{
                      width: PROPS_EDITOR.labelWidth,
                      "flex-shrink": "0",
                      "font-size": "var(--viser-typography-fontSize-sm)",
                      color: "var(--vscode-foreground)",
                    }}
                  >
                    {formatLabel(key)}
                  </div>
                  <div style={{ flex: "1" }}>
                    {/* Color property */}
                    <Show when={propType === "color"}>
                      <ColorPropertyInput
                        value={getColorValue()}
                        initialValue={getInitialColorValue()}
                        onChange={handleColorChange}
                        onSave={() => saveField(key)}
                        valueString={formValues()[key] ?? ""}
                        onStringChange={(v) => handleFieldChange(key, v)}
                      />
                    </Show>
                    {/* Boolean property */}
                    <Show when={propType === "boolean"}>
                      <BooleanPropertyInput
                        value={getBooleanValue()}
                        initialValue={getInitialBooleanValue()}
                        onChange={handleBooleanChange}
                        onSave={() => saveField(key)}
                      />
                    </Show>
                    {/* Text property (default) */}
                    <Show when={propType === "text"}>
                      <TextPropertyInput
                        value={formValues()[key] ?? ""}
                        initialValue={initialValues()[key] ?? ""}
                        onChange={(v) => handleFieldChange(key, v)}
                        onSave={() => saveField(key)}
                        mono
                        validate={(v) => {
                          try {
                            parse(v);
                            return null;
                          } catch {
                            return "Invalid JSON";
                          }
                        }}
                      />
                    </Show>
                  </div>
                </div>
              );
            }}
          </For>
        </div>
      </div>

      {/* Footer */}
      <div
        style={{
          color: "var(--vscode-descriptionForeground)",
          "margin-top": "var(--viser-spacing-sm)",
          "padding-top": "var(--viser-spacing-sm)",
          "border-top": "1px solid var(--vscode-editorWidget-border)",
          "font-size": "var(--viser-typography-fontSize-sm)",
          "font-style": "italic",
        }}
      >
        Server updates will overwrite local changes
      </div>
    </div>
  );
}

// ============================================================================
// Scene Tree using TreeBase
// ============================================================================

export default function SceneTreeTable() {
  const viewer = useViewer();

  // Root children from scene tree store
  const rootChildren = createMemo(() =>
    viewer.sceneTreeStore.projectionState[""]?.children ?? []
  );

  // Convert scene tree store to TreeNodeData format
  const getNode = (
    nodeName: string,
  ): TreeNodeData<SceneNodeExtra> | undefined => {
    const projectionNode = viewer.sceneTreeStore.projectionState[nodeName];
    if (!projectionNode) return undefined;

    return {
      id: nodeName,
      label: nodeName.split("/").at(-1) ?? nodeName,
      children: projectionNode.children ?? [],
      extra: { nodeName },
    };
  };

  // Painting mode for visibility toggle
  const painting = usePaintingMode<boolean>({
    onApply: (nodeId, value) => {
      viewer.sceneTreeStore.actions.updateNodeDomainState(nodeId, {
        overrideVisibility: value,
      });
    },
  });

  // Exclusive state for edit popover
  const exclusive = useExclusiveState();

  // Custom indent slot - uses centralized TREE tokens
  // Wrapped in a Component to ensure SolidJS properly mounts the returned JSX
  const SceneTreeIndentInner: Component<
    { ctx: TreeRowRenderContext<SceneNodeExtra> }
  > = (props) => {
    return (
      <div
        style={{
          width: `calc(${props.ctx.level} * ${TREE.indentWidth})`,
          "flex-shrink": "0",
        }}
      />
    );
  };

  const SceneTreeIndent = (
    ctx: TreeRowRenderContext<SceneNodeExtra>,
  ): JSX.Element => {
    return <SceneTreeIndentInner ctx={ctx} />;
  };

  // Custom leading slot - expansion indicator using centralized TREE tokens
  const SceneTreeLeading = (
    ctx: TreeRowRenderContext<SceneNodeExtra>,
  ): JSX.Element => {
    return (
      <ExpansionIndicator
        isExpanded={ctx.isExpanded()}
        hasChildren={ctx.hasChildren}
        onClick={ctx.toggleExpanded}
        size={TREE.expansionIconSize}
        emptyOpacity={0}
      />
    );
  };

  // Custom selection indicator - visibility eye icon with painting support
  // Wrapped in a Component to ensure SolidJS properly mounts the returned JSX
  const SceneTreeVisibilityInner: Component<
    { ctx: TreeRowRenderContext<SceneNodeExtra> }
  > = (props) => {
    const nodeName = props.ctx.node.id;

    const serverVisibility = createMemo(() =>
      viewer.sceneTreeStore.domainState[nodeName]?.visibility ?? true
    );

    const overrideVisibility = createMemo(() =>
      viewer.sceneTreeStore.domainState[nodeName]?.overrideVisibility
    );

    const isVisible = createMemo(() =>
      overrideVisibility() !== undefined
        ? overrideVisibility()
        : serverVisibility()
    );

    const isVisibleEffective = createMemo(() =>
      viewer.sceneTreeStore.projectionState[nodeName]?.effectiveVisibility ??
        false
    );

    const handleMouseDown = (evt: MouseEvent) => {
      evt.stopPropagation();
      const newValue = !isVisible();
      painting.handlePaintMouseDown(nodeName, newValue);
    };

    const handleMouseEnter = () => {
      painting.handlePaintMouseEnter(nodeName);
    };

    // Use CSS-based sizing for lucide icons (size prop doesn't handle CSS variables)
    const iconStyle = {
      width: TREE.actionIconSize,
      height: TREE.actionIconSize,
    };

    return (
      <HoverTooltip text={isVisible() ? "Hide" : "Show"} popup>
        <div
          style={{
            width: TREE.actionIconSize,
            height: TREE.actionIconSize,
            cursor: "pointer",
            opacity: isVisibleEffective() ? "0.85" : "0.25",
            display: "flex",
            "align-items": "center",
            "justify-content": "center",
            "flex-shrink": "0",
          }}
          onMouseDown={handleMouseDown}
          onMouseEnter={handleMouseEnter}
        >
          <Show
            when={isVisible()}
            fallback={
              <span style={iconStyle}>
                <LucideIcon
                  name="eye-off"
                  stroke-width={2}
                  size={TREE.actionIconSize}
                />
              </span>
            }
          >
            <span style={iconStyle}>
              <LucideIcon
                name="eye"
                stroke-width={2}
                size={TREE.actionIconSize}
              />
            </span>
          </Show>
        </div>
      </HoverTooltip>
    );
  };

  const SceneTreeVisibility = (
    ctx: TreeRowRenderContext<SceneNodeExtra>,
  ): JSX.Element => {
    return <SceneTreeVisibilityInner ctx={ctx} />;
  };

  // Custom content slot - node label with path prefix
  // Using a proper Component to ensure SolidJS properly mounts the returned JSX
  const SceneTreeContentInner: Component<
    { ctx: TreeRowRenderContext<SceneNodeExtra> }
  > = (props) => {
    return (
      <div
        style={{
          "flex-grow": "1",
          "user-select": "none",
          "white-space": "nowrap",
          overflow: "hidden",
          "text-overflow": "ellipsis",
          "font-size": "var(--viser-typography-fontSize-sm)",
        }}
      >
        <span style={{ opacity: "0.3" }}>/</span>
        {props.ctx.node.label}
      </div>
    );
  };

  const SceneTreeContent = (
    ctx: TreeRowRenderContext<SceneNodeExtra>,
  ): JSX.Element => {
    return <SceneTreeContentInner ctx={ctx} />;
  };

  // Custom trailing slot - override indicator + edit button
  // Wrapped in a Component to ensure SolidJS properly mounts the returned JSX
  const SceneTreeTrailingInner: Component<
    { ctx: TreeRowRenderContext<SceneNodeExtra> }
  > = (props) => {
    const nodeName = props.ctx.node.id;
    const activeBinding = createMemo(() =>
      viewer.animationEditorStore.state.activeBinding
    );

    const animatingNode = createMemo(() =>
      activeBinding()?.sceneId === "" &&
      activeBinding()?.ownerKind === "scene_node" &&
      activeBinding()?.targetRef === nodeName
    );

    const isPopoverOpen = () => exclusive.isActive(nodeName);
    const setPopoverOpen = (open: boolean) => {
      if (open) {
        exclusive.setActive(nodeName);
      } else {
        exclusive.clearActive();
      }
    };

    // Use CSS-based sizing for lucide icons (size prop doesn't handle CSS variables)
    const iconStyle = {
      width: TREE.actionIconSize,
      height: TREE.actionIconSize,
    };

    return (
      <>
        <div
          style={{
            display: "flex",
            "align-items": "center",
            gap: "0.2rem",
          }}
        >
          <div
            style={{
              width: TREE.actionIconSize,
              height: TREE.actionIconSize,
              display: "flex",
              "align-items": "center",
              "justify-content": "center",
              opacity: "0",
              transition: "opacity 0.2s",
              "flex-shrink": "0",
            }}
            class="scene-tree-trailing-icon"
          >
            <HoverTooltip text="Use node as animation target" popup>
              <button
                type="button"
                class={toolbarButton}
                data-active={animatingNode() || undefined}
                style={{
                  width: "100%",
                  height: "100%",
                  padding: "0",
                  color:
                    "var(--vscode-icon-foreground, var(--vscode-foreground))",
                }}
                aria-label="Use node as animation target"
                onClick={(evt: MouseEvent) => {
                  evt.stopPropagation();
                  viewer.animationEditorStore.actions.selectSceneNodePosition(
                    "",
                    nodeName,
                  );
                }}
              >
                <span
                  style={{
                    ...iconStyle,
                    display: "flex",
                    "align-items": "center",
                    "justify-content": "center",
                  }}
                >
                  <LucideIcon
                    name="key"
                    stroke-width={2}
                    size={TREE.actionIconSize}
                  />
                </span>
              </button>
            </HoverTooltip>
          </div>

          {/* Edit popover trigger */}
          <Popover
            open={isPopoverOpen()}
            onOpenChange={setPopoverOpen}
            placement="bottom"
            gutter={8}
          >
            <div
              style={{
                width: TREE.actionIconSize,
                height: TREE.actionIconSize,
                display: "flex",
                "align-items": "center",
                "justify-content": "center",
                opacity: "0",
                transition: "opacity 0.2s",
                "flex-shrink": "0",
              }}
              class="scene-tree-trailing-icon"
            >
              <HoverTooltip text="Edit properties" popup>
                <Popover.Trigger
                  as="button"
                  style={{
                    width: "100%",
                    height: "100%",
                    display: "flex",
                    "align-items": "center",
                    "justify-content": "center",
                    background: "none",
                    border: "none",
                    padding: "0",
                    cursor: "pointer",
                  }}
                  onClick={(evt: MouseEvent) => evt.stopPropagation()}
                >
                  <span
                    style={{
                      ...iconStyle,
                      display: "flex",
                      "align-items": "center",
                      "justify-content": "center",
                    }}
                  >
                    <LucideIcon
                      name="pencil"
                      stroke-width={2}
                      size={TREE.actionIconSize}
                    />
                  </span>
                </Popover.Trigger>
              </HoverTooltip>
            </div>
            <Popover.Portal>
              <Popover.Content
                onMouseDown={(evt: MouseEvent) => evt.stopPropagation()}
                onClick={(evt: MouseEvent) => evt.stopPropagation()}
                style={{
                  "background-color": "var(--vscode-editorWidget-background)",
                  border: "1px solid var(--vscode-editorWidget-border)",
                  "border-radius": "var(--viser-radius-sm)",
                  padding: "var(--viser-spacing-md)",
                  "box-shadow": "var(--viser-shadow-dropdown)",
                  "z-index": "var(--viser-zIndex-popover)",
                }}
              >
                <Popover.Arrow
                  style={{ fill: "var(--vscode-editorWidget-background)" }}
                />
                <EditNodeProps
                  nodeName={nodeName}
                  closePopoverFn={() => setPopoverOpen(false)}
                />
              </Popover.Content>
            </Popover.Portal>
          </Popover>
        </div>
      </>
    );
  };

  const SceneTreeTrailing = (
    ctx: TreeRowRenderContext<SceneNodeExtra>,
  ): JSX.Element => {
    return <SceneTreeTrailingInner ctx={ctx} />;
  };

  // Handle label visibility on hover
  const handleRowHoverStart = (nodeName: string) => {
    viewer.sceneTreeStore.actions.updateNodeRuntimeState(nodeName, {
      labelVisible: true,
    });
  };

  const handleRowHoverEnd = (nodeName: string) => {
    viewer.sceneTreeStore.actions.updateNodeRuntimeState(nodeName, {
      labelVisible: false,
    });
  };

  // Cleanup when row unmounts (e.g., parent collapses while child is hovered)
  const handleRowCleanup = (nodeName: string) => {
    viewer.sceneTreeStore.actions.updateNodeRuntimeState(nodeName, {
      labelVisible: false,
    });
  };

  return (
    <div class={tableWrapper}>
      <style>
        {`
        .scene-tree-row:hover .scene-tree-trailing-icon {
          opacity: 1 !important;
        }
      `}
      </style>
      <TreeBase<SceneNodeExtra>
        rootIds={rootChildren}
        getNode={getNode}
        slots={{
          indent: SceneTreeIndent,
          leading: SceneTreeLeading,
          selectionIndicator: SceneTreeVisibility,
          content: SceneTreeContent,
          trailing: SceneTreeTrailing,
        }}
        onRowHoverStart={handleRowHoverStart}
        onRowHoverEnd={handleRowHoverEnd}
        onRowCleanup={handleRowCleanup}
        rowClassName="scene-tree-row"
        style={{
          display: "flex",
          "flex-direction": "column",
          gap: "0",
        }}
      />
    </div>
  );
}
