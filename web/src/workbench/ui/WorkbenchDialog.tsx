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
  JSX,
  Show,
  useContext,
} from "solid-js";
import { Dialog } from "@kobalte/core/dialog";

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
  /** Dialog size: sm (400px), md (500px), lg (700px) */
  size?: "sm" | "md" | "lg";
  /** Dialog content (use compound components) */
  children: JSX.Element;
}

function WorkbenchDialogRoot(props: WorkbenchDialogProps) {
  const size = () => props.size ?? "md";
  const close = () => props.onOpenChange(false);

  return (
    <WorkbenchDialogContext.Provider value={{ size, close }}>
      <Dialog open={props.open} onOpenChange={props.onOpenChange}>
        <Dialog.Portal>
          <Dialog.Overlay class="viser-dialog-overlay">
            <Dialog.Content
              class={`viser-dialog-content viser-dialog-content-${size()}`}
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
    <div class="viser-dialog-header">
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
    <Dialog.Title class="viser-dialog-title">
      {props.children}
    </Dialog.Title>
  );
}

// =============================================================================
// Close Button Component
// =============================================================================

interface WorkbenchDialogCloseButtonProps {
  /** Custom content for the close button (default: x) */
  children?: JSX.Element;
}

function WorkbenchDialogCloseButton(props: WorkbenchDialogCloseButtonProps) {
  return (
    <Dialog.CloseButton class="viser-dialog-close-button">
      {props.children ?? <span>&times;</span>}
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
        <div class="viser-dialog-separator" />
      </Show>
      <div class="viser-dialog-body">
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
        <div class="viser-dialog-separator" />
      </Show>
      <div class="viser-dialog-footer">
        {props.children}
      </div>
    </>
  );
}

// =============================================================================
// Hint/Description Component
// =============================================================================

interface WorkbenchDialogHintProps {
  children: JSX.Element | string;
}

function WorkbenchDialogHint(props: WorkbenchDialogHintProps) {
  return (
    <div class="viser-dialog-hint">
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
  CloseButton: typeof WorkbenchDialogCloseButton;
  Body: typeof WorkbenchDialogBody;
  Footer: typeof WorkbenchDialogFooter;
  Hint: typeof WorkbenchDialogHint;
};

const WorkbenchDialog = WorkbenchDialogRoot as WorkbenchDialogComponent;
WorkbenchDialog.Header = WorkbenchDialogHeader;
WorkbenchDialog.Title = WorkbenchDialogTitle;
WorkbenchDialog.CloseButton = WorkbenchDialogCloseButton;
WorkbenchDialog.Body = WorkbenchDialogBody;
WorkbenchDialog.Footer = WorkbenchDialogFooter;
WorkbenchDialog.Hint = WorkbenchDialogHint;

export { useDialogContext, WorkbenchDialog };
export default WorkbenchDialog;
