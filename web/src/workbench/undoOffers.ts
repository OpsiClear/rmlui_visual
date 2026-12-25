import type { createSignal } from "solid-js";

export interface UndoOffer {
  id: string; // the undo command's id
  title: string;
  message: string;
  serial: number;
}

export interface UndoOffers {
  offerUndo(id: string, title: string, message: string, restore: () => void): void;
  takeUndo(id: string): boolean;
  withdrawUndo(id: string): void;
  canUndo(id: string): boolean;
  pendingUndos(): readonly UndoOffer[];
}

export function createUndoOffers(reactive: { createSignal: typeof createSignal }): UndoOffers {
  const [pending, setPending] = reactive.createSignal<readonly UndoOffer[]>([]);
  // Callbacks stay out of the signal: they are not state a view renders.
  const restores = new Map<string, () => void>();
  let serial = 0;

  function drop(id: string): void {
    restores.delete(id);
    setPending((offers) => offers.filter((offer) => offer.id !== id));
  }

  return {
    offerUndo(id, title, message, restore) {
      restores.set(id, restore);
      setPending((offers) => [...offers.filter((offer) => offer.id !== id), { id, title, message, serial: ++serial }]);
    },
    takeUndo(id) {
      const restore = restores.get(id);
      if (!restore) return false;
      drop(id);
      restore();
      return true;
    },
    withdrawUndo: drop,
    canUndo: (id) => pending().some((offer) => offer.id === id),
    pendingUndos: pending,
  };
}
