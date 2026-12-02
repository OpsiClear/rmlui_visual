# Custom Three.js Wrapper for SolidJS

This module provides a custom Three.js integration for SolidJS, replacing `@react-three/fiber`.

## Components and Hooks

### Canvas

The main component that sets up the Three.js rendering context.

```typescript
import { Canvas } from "./three";

<Canvas
  camera={{ position: [0, 0, 5], fov: 75 }}
  onCreated={(state) => {
    console.log("Three.js initialized", state);
  }}
  style={{ width: "100%", height: "100vh" }}
>
  {/* Your 3D content here */}
</Canvas>;
```

**Props:**

- `children`: JSX elements to render inside the canvas
- `camera`: Camera configuration (position, fov, near, far)
- `onCreated`: Callback when Three.js is initialized
- `style`: CSS styles for the canvas element

### useThree

Access the Three.js state from any component within the Canvas.

```typescript
import { useThree } from "./three";

function MyComponent() {
  const { scene, camera, gl, size, clock } = useThree();

  // Use Three.js objects directly
  scene.add(new THREE.Mesh(...));
}
```

**Returns:**

- `gl`: THREE.WebGLRenderer
- `scene`: THREE.Scene
- `camera`: THREE.PerspectiveCamera
- `size`: { width, height }
- `clock`: THREE.Clock

### useFrame

Register a callback to run on every animation frame.

```typescript
import { useFrame } from "./three";

function RotatingMesh() {
  const mesh = new THREE.Mesh(...);

  useFrame((state, delta) => {
    // Rotate the mesh
    mesh.rotation.y += delta;
  }, 0); // Optional priority (lower runs first)

  return null;
}
```

**Parameters:**

- `callback`: Function called each frame with (state, delta)
- `priority`: Optional priority (default 0, lower values run first)

## Example Usage

```typescript
import { Canvas, useFrame, useThree } from "./three";
import * as THREE from "three";
import { onMount } from "solid-js";

function Scene() {
  const { scene } = useThree();
  let mesh: THREE.Mesh;

  onMount(() => {
    const geometry = new THREE.BoxGeometry(1, 1, 1);
    const material = new THREE.MeshBasicMaterial({ color: 0x00ff00 });
    mesh = new THREE.Mesh(geometry, material);
    scene.add(mesh);
  });

  useFrame((state, delta) => {
    if (mesh) {
      mesh.rotation.x += delta;
      mesh.rotation.y += delta;
    }
  });

  return null;
}

export function App() {
  return (
    <Canvas camera={{ position: [0, 0, 5] }}>
      <Scene />
    </Canvas>
  );
}
```

## Architecture

### Animation Loop

- `Canvas` creates the main animation loop using `requestAnimationFrame`
- Each frame, `executeFrameCallbacks()` runs all registered callbacks
- Callbacks are sorted by priority (lower first)
- Delta time is calculated using `THREE.Clock`

### Context Management

- `ThreeContext` provides Three.js state to all child components
- State includes renderer, scene, camera, size, and clock
- Components can access state via `useThree()`

### Cleanup

- `useFrame` automatically unregisters callbacks on component unmount
- `Canvas` disposes of Three.js resources on unmount
- ResizeObserver handles canvas resizing

## Migration from @react-three/fiber

Key differences:

1. Context access: `useThree()` instead of `useThree()`
2. Frame callbacks: Same API as R3F
3. No JSX for Three.js objects: Use imperative API with `onMount`
4. Manual scene management: Add/remove objects directly to scene

Benefits:

- No React dependency
- Simpler, more predictable behavior
- Full control over Three.js objects
- Better TypeScript support
