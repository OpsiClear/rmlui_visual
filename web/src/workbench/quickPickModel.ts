import type {
  QuickPickItem,
  QuickPickMatchedItem,
  QuickPickMatchRange,
  QuickPickPresentation,
} from "./types.ts";

const graphemes = new Intl.Segmenter(undefined, { granularity: "grapheme" });

function fold(text: string): string {
  return text.normalize("NFC").toLowerCase().replaceAll("ß", "ss")
    .replaceAll("ς", "σ").replace(/[\p{White_Space}]/gu, " ");
}

function match(
  term: string,
  text: string,
  fuzzy: boolean,
): QuickPickMatchRange[] {
  const exact = text.indexOf(term);
  if (exact >= 0) return [{ start: exact, end: exact + term.length }];
  if (!fuzzy) return [];
  const positions = [];
  let offset = 0;
  for (const char of term) {
    const start = text.indexOf(char, offset);
    if (start < 0) return [];
    offset = start + char.length;
    positions.push({ start, end: offset });
  }
  return positions;
}

function highlights(
  text: string,
  terms: string[],
  fuzzy: boolean,
): QuickPickMatchRange[] {
  if (!text || !terms.length) return [];
  let folded = "";
  const segments = Array.from(graphemes.segment(text), ({ segment, index }) => {
    const start = folded.length;
    folded += fold(segment);
    return {
      start,
      end: folded.length,
      originalStart: index,
      originalEnd: index + segment.length,
    };
  });
  const matches = terms.flatMap((term) => match(term, folded, fuzzy));
  const result: QuickPickMatchRange[] = [];
  for (const segment of segments) {
    if (
      !matches.some(({ start, end }) =>
        start < segment.end && end > segment.start
      )
    ) continue;
    const last = result.at(-1);
    if (last?.end === segment.originalStart) last.end = segment.originalEnd;
    else {result.push({
        start: segment.originalStart,
        end: segment.originalEnd,
      });}
  }
  return result;
}

export function filterQuickPickItems(
  query: string,
  items: readonly QuickPickItem[],
  presentation: QuickPickPresentation,
): QuickPickMatchedItem[] {
  const foldedQuery = fold(query).trim();
  const terms = foldedQuery ? foldedQuery.split(/ +/) : [];
  const ranked = items.flatMap((item, index) => {
    const title = fold(item.title);
    const searchable = fold(
      [
        item.category,
        item.title,
        item.shortcut,
        item.id,
        item.keywords,
        item.detail,
      ].join(" "),
    );
    const exact = terms.every((term) => searchable.includes(term));
    if (
      !exact && (presentation !== "Search" ||
        !terms.every((term) =>
          searchable.includes(term) || match(term, title, true).length
        ))
    ) return [];
    const rank = !exact
      ? 3
      : title === foldedQuery
      ? 0
      : title.startsWith(foldedQuery)
      ? 1
      : 2;
    return [{ item, index, rank }];
  });
  if (presentation !== "Menu") {
    ranked.sort((a, b) =>
      a.rank - b.rank || (b.item.priority ?? 0) - (a.item.priority ?? 0)
    );
  }
  return ranked.map(({ item, index }) => ({
    item,
    index,
    titleMatches: highlights(item.title, terms, presentation === "Search"),
    categoryMatches: highlights(
      item.category ?? "",
      terms,
      presentation === "Search",
    ),
  }));
}

/** Selection uses the original item index, as does QuickPickMatchedItem.index. */
export function initialQuickPickSelection(
  results: readonly QuickPickMatchedItem[],
): number | null {
  return results.find(({ item }) => item.enabled !== false)?.index ?? null;
}

export function moveQuickPickSelection(
  currentIndex: number | null,
  direction: 1 | -1,
  results: readonly QuickPickMatchedItem[],
): number | null {
  const enabled = results.filter(({ item }) => item.enabled !== false);
  if (!enabled.length) return null;
  const position = results.findIndex(({ index }) => index === currentIndex);
  if (position < 0) return initialQuickPickSelection(results);
  const next = direction === 1
    ? results.slice(position + 1).find(({ item }) => item.enabled !== false) ??
      enabled[0]
    : results.slice(0, position).findLast(({ item }) =>
      item.enabled !== false
    ) ?? enabled.at(-1)!;
  return next.index;
}
