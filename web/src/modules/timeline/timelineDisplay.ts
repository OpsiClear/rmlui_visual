import type { TimelineDisplayMode } from "../../session/timelineTypes.ts";
export type { TimelineDisplayMode };

export interface TimelineRulerLabel {
  time: number;
  percent: number;
  label: string;
}

function normalizeTime(value: number) {
  return Number.isFinite(value) ? Math.max(0, value) : 0;
}

export function normalizeTimelineDisplayRate(rate: number) {
  return Number.isFinite(rate) && rate > 0 ? rate : 1;
}

function timelineTimecodeBase(displayRate: number) {
  return Math.max(1, Math.round(normalizeTimelineDisplayRate(displayRate)));
}

function frameDigitsForRate(displayRate: number) {
  return Math.max(
    2,
    Math.floor(Math.log10(Math.max(1, timelineTimecodeBase(displayRate) - 1))) +
      1,
  );
}

function parseNonNegativeInteger(text: string) {
  const value = Number.parseInt(text, 10);
  return Number.isNaN(value) || value < 0 ? null : value;
}

function parseNonNegativeFloat(text: string) {
  const value = Number.parseFloat(text);
  return Number.isNaN(value) || value < 0 ? null : value;
}

function stripGroupingSeparators(text: string) {
  return text.replace(/[,_\s]/g, "");
}

function niceStep(rawStep: number) {
  if (!Number.isFinite(rawStep) || rawStep <= 0) {
    return 1;
  }

  const magnitude = 10 ** Math.floor(Math.log10(rawStep));
  const normalized = rawStep / magnitude;
  if (normalized <= 1) {
    return magnitude;
  }
  if (normalized <= 2) {
    return 2 * magnitude;
  }
  if (normalized <= 5) {
    return 5 * magnitude;
  }
  return 10 * magnitude;
}

function formatTimelineSecondsRulerLabel(time: number, step: number) {
  const formatted = formatTimelineSeconds(time);
  if (step >= 1) {
    return formatted.replace(/\.000$/, "");
  }
  if (step >= 0.1) {
    return formatted.replace(/(\.\d)\d\d$/, "$1");
  }
  return formatted.replace(/0+$/, "").replace(/\.$/, "");
}

export function formatTimelineSeconds(time: number) {
  const totalMilliseconds = Math.max(0, Math.round(normalizeTime(time) * 1000));
  const hours = Math.floor(totalMilliseconds / 3_600_000);
  const minutes = Math.floor((totalMilliseconds % 3_600_000) / 60_000);
  const seconds = Math.floor((totalMilliseconds % 60_000) / 1000);
  const milliseconds = totalMilliseconds % 1000;
  const secondsText = `${seconds.toString().padStart(2, "0")}.${
    milliseconds
      .toString()
      .padStart(3, "0")
  }`;

  if (hours > 0) {
    return `${hours}:${minutes.toString().padStart(2, "0")}:${secondsText}`;
  }

  return `${minutes}:${secondsText}`;
}

export function formatTimelineFrameCount(frame: number) {
  return Math.max(0, Math.round(frame)).toLocaleString();
}

export function timelineDisplayFrameCount(
  duration: number,
  displayRate: number,
) {
  return Math.max(
    1,
    Math.ceil(
      normalizeTime(duration) * normalizeTimelineDisplayRate(displayRate),
    ),
  );
}

export function timelineDisplayFrameNumber(
  time: number,
  duration: number,
  displayRate: number,
) {
  const totalFrames = timelineDisplayFrameCount(duration, displayRate);
  const frameNumber = Math.floor(
    normalizeTime(time) * normalizeTimelineDisplayRate(displayRate) + 1e-6,
  ) + 1;
  return Math.min(totalFrames, Math.max(1, frameNumber));
}

export function formatTimelineTimecode(time: number, displayRate: number) {
  const base = timelineTimecodeBase(displayRate);
  const totalFrames = Math.floor(normalizeTime(time) * base + 1e-6);
  const frames = totalFrames % base;
  const totalSeconds = Math.floor(totalFrames / base);
  const seconds = totalSeconds % 60;
  const totalMinutes = Math.floor(totalSeconds / 60);
  const minutes = totalMinutes % 60;
  const hours = Math.floor(totalMinutes / 60);

  return `${hours.toString().padStart(2, "0")}:${
    minutes.toString().padStart(2, "0")
  }:${seconds.toString().padStart(2, "0")}:${
    frames.toString().padStart(frameDigitsForRate(displayRate), "0")
  }`;
}

export function formatTimelineDisplayValue(
  time: number,
  mode: TimelineDisplayMode,
  displayRate: number,
  duration: number,
) {
  switch (mode) {
    case "seconds":
      return formatTimelineSeconds(time);
    case "timecode":
      return formatTimelineTimecode(time, displayRate);
    case "frames":
    default:
      return formatTimelineFrameCount(
        timelineDisplayFrameNumber(time, duration, displayRate),
      );
  }
}

export function formatTimelineDisplayTotal(
  duration: number,
  mode: TimelineDisplayMode,
  displayRate: number,
) {
  if (mode === "frames") {
    return formatTimelineFrameCount(
      timelineDisplayFrameCount(duration, displayRate),
    );
  }
  return formatTimelineDisplayValue(duration, mode, displayRate, duration);
}

export function parseTimelineFrameValue(frameText: string) {
  const frame = parseNonNegativeInteger(
    stripGroupingSeparators(frameText.trim()),
  );
  return frame === null ? null : Math.max(1, frame);
}

export function parseTimelineSecondsValue(secondsText: string) {
  const trimmed = secondsText.trim();
  if (trimmed.length === 0) {
    return null;
  }
  if (!trimmed.includes(":")) {
    return parseNonNegativeFloat(stripGroupingSeparators(trimmed));
  }

  const parts = trimmed.split(":").map((part) => part.trim());
  if (
    parts.length < 2 ||
    parts.length > 3 ||
    parts.some((part) => part.length === 0)
  ) {
    return null;
  }

  const seconds = parseNonNegativeFloat(parts[parts.length - 1]);
  if (seconds === null) {
    return null;
  }
  const minutes = parseNonNegativeInteger(parts[parts.length - 2]);
  if (minutes === null) {
    return null;
  }
  const hours = parts.length === 3 ? parseNonNegativeInteger(parts[0]) : 0;
  if (hours === null) {
    return null;
  }

  return hours * 3600 + minutes * 60 + seconds;
}

export function parseTimelineTimecodeValue(
  timecodeText: string,
  displayRate: number,
) {
  const trimmed = timecodeText.trim();
  if (trimmed.length === 0) {
    return null;
  }

  const parts = trimmed.split(":").map((part) => part.trim());
  if (
    parts.length < 2 ||
    parts.length > 4 ||
    parts.some((part) => part.length === 0)
  ) {
    return null;
  }

  const values = parts.map((part) => parseNonNegativeInteger(part));
  if (values.some((value) => value === null)) {
    return null;
  }

  const numericValues = values as number[];
  let hours = 0;
  let minutes = 0;
  let seconds = 0;
  let frames = 0;

  if (numericValues.length === 2) {
    [seconds, frames] = numericValues;
  } else if (numericValues.length === 3) {
    [minutes, seconds, frames] = numericValues;
  } else {
    [hours, minutes, seconds, frames] = numericValues;
  }
  const base = timelineTimecodeBase(displayRate);
  if (minutes >= 60 || seconds >= 60 || frames >= base) {
    return null;
  }

  return hours * 3600 +
    minutes * 60 +
    seconds +
    frames / base;
}

export function parseTimelineDisplayValue(
  text: string,
  mode: TimelineDisplayMode,
  displayRate: number,
) {
  switch (mode) {
    case "seconds":
      return parseTimelineSecondsValue(text);
    case "timecode":
      return parseTimelineTimecodeValue(text, displayRate);
    case "frames":
    default: {
      const frame = parseTimelineFrameValue(text);
      if (frame === null) {
        return null;
      }
      return (frame - 1) / normalizeTimelineDisplayRate(displayRate);
    }
  }
}

export function createTimelineRulerLabels(
  duration: number,
  mode: TimelineDisplayMode,
  displayRate: number,
  maxLabels = 18,
) {
  const normalizedDuration = normalizeTime(duration);
  if (normalizedDuration <= 0) {
    return [] as TimelineRulerLabel[];
  }

  if (mode === "seconds") {
    const desiredLabelCount = Math.max(2, Math.floor(maxLabels));
    const step = niceStep(normalizedDuration / desiredLabelCount);
    const labels: TimelineRulerLabel[] = [];
    for (let time = 0; time <= normalizedDuration + step * 0.5; time += step) {
      const clampedTime = Math.min(normalizedDuration, time);
      const previousTime = labels[labels.length - 1]?.time ?? -1;
      if (Math.abs(clampedTime - previousTime) < 1e-6) {
        continue;
      }
      labels.push({
        time: clampedTime,
        percent: normalizedDuration <= 0
          ? 0
          : (clampedTime / normalizedDuration) * 100,
        label: formatTimelineSecondsRulerLabel(clampedTime, step),
      });
    }
    if (labels[labels.length - 1]?.time !== normalizedDuration) {
      labels.push({
        time: normalizedDuration,
        percent: 100,
        label: formatTimelineSecondsRulerLabel(normalizedDuration, step),
      });
    }
    return labels;
  }

  const totalFrames = timelineDisplayFrameCount(
    normalizedDuration,
    displayRate,
  );
  if (totalFrames <= 1) {
    return [{
      time: 0,
      percent: 0,
      label: mode === "timecode"
        ? formatTimelineTimecode(0, displayRate)
        : formatTimelineFrameCount(1),
    }];
  }

  const step = Math.max(
    1,
    Math.round(niceStep(totalFrames / Math.max(2, maxLabels))),
  );
  const labels: TimelineRulerLabel[] = [];
  const rate = normalizeTimelineDisplayRate(displayRate);
  for (let frame = 1; frame <= totalFrames; frame += step) {
    const time = frame === totalFrames
      ? normalizedDuration
      : (frame - 1) / rate;
    labels.push({
      time,
      percent: totalFrames <= 1 ? 0 : ((frame - 1) / (totalFrames - 1)) * 100,
      label: mode === "timecode"
        ? formatTimelineTimecode(time, displayRate)
        : formatTimelineFrameCount(frame),
    });
  }
  if (labels[labels.length - 1]?.percent !== 100) {
    labels.push({
      time: normalizedDuration,
      percent: 100,
      label: mode === "timecode"
        ? formatTimelineTimecode(normalizedDuration, displayRate)
        : formatTimelineFrameCount(totalFrames),
    });
  }
  return labels;
}
