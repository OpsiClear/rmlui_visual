/**
 * ViserDialog - A reusable dialog component built on Kobalte Dialog.
 *
 * Uses compound component pattern similar to FloatingPanel for flexible composition.
 *
 * @example
 * ```tsx
 * <ViserDialog open={isOpen()} onOpenChange={setIsOpen} size="md">
 *   <ViserDialog.Header>
 *     <ViserDialog.Title>Dialog Title</ViserDialog.Title>
 *     <ViserDialog.CloseButton />
 *   </ViserDialog.Header>
 *   <ViserDialog.Body>
 *     Content here...
 *   </ViserDialog.Body>
 *   <ViserDialog.Footer>
 *     <button>Cancel</button>
 *     <button>Confirm</button>
 *   </ViserDialog.Footer>
 * </ViserDialog>
 * ```
 */
import {
  Component,
  createContext,
  JSX,
  Show,
  splitProps,
  useContext,
} from "solid-js";
import { Dialog } from "@kobalte/core/dialog";

// =============================================================================
// Context
// =============================================================================

interface ViserDialogContextType {
  size: () => "sm" | "md" | "lg";
  close: () => void;
}

const ViserDialogContext = createContext<ViserDialogContextType | null>(null);

function useDialogContext() {
  const context = useContext(ViserDialogContext);
  if (!context) {
    throw new Error(
      "ViserDialog compound components must be used within ViserDialog",
    );
  }
  return context;
}

// =============================================================================
// Root Component
// =============================================================================

interface ViserDialogProps {
  /** Whether the dialog is open */
  open: boolean;
  /** Callback when open state changes */
  onOpenChange: (open: boolean) => void;
  /** Dialog size: sm (400px), md (500px), lg (700px) */
  size?: "sm" | "md" | "lg";
  /** Dialog content (use compound components) */
  children: JSX.Element;
}

function ViserDialogRoot(props: ViserDialogProps) {
  const size = () => props.size ?? "md";
  const close = () => props.onOpenChange(false);

  return (
    <ViserDialogContext.Provider value={{ size, close }}>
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
    </ViserDialogContext.Provider>
  );
}

// =============================================================================
// Header Component
// =============================================================================

interface ViserDialogHeaderProps {
  children: JSX.Element;
}

function ViserDialogHeader(props: ViserDialogHeaderProps) {
  return (
    <div class="viser-dialog-header">
      {props.children}
    </div>
  );
}

// =============================================================================
// Title Component
// =============================================================================

interface ViserDialogTitleProps {
  children: JSX.Element | string;
}

function ViserDialogTitle(props: ViserDialogTitleProps) {
  return (
    <Dialog.Title class="viser-dialog-title">
      {props.children}
    </Dialog.Title>
  );
}

// =============================================================================
// Close Button Component
// =============================================================================

interface ViserDialogCloseButtonProps {
  /** Custom content for the close button (default: x) */
  children?: JSX.Element;
}

function ViserDialogCloseButton(props: ViserDialogCloseButtonProps) {
  return (
    <Dialog.CloseButton class="viser-dialog-close-button">
      {props.children ?? <span>&times;</span>}
    </Dialog.CloseButton>
  );
}

// =============================================================================
// Body Component
// =============================================================================

interface ViserDialogBodyProps {
  children: JSX.Element;
  /** Whether to show separator line above body (default: true) */
  showSeparator?: boolean;
}

function ViserDialogBody(props: ViserDialogBodyProps) {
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

interface ViserDialogFooterProps {
  children: JSX.Element;
  /** Whether to show separator line above footer (default: false) */
  showSeparator?: boolean;
}

function ViserDialogFooter(props: ViserDialogFooterProps) {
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

interface ViserDialogHintProps {
  children: JSX.Element | string;
}

function ViserDialogHint(props: ViserDialogHintProps) {
  return (
    <div class="viser-dialog-hint">
      {props.children}
    </div>
  );
}

// =============================================================================
// Compound Component Assembly
// =============================================================================

type ViserDialogComponent = typeof ViserDialogRoot & {
  Header: typeof ViserDialogHeader;
  Title: typeof ViserDialogTitle;
  CloseButton: typeof ViserDialogCloseButton;
  Body: typeof ViserDialogBody;
  Footer: typeof ViserDialogFooter;
  Hint: typeof ViserDialogHint;
};

const ViserDialog = ViserDialogRoot as ViserDialogComponent;
ViserDialog.Header = ViserDialogHeader;
ViserDialog.Title = ViserDialogTitle;
ViserDialog.CloseButton = ViserDialogCloseButton;
ViserDialog.Body = ViserDialogBody;
ViserDialog.Footer = ViserDialogFooter;
ViserDialog.Hint = ViserDialogHint;

export { useDialogContext, ViserDialog };
export default ViserDialog;
