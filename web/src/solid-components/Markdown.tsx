import {
  Component,
  createEffect,
  createSignal,
  ErrorBoundary,
  Show,
} from "solid-js";
import { GuiMarkdownMessage } from "../WebsocketMessages.ts";
import { useGuiConfig } from "./hooks/index.ts";

/**
 * Simple markdown renderer for SolidJS.
 * Uses basic HTML rendering for markdown content.
 * For more complex markdown, consider using a library like 'marked' or 'showdown'.
 */

// Simple markdown to HTML converter
function simpleMarkdownToHtml(markdown: string): string {
  let html = markdown;

  // Escape HTML first
  html = html
    .replace(/&/g, "&amp;")
    .replace(/</g, "&lt;")
    .replace(/>/g, "&gt;");

  // Headers
  html = html.replace(/^######\s+(.+)$/gm, "<h6>$1</h6>");
  html = html.replace(/^#####\s+(.+)$/gm, "<h5>$1</h5>");
  html = html.replace(/^####\s+(.+)$/gm, "<h4>$1</h4>");
  html = html.replace(/^###\s+(.+)$/gm, "<h3>$1</h3>");
  html = html.replace(/^##\s+(.+)$/gm, "<h2>$1</h2>");
  html = html.replace(/^#\s+(.+)$/gm, "<h1>$1</h1>");

  // Bold and italic
  html = html.replace(/\*\*\*(.+?)\*\*\*/g, "<strong><em>$1</em></strong>");
  html = html.replace(/\*\*(.+?)\*\*/g, "<strong>$1</strong>");
  html = html.replace(/\*(.+?)\*/g, "<em>$1</em>");
  html = html.replace(/___(.+?)___/g, "<strong><em>$1</em></strong>");
  html = html.replace(/__(.+?)__/g, "<strong>$1</strong>");
  html = html.replace(/_(.+?)_/g, "<em>$1</em>");

  // Code blocks (fenced)
  html = html.replace(/```[\w]*\n([\s\S]*?)```/g, "<pre><code>$1</code></pre>");

  // Inline code
  html = html.replace(/`([^`]+)`/g, "<code>$1</code>");

  // Links
  html = html.replace(
    /\[([^\]]+)\]\(([^)]+)\)/g,
    '<a href="$2" target="_blank" rel="noopener noreferrer">$1</a>',
  );

  // Images
  html = html.replace(
    /!\[([^\]]*)\]\(([^)]+)\)/g,
    '<img src="$2" alt="$1" style="max-width: 100%; height: auto;" />',
  );

  // Blockquotes
  html = html.replace(/^>\s+(.+)$/gm, "<blockquote>$1</blockquote>");

  // Horizontal rules
  html = html.replace(/^---+$/gm, "<hr />");
  html = html.replace(/^\*\*\*+$/gm, "<hr />");

  // Unordered lists
  html = html.replace(/^[\*\-]\s+(.+)$/gm, "<li>$1</li>");

  // Ordered lists
  html = html.replace(/^\d+\.\s+(.+)$/gm, "<li>$1</li>");

  // Wrap consecutive <li> elements in <ul>
  html = html.replace(/((?:<li>.*<\/li>\n?)+)/g, "<ul>$1</ul>");

  // Paragraphs (double newlines)
  html = html.replace(/\n\n+/g, "</p><p>");
  html = "<p>" + html + "</p>";

  // Clean up empty paragraphs
  html = html.replace(/<p>\s*<\/p>/g, "");
  html = html.replace(/<p>(<h[1-6]>)/g, "$1");
  html = html.replace(/(<\/h[1-6]>)<\/p>/g, "$1");
  html = html.replace(/<p>(<ul>)/g, "$1");
  html = html.replace(/(<\/ul>)<\/p>/g, "$1");
  html = html.replace(/<p>(<pre>)/g, "$1");
  html = html.replace(/(<\/pre>)<\/p>/g, "$1");
  html = html.replace(/<p>(<blockquote>)/g, "$1");
  html = html.replace(/(<\/blockquote>)<\/p>/g, "$1");
  html = html.replace(/<p>(<hr \/>)/g, "$1");
  html = html.replace(/(<hr \/>)<\/p>/g, "$1");

  return html;
}

interface MarkdownRendererProps {
  children?: string;
}

function MarkdownRenderer(props: MarkdownRendererProps) {
  const [html, setHtml] = createSignal("");

  createEffect(() => {
    const markdown = props.children || "";
    try {
      setHtml(simpleMarkdownToHtml(markdown));
    } catch (e) {
      console.error("Error parsing markdown:", e);
      setHtml("<p>Error parsing markdown</p>");
    }
  });

  return (
    <div
      class="markdown-content"
      innerHTML={html()}
      style={{
        "line-height": "1.3",
        "word-wrap": "break-word",
        "font-size": "var(--viser-typography-fontSize-sm)",
      }}
    />
  );
}

const MarkdownComponent: Component<{ uuid: string }> = (props) => {
  const { config, visible } = useGuiConfig<GuiMarkdownMessage>(props.uuid);

  return (
    <Show when={visible()}>
      <div
        style={{
          padding: "var(--viser-spacing-xxs) var(--viser-spacing-sm)",
          "max-width": "100%",
        }}
      >
        <ErrorBoundary
          fallback={
            <span style={{ "text-align": "center" }}>
              Markdown Failed to Render
            </span>
          }
        >
          <MarkdownRenderer>
            {config()?.props?._markdown ?? ""}
          </MarkdownRenderer>
        </ErrorBoundary>
      </div>
    </Show>
  );
};

export default MarkdownComponent;

// Also export the renderer for use elsewhere
export { MarkdownRenderer };
