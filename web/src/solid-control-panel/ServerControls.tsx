import SceneTreeTable from "./SceneTreeTable.tsx";

export default function ServerControls() {
  return (
    <div
      style={{
        display: "flex",
        "flex-direction": "column",
        gap: "var(--viser-spacing-sm)",
      }}
    >
      <div>
        <div
          style={{
            "font-weight": "var(--viser-typography-fontWeight-medium)",
            "font-size": "var(--viser-component-input-fontSize)",
          }}
        >
          Scene tree
        </div>
        <SceneTreeTable />
      </div>
    </div>
  );
}
