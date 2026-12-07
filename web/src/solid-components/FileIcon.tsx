/**
 * FileIcon - Maps file extensions to appropriate icons.
 *
 * Used by FileBrowser to display file type indicators.
 */

import { JSX } from "solid-js";
import { LucideIcon } from "../utils/LucideIcon.tsx";
import { TREE } from "./StyleConstants.ts";

// Extension to icon name mapping
const EXTENSION_ICONS: Record<string, string> = {
  // Code files
  py: "file-code",
  ts: "file-code",
  tsx: "file-code",
  js: "file-code",
  jsx: "file-code",
  rs: "file-code",
  go: "file-code",
  c: "file-code",
  cpp: "file-code",
  h: "file-code",
  hpp: "file-code",
  java: "file-code",
  kt: "file-code",
  swift: "file-code",
  rb: "file-code",
  php: "file-code",
  cs: "file-code",
  css: "file-code",
  scss: "file-code",
  less: "file-code",
  html: "file-code",
  vue: "file-code",
  svelte: "file-code",

  // Data files
  json: "file-json",
  yaml: "file-text",
  yml: "file-text",
  toml: "file-text",
  xml: "file-text",
  csv: "file-spreadsheet",
  xls: "file-spreadsheet",
  xlsx: "file-spreadsheet",

  // Documents
  md: "file-text",
  txt: "file-text",
  rst: "file-text",
  doc: "file-text",
  docx: "file-text",
  pdf: "file-text",

  // Images
  png: "file-image",
  jpg: "file-image",
  jpeg: "file-image",
  gif: "file-image",
  svg: "file-image",
  webp: "file-image",
  ico: "file-image",
  bmp: "file-image",

  // Video
  mp4: "file-video",
  webm: "file-video",
  avi: "file-video",
  mov: "file-video",
  mkv: "file-video",

  // Audio
  mp3: "file-audio",
  wav: "file-audio",
  ogg: "file-audio",
  flac: "file-audio",

  // Archives
  zip: "file-archive",
  tar: "file-archive",
  gz: "file-archive",
  rar: "file-archive",
  "7z": "file-archive",
};

// Named icon overrides (for custom icon prop)
const NAMED_ICONS: Record<string, string> = {
  folder: "folder",
  "folder-open": "folder-open",
  file: "file",
  code: "file-code",
  text: "file-text",
  json: "file-json",
  image: "file-image",
  video: "file-video",
  audio: "file-audio",
  archive: "file-archive",
  spreadsheet: "file-spreadsheet",
};

/**
 * Get the icon name for a file based on its path and type.
 */
function getIconNameForPath(
  path: string,
  isFolder: boolean,
  isExpanded: boolean,
): string {
  if (isFolder) {
    return isExpanded ? "folder-open" : "folder";
  }

  // Extract extension from path
  const parts = path.split(".");
  if (parts.length > 1) {
    const ext = parts[parts.length - 1].toLowerCase();
    if (ext in EXTENSION_ICONS) {
      return EXTENSION_ICONS[ext];
    }
  }

  return "file";
}

export interface FileIconProps {
  /** File path to determine icon from extension */
  path: string;
  /** Whether this is a folder */
  isFolder: boolean;
  /** Whether the folder is expanded (only for folders) */
  isExpanded?: boolean;
  /** Optional icon name override */
  icon?: string;
  /** Icon size (defaults to TREE.actionIconSize) */
  size?: string | number;
  /** Additional style */
  style?: JSX.CSSProperties;
}

/**
 * File icon component that displays an appropriate icon based on file type.
 */
export function FileIcon(props: FileIconProps): JSX.Element {
  const iconName = () => {
    // Use named icon override if provided
    if (props.icon && props.icon in NAMED_ICONS) {
      return NAMED_ICONS[props.icon];
    }
    // Otherwise determine from path
    return getIconNameForPath(
      props.path,
      props.isFolder,
      props.isExpanded ?? false,
    );
  };

  // Convert number to px string if needed
  const rawSize = props.size ?? TREE.actionIconSize;
  const iconSize = typeof rawSize === "number" ? `${rawSize}px` : rawSize;

  return (
    <span
      style={{
        display: "inline-flex",
        "align-items": "center",
        "justify-content": "center",
        "flex-shrink": "0",
        width: iconSize,
        height: iconSize,
        color: props.isFolder
          ? "var(--vscode-symbolIcon-folderForeground, var(--vscode-foreground))"
          : "var(--vscode-symbolIcon-fileForeground, var(--vscode-foreground))",
        ...props.style,
      }}
    >
      <LucideIcon name={iconName()} stroke-width={2} size={iconSize} />
    </span>
  );
}

export default FileIcon;
