export interface ImageViewerViewportSize {
  width: number;
  height: number;
}

const PANEL_PADDING = 20;

export function getImageViewerPanelSize(viewport: ImageViewerViewportSize) {
  return {
    width: Math.min(viewport.width * 0.9, 1200),
    height: Math.min(viewport.height * 0.8, 900),
  };
}

export function getImageViewerCenteredPosition(
  viewport: ImageViewerViewportSize,
) {
  const size = getImageViewerPanelSize(viewport);
  return {
    x: (viewport.width - size.width) / 2,
    y: (viewport.height - size.height) / 2,
  };
}

export function clampImageViewerPosition(
  viewport: ImageViewerViewportSize,
  x: number,
  y: number,
) {
  const size = getImageViewerPanelSize(viewport);
  return {
    x: Math.max(
      PANEL_PADDING,
      Math.min(viewport.width - size.width - PANEL_PADDING, x),
    ),
    y: Math.max(
      PANEL_PADDING,
      Math.min(viewport.height - size.height - PANEL_PADDING, y),
    ),
  };
}
