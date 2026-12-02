# SolidJS 3D Scene Components

This directory contains the SolidJS 3D scene components used by the Viser client.

## Overview

Some modules originated during the earlier React-to-Solid migration, but the
patterns below describe the current SolidJS runtime structure and conventions.
The canonical viewer runtime now flows through `SceneTree.tsx` and the
extracted factory/lifecycle modules under `solid-3d/factories/` rather than the
older wrapper-style component experiments in this folder.

### Key SolidJS Patterns

1. **Hooks Mapping**:
   - `useState` -> `createSignal`
   - `useEffect` -> `createEffect` / `onMount` / `onCleanup`
   - `useMemo` -> `createMemo`
   - `useRef` -> `let` variable
   - `useContext` -> `useContext` (same API)
   - `forwardRef` -> Direct ref props

2. **Three.js Integration**:
   - `useFrame` from `@react-three/fiber` -> `useFrame` from `../three/useFrame.ts`
   - `useThree` from `@react-three/fiber` -> `useThree` from `../three/useThree.ts`
   - active viewer rendering favors imperative object lifecycle helpers and extracted factories over JSX-style scene wrappers

3. **Component List Rendering**:
   - `{array.map()}` -> `<For each={array}>`
   - Conditional rendering: `{condition && <Component />}` -> `<Show when={condition}>`

## Key Modules

### 1. Line.tsx

- Custom line rendering component using `three-stdlib`
- Supports vertex colors and line segments
- Handles typed array inputs (Float32Array, Uint8Array)

### 2. Billboard.tsx

- Makes child objects always face the camera
- Supports axis locking (X, Y, Z)
- Uses `useFrame` for per-frame updates

### 3. Outlines.tsx

- Renders outlines around 3D objects
- Custom shader material implementation
- Supports skinned meshes and instanced meshes
- Configurable thickness, color, opacity

### 4. OutlinesIfHovered.tsx

- Conditionally renders outlines when object is hovered
- Uses HoverableContext for hover state tracking
- Optional unmount behavior for performance

### 5. CameraControls.tsx

- Complex runtime component with many dependencies
- Camera synchronization with server
- Camera animation system
- Keyboard controls (WASD) - IMPLEMENTED via useKeyboardControls hook
- Pointer lock controls are implemented in the runtime drag path

### 5b. OrbitOriginTool.tsx

- Visual indicator at camera orbit target point
- RGB axis crosshair with center sphere
- Auto-scales based on camera distance for consistent screen size
- Toggle via toolbar button (Crosshair icon)

### 6. BatchedCameraFrustums.tsx

- Renders camera frustum batches for viewer/runtime overlays
- Shares geometry/material setup across frustum instances
- Works with the extracted scene runtime rather than standalone JSX wrappers

### 7. TimelineBar.tsx and timeline runtime helpers

- Drives playback and authoring UI for timeline-enabled sessions
- Connects to extracted helpers such as `timelineControllerBridge.ts` and
  `createLiveTimelineController.ts`
- Keeps timeline display logic separate from the main scene tree

### 8. SceneTree.tsx

- Main scene runtime composition layer
- Recursive scene graph rendering
- Click and hover event handling
- Delegates object creation and lifecycle work to extracted factory and runtime helpers
- This is the canonical viewer scene path, not a migration-only wrapper

## Implementation Notes

### Camera Controls Coordination Pattern

When implementing interactive 3D tools (TransformControls, selection tools, etc.) that need to prevent
camera rotation/movement, follow this pattern:

#### Problem

CameraControls uses direct DOM event listeners (`addEventListener`) which fire BEFORE SolidJS synthetic
event handlers (`onPointerDown`). This creates a race condition where camera starts tracking before
your tool can disable it.

#### Solution: Multi-Layer Defense

1. **Add a mutable flag** in `ViewerInteractionMutable`:
   ```typescript
   // In context/viewerMutable.ts
   interface ViewerInteractionMutable {
     transformControlsHovered: boolean; // Add your flag here
   }
   ```

2. **Track hover state via DOM pointermove** (polls the control's axis property):
   ```typescript
   const handlePointerMove = () => {
     const axis = (controls as any).axis;
     viewer.mutable.interaction.transformControlsHovered = axis !== null;
   };
   canvas.addEventListener("pointermove", handlePointerMove);
   ```

3. **Update state in CAPTURE phase pointerdown** (runs before CameraControls):
   ```typescript
   const handlePointerDownCapture = () => {
     const axis = (controls as any).axis;
     viewer.mutable.interaction.transformControlsHovered = axis !== null;
   };
   // CAPTURE phase (third param = true) runs BEFORE bubble phase
   canvas.addEventListener("pointerdown", handlePointerDownCapture, true);
   ```

4. **Add guard in CameraControls** (same pattern as selection mode):
   ```typescript
   // In CameraControls.tsx customPointerDown:
   if (viewerMutable.transformControlsHovered) return;

   // In customPointerMove:
   if (!cameraControlsRef.enabled) return;
   if (viewerMutable.transformControlsHovered) return;
   ```

#### Event Flow (Correct)

```
User clicks on interactive control (e.g., TransformControls gizmo)
    |
    v
1. handlePointerDownCapture (CAPTURE phase)
   -> Updates hover flag to true
    |
    v
2. CameraControls.customPointerDown (bubble phase)
   -> Checks hover flag -> true -> RETURNS EARLY
   -> dragStart NOT set (camera won't track)
    |
    v
3. Interactive control handles the event cleanly
```

#### Why Selection Mode Works (Reference Implementation)

Selection mode uses `scenePointerInfo.enabled` flag with guards in CameraControls:

- CameraControls checks `if (pointerInfo?.enabled) return;` in `customPointerDown`
- This is the same pattern - mutual exclusion between camera and tool

#### Key Files

- `CameraControls.tsx`: Camera rotation/pan/zoom handlers
- `context/viewerMutable.ts`: `ViewerInteractionMutable` flags (`transformControlsHovered`, etc.)
- `context/ViewerContext.tsx`: Access path to the grouped mutable subsystems
- `sceneNodeGizmoLifecycle.ts`: TransformControls lifecycle and integration
- `gizmoUtils.ts`: shared gizmo coordination utilities
- `factories/gizmoFactories.ts`: extracted gizmo construction path

#### Common Mistakes to Avoid

1. **DO NOT use SolidJS synthetic events** (`onPointerDown`) for camera coordination - they fire too late
2. **DO NOT use `setTimeout`** for timing - race conditions across different systems
3. **DO NOT rely only on Three.js events** (`mouseDown`, `dragging-changed`) - they fire after DOM events
4. **DO NOT forget capture phase** - bubble phase handlers see events after CameraControls

### Imperative vs Declarative

The original React components used JSX to declaratively create Three.js objects via `@react-three/fiber`.
In SolidJS, we need to create Three.js objects imperatively in most cases:

```typescript
// React (declarative)
return <mesh position={[0, 0, 0]} />;

// SolidJS (imperative runtime pattern)
onMount(() => {
  const mesh = new THREE.Mesh();
  mesh.position.set(0, 0, 0);
  scene.add(mesh);

  onCleanup(() => {
    scene.remove(mesh);
  });
});
```

### Current Limitations

1. **Legacy wrapper components**: Some older wrapper-style experiments in this
   folder still document JSX-style Three.js composition, but they are not the
   primary checked runtime path for the current viewer.

2. **Context Bridging**: The earlier React version used `ContextBridge` from
   `its-fine` to pass context into portaled Three.js scenes. SolidJS
   equivalents still need to stay explicit.

3. **Html Component**: The `Html` component from `@react-three/drei` still
   needs a SolidJS equivalent for rendering DOM elements in 3D space.

4. **Helper Components**: Some drei-style helpers still need SolidJS-native
   equivalents where the current viewer runtime does not already use extracted
   imperative helpers.

## Dependencies

These components depend on:

- `solid-js` - Core reactive primitives
- `three` - Three.js library
- `three-stdlib` - Three.js utilities
- `../three/useFrame.ts` - Custom SolidJS hook for animation loop
- `../three/useThree.ts` - Custom SolidJS hook for Three.js state
- `../context/ViewerContext.tsx` - Viewer runtime context and focused hooks
- `./SceneTree.tsx` - `HoverableContext` and scene runtime composition
- Various Viser-specific utilities and message types

## Future Work

Target the current runtime seams rather than reviving older wrapper experiments:

1. Continue tightening extracted factory and lifecycle ownership in `SceneTree.tsx`.
2. Keep imperative Three.js object lifecycle management explicit and testable.
3. Fill remaining helper gaps only where the active viewer runtime still needs them.
4. Keep cleanup, disposal, and reconnect behavior covered by focused regression tests.

## Usage Note

Prefer the active viewer runtime entry points:

- `SceneTree.tsx`
- `solid-3d/factories/*`
- extracted lifecycle helpers such as `sceneNodeObjectLifecycle.ts` and related modules

Treat the older wrapper-style examples in this folder as historical migration
context unless they are reintroduced into the checked runtime path.

## Testing

The active runtime surface now has focused tests around lifecycle helpers,
timeline utilities, fog/environment runtime, gizmo helpers, and viewport
interaction utilities. Integration coverage should still verify:

- Proper Three.js object creation and cleanup in the live viewer
- Frame loop execution across reconnect and playback paths
- Event handling (hover, click, transform, timeline interactions)
- Context and runtime propagation across scene/runtime boundaries
- Memory leak prevention for long-lived viewer sessions

## License

These components are derived from React components in the Viser project and maintain
the same license and copyright as the original source.
