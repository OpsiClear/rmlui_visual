/**
 * Timeline composition package.
 *
 * This barrel re-exports the {@link TimelineBar} composition root and the
 * controller types consumed by sibling modules. The internal helpers live
 * alongside `TimelineBar.tsx` so the timeline UI ships as a single package
 * under `solid-3d/timeline/`.
 */

export {
  TimelineBar,
  type TimelineBindingOption,
  type TimelineBindingRow,
  type TimelineBindingRowSection,
  type TimelineBindingSection,
  type TimelineBindingSectionItem,
  type TimelineCameraBundleOption,
  type TimelineCameraOutputTrackCreateTarget,
  type TimelineController,
  type TimelineLaneCreateTarget,
  type TimelineLaneSegment,
  type TimelineLaneSegmentUpdate,
  type TimelineSequenceTrackCreateTarget,
} from "./TimelineBar.tsx";
