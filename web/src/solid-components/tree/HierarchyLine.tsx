/**
 * HierarchyLine - Vertical indent line for tree hierarchy visualization.
 */
import { Component } from "solid-js";

export interface HierarchyLineProps {
  /** Whether the row is hovered (changes line color) */
  isHovered?: boolean;
  /** Line height (default: 2em to match row height) */
  height?: string;
  /** Line width/thickness (default: 0.3em) */
  width?: string;
  /** Margin left (default: 0.375em) */
  marginLeft?: string;
}

/**
 * Vertical line component for showing tree hierarchy depth.
 * Changes color on hover for visual feedback.
 */
export const HierarchyLine: Component<HierarchyLineProps> = (props) => {
  const height = () => props.height ?? "2em";
  const width = () => props.width ?? "0.3em";
  const marginLeft = () => props.marginLeft ?? "0.375em";

  return (
    <div
      style={{
        "border-color": props.isHovered
          ? "var(--vscode-editorWidget-border)"
          : "var(--vscode-panel-border)",
        "border-left": `${width()} solid`,
        width: "0.2em",
        "margin-left": marginLeft(),
        height: height(),
        "flex-shrink": "0",
        transition: "border-color 0.1s ease",
      }}
    />
  );
};
