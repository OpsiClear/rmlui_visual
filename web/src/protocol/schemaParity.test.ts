import {
  assert,
  assertEquals,
} from "https://deno.land/std@0.224.0/assert/mod.ts";
import { CANONICAL_SCENE_TYPES } from "./generated/sceneTypes.ts";
import {
  BLOB_DTYPES,
  BUILTIN_WORKBENCH_ACTIONS,
  CANONICAL_OPERATORS,
  COLLECTION_STATES,
  COLLECTION_THUMBNAIL_LIMIT,
  COLLECTION_THUMBNAIL_MAX_EXTENT,
  DOCUMENT_VALUE_TYPES,
  INBOUND_MESSAGE_TYPES,
  OUTBOUND_MESSAGE_TYPES,
  PANEL_ALIGNMENTS,
  PANEL_POSITIONS,
  PROPERTY_IMAGE_LIMIT,
  PROPERTY_IMAGE_MAX_HEIGHT,
  PROPERTY_IMAGE_MAX_WIDTH,
  PROPERTY_KEY_STATES,
  PROPERTY_KINDS,
  SIDE_BAR_POSITIONS,
  STATUS_BAR_ALIGNMENTS,
  TIMELINE_COMMANDS,
  UI_BUILTIN_THEMES,
  UI_CONFIG_SCHEMA_VERSION,
  UI_DEPLOYMENT_MODES,
  UI_THEME_TYPES,
  UI_VIEW_KINDS,
  VIEW_AREAS,
  WORKBENCH_CONTEXT_KEYS,
} from "./generated/contracts.ts";

Deno.test("generated scene types cover 100% of tools/data_types/schema.json and web renderers/GUI handlers", () => {
  const schema = JSON.parse(
    Deno.readTextFileSync(
      new URL("../../../tools/data_types/schema.json", import.meta.url),
    ),
  ) as { types: Array<{ id: string; category: string }> };

  const schemaIds = schema.types.map((t) => t.id);
  const generatedIds = CANONICAL_SCENE_TYPES.map((t) => t.id);
  assertEquals(generatedIds, schemaIds);
  assertEquals(schemaIds.length, 42);

  const rendererSource = Deno.readTextFileSync(
    new URL("../modules/viewport/layer1/renderers.ts", import.meta.url),
  ) +
    Deno.readTextFileSync(
      new URL("../modules/viewport/DocumentSceneLayer.tsx", import.meta.url),
    ) +
    Deno.readTextFileSync(
      new URL(
        "../modules/viewport/DocumentViewportSettingsSync.tsx",
        import.meta.url,
      ),
    ) +
    Deno.readTextFileSync(
      new URL("../modules/scene/documentSceneProjection.ts", import.meta.url),
    );
  const guiSource = Deno.readTextFileSync(
    new URL("../modules/inspector/DocumentGuiPanel.tsx", import.meta.url),
  ) +
    Deno.readTextFileSync(
      new URL("../modules/scene/documentGuiProjection.ts", import.meta.url),
    );

  for (const entry of schema.types) {
    if (entry.category === "gui") {
      assert(
        guiSource.includes(`"${entry.id}"`),
        `GUI panel/projection missing handler for ${entry.id}`,
      );
    } else {
      assert(
        rendererSource.includes(`"${entry.id}"`),
        `Web 3D renderer/viewport missing handler for ${entry.id}`,
      );
    }
  }
});

Deno.test("generated contracts match specs/protocol.json and specs/ui_config.json", () => {
  const protocol = JSON.parse(
    Deno.readTextFileSync(
      new URL("../../../specs/protocol.json", import.meta.url),
    ),
  );
  const uiConfig = JSON.parse(
    Deno.readTextFileSync(
      new URL("../../../specs/ui_config.json", import.meta.url),
    ),
  );

  assertEquals([...INBOUND_MESSAGE_TYPES], protocol.inboundMessages);
  assertEquals([...OUTBOUND_MESSAGE_TYPES], protocol.outboundMessages);
  assertEquals([...TIMELINE_COMMANDS], protocol.timelineCommands);
  assertEquals([...BLOB_DTYPES], protocol.blobDtypes);
  assertEquals([...DOCUMENT_VALUE_TYPES], protocol.documentValueTypes);
  assertEquals([...CANONICAL_OPERATORS], protocol.operators);

  assertEquals(UI_CONFIG_SCHEMA_VERSION, uiConfig.schemaVersion);
  assertEquals([...UI_DEPLOYMENT_MODES], uiConfig.deploymentModes);
  assertEquals([...UI_BUILTIN_THEMES], uiConfig.builtinThemes);
  assertEquals([...UI_THEME_TYPES], uiConfig.themeTypes);
  assertEquals(
    [...WORKBENCH_CONTEXT_KEYS],
    uiConfig.contextKeys,
  );
  assertEquals(
    [...BUILTIN_WORKBENCH_ACTIONS],
    uiConfig.builtinWorkbenchActions,
  );
  assertEquals([...VIEW_AREAS], uiConfig.viewAreas);
  assertEquals([...SIDE_BAR_POSITIONS], uiConfig.sideBarPositions);
  assertEquals([...PANEL_POSITIONS], uiConfig.panelPositions);
  assertEquals([...PANEL_ALIGNMENTS], uiConfig.panelAlignments);
  assertEquals([...UI_VIEW_KINDS], uiConfig.viewKinds);
  assertEquals([...COLLECTION_STATES], uiConfig.collectionStates);
  assertEquals(COLLECTION_THUMBNAIL_LIMIT, uiConfig.collectionThumbnailLimit);
  assertEquals(COLLECTION_THUMBNAIL_MAX_EXTENT, uiConfig.collectionThumbnailMaxExtent);
  assertEquals(PROPERTY_IMAGE_LIMIT, uiConfig.propertyImageLimit);
  assertEquals(PROPERTY_IMAGE_MAX_WIDTH, uiConfig.propertyImageMaxWidth);
  assertEquals(PROPERTY_IMAGE_MAX_HEIGHT, uiConfig.propertyImageMaxHeight);
  assertEquals([...PROPERTY_KINDS], uiConfig.propertyKinds);
  assertEquals([...PROPERTY_KEY_STATES], uiConfig.propertyKeyStates);
  assertEquals([...STATUS_BAR_ALIGNMENTS], uiConfig.statusBarAlignments);
});
