import type { TreeNodeData } from "./tree/types.ts";

export interface FileBrowserNodeData {
  path: string;
  label: string;
  is_folder: boolean;
  children?: FileBrowserNodeData[];
  icon?: string;
}

export interface FileBrowserNodeExtra {
  path: string;
  isFolder: boolean;
  icon?: string;
}

export interface FileBrowserTreeStructure {
  nodeMap: Record<string, TreeNodeData<FileBrowserNodeExtra>>;
  rootIds: string[];
  allNodeIds: string[];
}

export interface FileBrowserBreadcrumbSegment {
  label: string;
  path: string;
}

export function flattenFileBrowserData(
  data: FileBrowserNodeData[],
): FileBrowserTreeStructure {
  const nodeMap: Record<string, TreeNodeData<FileBrowserNodeExtra>> = {};
  const rootIds: string[] = [];
  const allNodeIds: string[] = [];

  function traverse(nodes: FileBrowserNodeData[]): string[] {
    const ids: string[] = [];
    for (const node of nodes) {
      const childIds = node.children ? traverse(node.children) : [];
      nodeMap[node.path] = {
        id: node.path,
        label: node.label,
        children: childIds,
        extra: {
          path: node.path,
          isFolder: node.is_folder,
          icon: node.icon,
        },
      };
      ids.push(node.path);
      allNodeIds.push(node.path);
    }
    return ids;
  }

  rootIds.push(...traverse(data));
  return { nodeMap, rootIds, allNodeIds };
}

export function filterFileBrowserData(
  data: FileBrowserNodeData[],
  query: string,
): FileBrowserNodeData[] {
  const normalizedQuery = query.trim().toLowerCase();
  if (normalizedQuery.length === 0) {
    return data;
  }

  const filterNodes = (nodes: FileBrowserNodeData[]): FileBrowserNodeData[] => {
    const filtered: FileBrowserNodeData[] = [];

    for (const node of nodes) {
      const matchesSelf = node.label.toLowerCase().includes(normalizedQuery) ||
        node.path.toLowerCase().includes(normalizedQuery);
      const filteredChildren = node.children ? filterNodes(node.children) : [];

      if (!matchesSelf && filteredChildren.length === 0) {
        continue;
      }

      filtered.push({
        ...node,
        children: matchesSelf ? node.children : filteredChildren,
      });
    }

    return filtered;
  };

  return filterNodes(data);
}

export function createFileBrowserBreadcrumbs(
  path: string | null | undefined,
  labelLookup?: (path: string) => string | undefined,
): FileBrowserBreadcrumbSegment[] {
  if (!path) {
    return [];
  }

  const segments = path.split("/").filter((segment) => segment.length > 0);
  const breadcrumbs: FileBrowserBreadcrumbSegment[] = [];
  let currentPath = "";

  for (const segment of segments) {
    currentPath = currentPath ? `${currentPath}/${segment}` : segment;
    breadcrumbs.push({
      label: labelLookup?.(currentPath) ?? segment,
      path: currentPath,
    });
  }

  return breadcrumbs;
}
