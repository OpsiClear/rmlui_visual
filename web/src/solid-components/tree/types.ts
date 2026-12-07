/**
 * Core data type for tree nodes.
 * TExtra allows custom data per node.
 */
export interface TreeNodeData<TExtra = unknown> {
  /** Unique identifier for the node */
  id: string;
  /** Display label */
  label: string;
  /** Child node IDs */
  children: string[];
  /** Custom extra data */
  extra?: TExtra;
}
