/**
 * WorkbenchDialog - A reusable dialog component built on Kobalte Dialog.
 *
 * Uses compound component pattern similar to FloatingPanel for flexible composition.
 *
 * @example
 * ```tsx
 * <WorkbenchDialog open={isOpen()} onOpenChange={setIsOpen} size="md">
 *   <WorkbenchDialog.Header>
 *     <WorkbenchDialog.Title>Dialog Title</WorkbenchDialog.Title>
 *     <WorkbenchDialog.CloseButton />
 *   </WorkbenchDialog.Header>
 *   <WorkbenchDialog.Body>
 *     Content here...
 *   </WorkbenchDialog.Body>
 *   <WorkbenchDialog.Footer>
 *     <button>Cancel</button>
 *     <button>Confirm</button>
 *   </WorkbenchDialog.Footer>
 * </WorkbenchDialog>
 * ```
 */
import {
  createContext,
  createEffect,
  JSX,
  onCleanup,
  Show,
  untrack,
  useContext,
} from "solid-js";
import { Dialog } from "@kobalte/core/dialog";
import { WorkbenchIcon } from "../../icons/WorkbenchIcon.tsx";
import { t } from "../locale.ts";
import { restoreWorkbenchFocus } from "./focusRecovery.ts";
import { acquireModalInert } from "./modalInert.ts";
import { fitOverlay } from "./overlayViewport.ts";

// =============================================================================
// Context
// =============================================================================

interface WorkbenchDialogContextType {
  size: () => "sm" | "md" | "lg";
  close: () => void;
}

const WorkbenchDialogContext = createContext<WorkbenchDialogContextType | null>(null);

function useDialogContext() {
  const context = useContext(WorkbenchDialogContext);
  if (!context) {
    throw new Error(
      "WorkbenchDialog compound components must be used within WorkbenchDialog",
    );
  }
  return context;
}

// =============================================================================
// Root Component
// =============================================================================

interface WorkbenchDialogProps {
  /** Whether the dialog is open */
  open: boolean;
  /** Callback when open state changes */
  onOpenChange: (open: boolean) => void;
  onOpenAutoFocus?: (event: Event) => void;
  /** Dialog size: sm (400px), md (500px), lg (700px) */
  size?: "sm" | "md" | "lg";
  /** Dialog content (use compound components) */
  children: JSX.Element;
}

function WorkbenchDialogRoot(props: WorkbenchDialogProps) {
  const size = () => props.size ?? "md";
  const close = () => props.onOpenChange(false);
  let previousFocus: Element | null;

  createEffect(() => {
    if (!props.open) return;
    const release = acquireModalInert(document);
    onCleanup(release);
  });

  return (
    <WorkbenchDialogContext.Provider value={{ size, close }}>
      <Dialog open={props.open} onOpenChange={props.onOpenChange}>
        <Dialog.Portal>
          <Dialog.Overlay class="rvis-dialog-overlay" ref={fitOverlay}>
            <Dialog.Content
              class={`rvis-dialog-content rvis-dialog-content-${size()}`}
              aria-modal="true"
              onPointerDownOutside={(event) => {
                if (event.detail.originalEvent.button !== 0) event.preventDefault();
              }}
              onEscapeKeyDown={(event) => {
                const target = event.target;
                if (
                  event.isComposing || event.repeat ||
                  (target instanceof Element && target.closest("[data-shortcut-recorder]"))
                ) event.preventDefault();
              }}
              onOpenAutoFocus={(event) => {
                // These controlled dialogs have no Dialog.Trigger to return to.
                previousFocus = document.activeElement;
                // Kobalte is inside an effect here. A signal read by a blur or focus listener would run it again,
                // which takes the focus back to the opener.
                untrack(() => props.onOpenAutoFocus?.(event));
              }}
              onCloseAutoFocus={(event) => {
                if (!event.defaultPrevented) {
                  event.preventDefault();
                  queueMicrotask(() => restoreWorkbenchFocus(previousFocus, document));
                }
              }}
              onClick={(e) => e.stopPropagation()}
            >
              {props.children}
            </Dialog.Content>
          </Dialog.Overlay>
        </Dialog.Portal>
      </Dialog>
    </WorkbenchDialogContext.Provider>
  );
}

// =============================================================================
// Header Component
// =============================================================================

interface WorkbenchDialogHeaderProps {
  children: JSX.Element;
}

function WorkbenchDialogHeader(props: WorkbenchDialogHeaderProps) {
  return (
    <div class="rvis-dialog-header">
      {props.children}
    </div>
  );
}

// =============================================================================
// Title Component
// =============================================================================

interface WorkbenchDialogTitleProps {
  children: JSX.Element | string;
}

function WorkbenchDialogTitle(props: WorkbenchDialogTitleProps) {
  return (
    <Dialog.Title class="rvis-dialog-title">
      {props.children}
    </Dialog.Title>
  );
}

// =============================================================================
// Close Button Component
// =============================================================================

interface WorkbenchDialogCloseButtonProps {
  children?: JSX.Element;
  disabled?: boolean;
}

function WorkbenchDialogCloseButton(props: WorkbenchDialogCloseButtonProps) {
  return (
    <Dialog.CloseButton
      class="rvis-dialog-close-button workbench-icon-button"
      aria-label={t("Close")}
      title={t("Close")}
      disabled={props.disabled}
    >
      {props.children ?? <WorkbenchIcon name="close" />}
    </Dialog.CloseButton>
  );
}

// =============================================================================
// Body Component
// =============================================================================

interface WorkbenchDialogBodyProps {
  children: JSX.Element;
  /** Whether to show separator line above body (default: true) */
  showSeparator?: boolean;
}

function WorkbenchDialogBody(props: WorkbenchDialogBodyProps) {
  const showSeparator = () => props.showSeparator ?? true;

  return (
    <>
      <Show when={showSeparator()}>
        <div class="rvis-dialog-separator" />
      </Show>
      <div class="rvis-dialog-body">
        {props.children}
      </div>
    </>
  );
}

// =============================================================================
// Footer Component
// =============================================================================

interface WorkbenchDialogFooterProps {
  children: JSX.Element;
  /** Whether to show separator line above footer (default: false) */
  showSeparator?: boolean;
}

function WorkbenchDialogFooter(props: WorkbenchDialogFooterProps) {
  const showSeparator = () => props.showSeparator ?? false;

  return (
    <>
      <Show when={showSeparator()}>
        <div class="rvis-dialog-separator" />
      </Show>
      <div class="rvis-dialog-footer">
        {props.children}
      </div>
    </>
  );
}

// =============================================================================
// Hint/Description Component
// =============================================================================

interface WorkbenchDialogHintProps {
  id?: string;
  children: JSX.Element | string;
}

function WorkbenchDialogHint(props: WorkbenchDialogHintProps) {
  return (
    <div id={props.id} class="rvis-dialog-hint">
      {props.children}
    </div>
  );
}

// =============================================================================
// Compound Component Assembly
// =============================================================================

type WorkbenchDialogComponent = typeof WorkbenchDialogRoot & {
  Header: typeof WorkbenchDialogHeader;
  Title: typeof WorkbenchDialogTitle;
  Description: typeof Dialog.Description;
  CloseButton: typeof WorkbenchDialogCloseButton;
  Body: typeof WorkbenchDialogBody;
  Footer: typeof WorkbenchDialogFooter;
  Hint: typeof WorkbenchDialogHint;
};

const WorkbenchDialog = WorkbenchDialogRoot as WorkbenchDialogComponent;
WorkbenchDialog.Header = WorkbenchDialogHeader;
WorkbenchDialog.Title = WorkbenchDialogTitle;
WorkbenchDialog.Description = Dialog.Description;
WorkbenchDialog.CloseButton = WorkbenchDialogCloseButton;
WorkbenchDialog.Body = WorkbenchDialogBody;
WorkbenchDialog.Footer = WorkbenchDialogFooter;
WorkbenchDialog.Hint = WorkbenchDialogHint;

export { useDialogContext, WorkbenchDialog };
export default WorkbenchDialog;
