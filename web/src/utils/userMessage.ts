// One shape for every user-facing failure. Raw diagnostics stay in details so the
// headline and the next step can be shown, wrapped and read on their own.
export interface UserMessage {
  what: string;
  why: string;
  next: string;
  action?: string;
  details?: string;
}

// The C++ side trims with isspace in the C locale, so this does not use String.trimEnd.
const trailingSpace = /[ \t\n\v\f\r]+$/;

function appendSentence(parts: string[], text: string): void {
  const part = text.replace(trailingSpace, "");
  if (part === "") return;
  parts.push(/[.!?…]$/.test(part) ? part : `${part}.`);
}

// Each non-empty part becomes one sentence and the sentences are joined by a space.
// Details come last so that truncating the text never removes the next step.
export function formatUserMessage(message: UserMessage, details: "omit" | "append" = "omit"): string {
  const parts: string[] = [];
  appendSentence(parts, message.what);
  appendSentence(parts, message.why);
  appendSentence(parts, message.next);
  if (details === "append") {
    const raw = (message.details ?? "").replace(trailingSpace, "");
    if (raw !== "") appendSentence(parts, `Details: ${raw}`);
  }
  return parts.join(" ");
}

// The caller's context supplies what, why, next and action; the caught text becomes details.
export function userMessageFrom(error: unknown, context: Omit<UserMessage, "details">): UserMessage {
  let raw = "";
  if (error instanceof Error) raw = error.message;
  else if (error !== null && error !== undefined) raw = String(error);
  const details = raw.replace(trailingSpace, "");
  return details === "" ? { ...context } : { ...context, details };
}
