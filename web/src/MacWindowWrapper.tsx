import { type JSX, type ParentComponent } from "solid-js";

export const MacWindowWrapper: ParentComponent<{
  title: string;
  width: number;
  height: number;
  fill?: boolean;
}> = (props) => {
  const TITLEBAR_HEIGHT = 36; // px

  return (
    <div
      style={{
        width: props.fill ? "100vw" : `${props.width}px`,
        height: props.fill ? "100vh" : `${props.height}px`,
        "border-radius": "10px",
        overflow: "hidden",
        border: "1px solid rgba(0,0,0,0.2)",
        "background-color": "white",
        transform: "translateX(-50%) translateY(-50%)",
        top: "50%",
        left: "50%",
        position: "absolute",
      }}
    >
      {/* MacOS titlebar */}
      <div
        style={{
          height: `${TITLEBAR_HEIGHT}px`,
          "background-color": "#f6f6f6",
          "border-bottom": "1px solid rgba(0,0,0,0.075)",
          display: "flex",
          "align-items": "center",
          "padding-left": "12px",
          gap: "8px",
        }}
      >
        {/* Traffic light buttons */}
        <div
          style={{
            width: "12px",
            height: "12px",
            "border-radius": "50%",
            "background-color": "#ff5f57",
          }}
        />
        <div
          style={{
            width: "12px",
            height: "12px",
            "border-radius": "50%",
            "background-color": "#febc2e",
          }}
        />
        <div
          style={{
            width: "12px",
            height: "12px",
            "border-radius": "50%",
            "background-color": "#28c840",
          }}
        />
        {/* Window title */}
        <div
          style={{
            position: "absolute",
            left: "50%",
            transform: "translateX(-50%)",
            color: "#000",
            opacity: 0.4,
            "font-size": "14px",
            "font-family": "-apple-system, BlinkMacSystemFont, sans-serif",
            "font-weight": 500,
          }}
        >
          {props.title}
        </div>
      </div>
      {/* Content */}
      <div style={{ height: `calc(100% - ${TITLEBAR_HEIGHT}px)` }}>
        {props.children}
      </div>
    </div>
  );
};
