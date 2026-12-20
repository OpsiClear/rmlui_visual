import { useViewer } from "../session/ViewerContext.tsx";
import { useNotifications } from "../session/stores/NotificationProvider.tsx";
import { WorkbenchAccessibility } from "../workbench/ui/WorkbenchAccessibility.tsx";

export function StudioAccessibility() {
  const viewer = useViewer();
  const notices = useNotifications();
  return (
    <WorkbenchAccessibility
      store={viewer.workbenchStore}
      notifications={notices.notifications}
      history={notices.history}
    />
  );
}
