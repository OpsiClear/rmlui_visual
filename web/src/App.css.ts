import { globalKeyframes, globalStyle } from "@vanilla-extract/css";

globalStyle("html", {
  fontSize: "92.5%",
  "@media": {
    "(max-width: 767px)": {
      fontSize: "83%",
    },
  },
});

/*
 * Pulsing-dot keyframes used by ConnectionStatus.tsx to indicate an active
 * connection attempt. Previously embedded as an inline `<style>{`@keyframes
 * pulse`...`}</style>` inside that component, which (a) leaks an extra
 * `<style>` element into the DOM on every mount and (b) declared a
 * `pulse` keyframe that collides with the `pulse` defined in
 * `component-styles.css`. Hoisted here as a uniquely-named global
 * keyframe so the rule lands in the central vanilla-extract bundle once
 * and the component can reference it by class instead of inline.
 */
globalKeyframes("viserConnectionPulse", {
  "0%, 100%": { opacity: 1 },
  "50%": { opacity: 0.3 },
});

globalStyle(".viser-connection-pulse", {
  animation: "viserConnectionPulse 1.5s ease-in-out infinite",
});
