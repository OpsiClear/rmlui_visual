export function resolveLeftPanelActiveContainerUuid(params: {
  activeContainerUuid: string | null;
  linkedContainerUuids: Array<string | null | undefined>;
}) {
  const availableContainers = params.linkedContainerUuids.filter(
    (uuid): uuid is string => uuid !== null && uuid !== undefined,
  );

  if (availableContainers.length === 0) {
    return null;
  }

  if (
    params.activeContainerUuid !== null &&
    availableContainers.includes(params.activeContainerUuid)
  ) {
    return params.activeContainerUuid;
  }

  return availableContainers[0];
}
