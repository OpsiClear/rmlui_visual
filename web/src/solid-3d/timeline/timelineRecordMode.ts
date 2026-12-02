export interface TimelineRecordModeState {
  implemented: boolean;
  hasExactKeyframe: boolean;
  recordArmed: boolean;
}

export function canSetTimelineKeyframeValue(
  state: TimelineRecordModeState,
): boolean {
  return state.implemented && (state.hasExactKeyframe || state.recordArmed);
}

export function timelineRecordModeHint(
  state: TimelineRecordModeState,
): string | null {
  if (canSetTimelineKeyframeValue(state)) {
    return null;
  }
  if (!state.implemented) {
    return "Binding is not editable";
  }
  return "Arm REC to add key";
}
