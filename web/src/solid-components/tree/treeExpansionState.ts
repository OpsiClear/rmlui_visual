/**
 * Get default expanded state (all nodes expanded).
 */
export function getAllExpandedState(allNodeIds: string[]): Record<string, boolean> {
  const state: Record<string, boolean> = {};
  for (const id of allNodeIds) {
    state[id] = true;
  }
  return state;
}
