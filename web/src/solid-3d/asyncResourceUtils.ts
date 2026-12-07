export function shouldCommitAsyncResource(params: {
  cancelled: boolean;
  latestRequestId: number;
  requestId: number;
}) {
  return !params.cancelled && params.requestId === params.latestRequestId;
}

export function replaceAsyncResource<T>(params: {
  currentResource?: T;
  dispose: (resource: T) => void;
  nextResource?: T;
}) {
  if (
    params.currentResource !== undefined &&
    params.currentResource !== params.nextResource
  ) {
    params.dispose(params.currentResource);
  }

  return params.nextResource;
}
