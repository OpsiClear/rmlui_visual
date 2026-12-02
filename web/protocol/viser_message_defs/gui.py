"""GUI component and interaction protocol messages."""

from __future__ import annotations

import dataclasses
from typing import Any, ClassVar, Literal, override

import numpy as np
import numpy.typing as npt

from .. import theme, uplot
from .._types import LiteralColor
from .core import GuiSliderMark, Message, _CreateGuiComponentMessage


@dataclasses.dataclass
class ResetGuiMessage(Message):
    """Reset GUI."""

    _redundancy_key_fields: ClassVar[tuple[str, ...]] = ()


@dataclasses.dataclass
class GuiBaseProps:
    """Base message type containing fields commonly used by GUI inputs."""

    order: float
    """Order value for arranging GUI elements. """
    label: str
    """Label text for the GUI element."""
    hint: str | None
    """Optional hint text for the GUI element."""
    visible: bool
    """Visibility state of the GUI element."""
    disabled: bool
    """Disabled state of the GUI element."""
    control_layout: Literal["horizontal", "vertical", "none"]
    """Layout of the control's label."""


@dataclasses.dataclass
class GuiFolderProps:
    order: float
    """Order value for arranging GUI elements. """
    label: str
    """Label text for the GUI folder."""
    visible: bool
    """Visibility state of the GUI folder."""
    expand_by_default: bool
    """Whether the folder should be expanded by default."""


@dataclasses.dataclass
class GuiFolderMessage(_CreateGuiComponentMessage):
    container_uuid: str
    props: GuiFolderProps


@dataclasses.dataclass
class GuiMarkdownProps:
    order: float
    """Order value for arranging GUI elements. """
    _markdown: str
    """(Private) Markdown content to be displayed."""
    visible: bool
    """Visibility state of the markdown element."""


@dataclasses.dataclass
class GuiMarkdownMessage(_CreateGuiComponentMessage):
    container_uuid: str
    props: GuiMarkdownProps


@dataclasses.dataclass
class GuiHtmlProps:
    order: float
    """Order value for arranging GUI elements. """
    content: str
    """HTML content to be displayed."""
    visible: bool
    """Visibility state of the HTML element."""


@dataclasses.dataclass
class GuiHtmlMessage(_CreateGuiComponentMessage):
    container_uuid: str
    props: GuiHtmlProps


@dataclasses.dataclass
class GuiProgressBarProps:
    order: float
    """Order value for arranging GUI elements. """
    animated: bool
    """Whether the progress bar should be animated."""
    color: LiteralColor | tuple[int, int, int] | None
    """Color of the progress bar."""
    visible: bool
    """Visibility state of the progress bar."""


@dataclasses.dataclass
class GuiProgressBarMessage(_CreateGuiComponentMessage):
    value: float
    container_uuid: str
    props: GuiProgressBarProps


@dataclasses.dataclass
class GuiPlotlyProps:
    order: float
    """Order value for arranging GUI elements. """
    _plotly_json_str: str
    """(Private) JSON string representation of the Plotly figure."""
    aspect: float
    """Aspect ratio of the plot."""
    visible: bool
    """Visibility state of the plot."""


@dataclasses.dataclass
class GuiPlotlyMessage(_CreateGuiComponentMessage):
    container_uuid: str
    props: GuiPlotlyProps


@dataclasses.dataclass
class GuiUplotProps:
    order: float
    """Order value for arranging GUI elements. """
    data: tuple[npt.NDArray[np.float64], ...]
    """Tuple of 1D numpy arrays containing chart data. First array is x-axis data,
    subsequent arrays are y-axis data for each series. All arrays must have matching
    lengths. Minimum 2 arrays required."""
    mode: Literal[1, 2] | None
    """Chart layout mode: 1 = aligned (all series share axes), 2 = faceted (each series
    gets its own subplot panel). Defaults to 1."""
    title: str | None
    """Chart title displayed at the top of the plot."""
    series: tuple[uplot.Series, ...]
    """Series configuration objects defining visual appearance (colors, line styles, labels)
    and behavior for each data array. Must match data tuple length."""
    bands: tuple[uplot.Band, ...] | None
    """High/low range visualizations between adjacent series indices. Useful for confidence
    intervals, error bounds, or min/max ranges."""
    scales: dict[str, uplot.Scale] | None
    """Scale definitions controlling data-to-pixel mapping and axis ranges. Enables features
    like auto-ranging, manual bounds, time-based scaling, and logarithmic distributions.
    Multiple scales support dual-axis charts."""
    axes: tuple[uplot.Axis, ...] | None
    """Axis configuration for positioning (top/right/bottom/left), tick formatting, grid
    styling, and spacing. Controls visual appearance of chart axes."""
    legend: uplot.Legend | None
    """Legend display options including positioning, styling, and custom value formatting
    for hover states."""
    cursor: uplot.Cursor | None
    """Interactive cursor behavior including hover detection, drag-to-zoom, and crosshair
    appearance. Controls user interaction with the chart."""
    focus: uplot.Focus | None
    """Visual highlighting when hovering over series. Controls alpha transparency of
    non-focused series to emphasize the active one."""
    aspect: float
    """Width-to-height ratio for chart display (width/height). 1.0 = square, >1.0 = wider.
    """
    visible: bool
    """Whether the chart is visible in the interface."""


@dataclasses.dataclass
class GuiUplotMessage(_CreateGuiComponentMessage):
    container_uuid: str
    props: GuiUplotProps


@dataclasses.dataclass
class GuiImageProps:
    order: float
    """Order value for arranging GUI elements. """
    label: str | None
    """Label text for the image."""
    _data: bytes | None
    """Binary data of the image."""
    _format: Literal["jpeg", "png"]
    """Format of the provided image ('jpeg' or 'png'). Synchronized
    """
    visible: bool
    """Visibility state of the image."""
    control_layout: Literal["horizontal", "vertical", "none"] = "vertical"
    """Layout of the control label."""


@dataclasses.dataclass
class GuiImageMessage(_CreateGuiComponentMessage):
    container_uuid: str
    props: GuiImageProps


@dataclasses.dataclass
class GuiTabGroupProps:
    _tab_labels: tuple[str, ...]
    """(Private) Tuple of labels for each tab."""
    _tab_icon_names: tuple[str | None, ...]
    """(Private) Tuple of HTML strings for icons of each tab, or None if no icon."""
    _tab_container_ids: tuple[str, ...]
    """(Private) Tuple of container IDs for each tab."""
    order: float
    """Order value for arranging GUI elements. """
    visible: bool
    """Visibility state of the tab group."""


@dataclasses.dataclass
class GuiTabGroupMessage(_CreateGuiComponentMessage):
    container_uuid: str
    props: GuiTabGroupProps


@dataclasses.dataclass
class GuiModalMessage(Message):
    order: float
    uuid: str
    title: str
    with_close_button: bool
    """Whether to show a close button (X) in the top-right corner."""

    @override
    def redundancy_key(self) -> str:
        return f"modal-{self.uuid}"


@dataclasses.dataclass
class GuiCloseModalMessage(Message):
    uuid: str

    @override
    def redundancy_key(self) -> str:
        return f"modal-{self.uuid}"


@dataclasses.dataclass
class GuiButtonProps(GuiBaseProps):
    color: LiteralColor | tuple[int, int, int] | None
    """Color of the button."""
    _icon_name: str | None
    """(Private) HTML string for the icon to be displayed on the button."""
    has_click_listener: bool = False
    """Whether Python has registered a click/hold callback."""


@dataclasses.dataclass
class GuiButtonMessage(_CreateGuiComponentMessage):
    value: bool
    container_uuid: str
    props: GuiButtonProps


@dataclasses.dataclass
class GuiUploadButtonProps(GuiBaseProps):
    color: LiteralColor | tuple[int, int, int] | None
    """Color of the upload button."""
    _icon_name: str | None
    """(Private) HTML string for the icon to be displayed on the upload button."""
    mime_type: str
    """MIME type of the files that can be uploaded."""


@dataclasses.dataclass
class GuiUploadButtonMessage(_CreateGuiComponentMessage):
    container_uuid: str
    props: GuiUploadButtonProps


@dataclasses.dataclass
class GuiSliderProps(GuiBaseProps):
    min: float
    """Minimum value for the slider."""
    max: float
    """Maximum value for the slider."""
    step: float
    """Step size for the slider."""
    precision: int
    """Number of decimal places to display for the slider value."""
    _marks: tuple[GuiSliderMark, ...] | None
    """(Private) Optional tuple of GuiSliderMark objects to display custom marks on the slider."""
    has_drag_listener: bool = False
    """Whether Python has registered drag start/end callbacks."""


@dataclasses.dataclass
class GuiSliderMessage(_CreateGuiComponentMessage):
    value: float
    container_uuid: str
    props: GuiSliderProps


@dataclasses.dataclass
class GuiMultiSliderProps(GuiBaseProps):
    min: float
    """Minimum value for the multi-slider."""
    max: float
    """Maximum value for the multi-slider."""
    step: float
    """Step size for the multi-slider."""
    min_range: float | None
    """Minimum allowed range between slider handles."""
    precision: int
    """Number of decimal places to display for the multi-slider values."""
    fixed_endpoints: bool
    """If True, the first and last handles cannot be moved."""
    _marks: tuple[GuiSliderMark, ...] | None
    """(Private) Optional tuple of GuiSliderMark objects to display custom marks on the multi-slider."""


@dataclasses.dataclass
class GuiMultiSliderMessage(_CreateGuiComponentMessage):
    value: tuple[float, ...]
    container_uuid: str
    props: GuiMultiSliderProps


@dataclasses.dataclass
class GuiNumberProps(GuiBaseProps):
    precision: int
    """Number of decimal places to display for the number value."""
    step: float
    """Step size for incrementing/decrementing the number value."""
    min: float | None
    """Minimum allowed value for the number input."""
    max: float | None
    """Maximum allowed value for the number input."""
    has_focus_listener: bool = False
    """Whether Python has registered a focus callback."""
    has_blur_listener: bool = False
    """Whether Python has registered a blur callback."""


@dataclasses.dataclass
class GuiNumberMessage(_CreateGuiComponentMessage):
    value: float
    container_uuid: str
    props: GuiNumberProps


@dataclasses.dataclass
class GuiRgbProps(GuiBaseProps):
    pass


@dataclasses.dataclass
class GuiRgbMessage(_CreateGuiComponentMessage):
    value: tuple[int, int, int]
    container_uuid: str
    props: GuiRgbProps


@dataclasses.dataclass
class GuiRgbaProps(GuiBaseProps):
    pass


@dataclasses.dataclass
class GuiRgbaMessage(_CreateGuiComponentMessage):
    value: tuple[int, int, int, int]
    container_uuid: str
    props: GuiRgbaProps


@dataclasses.dataclass
class GuiCheckboxProps(GuiBaseProps):
    pass


@dataclasses.dataclass
class GuiCheckboxMessage(_CreateGuiComponentMessage):
    value: bool
    container_uuid: str
    props: GuiCheckboxProps


@dataclasses.dataclass
class GuiToggleButtonProps(GuiBaseProps):
    color: LiteralColor | tuple[int, int, int] | None
    """Color of the toggle button when active."""
    _icon_name: str | None
    """(Private) HTML string for the icon to be displayed on the toggle button."""


@dataclasses.dataclass
class GuiToggleButtonMessage(_CreateGuiComponentMessage):
    value: bool
    container_uuid: str
    props: GuiToggleButtonProps


@dataclasses.dataclass
class GuiListProps(GuiBaseProps):
    options: tuple[str, ...]
    """List of options to display."""
    multi_select: bool
    """Whether multiple items can be selected."""
    row_buttons: tuple[str, ...] | None = None
    """Optional button labels for each row. If provided, must match length of options."""
    orientation: Literal["vertical", "horizontal"] = "vertical"
    """Orientation of the list."""


@dataclasses.dataclass
class GuiListMessage(_CreateGuiComponentMessage):
    value: tuple[int, ...] | int | None
    """Selected index(es) - tuple for multi-select, int for single, None if nothing selected."""
    container_uuid: str
    props: GuiListProps


@dataclasses.dataclass
class GuiTableProps(GuiBaseProps):
    columns: tuple[str, ...]
    """Column headers for the table."""
    rows: tuple[tuple[str, ...], ...]
    """Table data as rows."""
    editable: bool = False
    """Whether cells can be edited."""
    cell_selectable: bool = False
    """Whether individual cells can be selected (vs row selection)."""
    boolean_columns: tuple[int, ...] = ()
    """Column indices that should be rendered as checkboxes. Values should be 'true' or 'false'."""
    row_buttons: tuple[str, ...] | None = None
    """Optional button labels for each row. If provided, must match length of rows."""
    cell_buttons: tuple[tuple[str | None, ...], ...] | None = None
    """Optional 2D array of button labels for specific cells. None means no button for that cell.
    If provided, must match dimensions of rows (rows x columns)."""
    dropdown_columns: dict[int, tuple[str, ...]] | None = None
    """Optional dict mapping column indices to dropdown options. Cells in these columns render as dropdowns."""
    toggle_columns: tuple[int, ...] = ()
    """Column indices that should be rendered as toggle buttons. Values should be 'true' or 'false'."""
    row_selection_radio: bool = False
    """Whether to show a radio button in the first column for row selection."""


@dataclasses.dataclass
class GuiTableMessage(_CreateGuiComponentMessage):
    value: tuple[int, int] | tuple[int, ...] | int | None
    """Selected cell (row, col) when cell_selectable=True, or row index(es) when cell_selectable=False.
    Tuple[int, int] for cell selection, tuple[int, ...] for multi-row select, int for single row, None if nothing selected."""
    container_uuid: str
    props: GuiTableProps


@dataclasses.dataclass
class GuiVector2Props(GuiBaseProps):
    min: tuple[float, float] | None
    """Minimum allowed values for each component of the vector."""
    max: tuple[float, float] | None
    """Maximum allowed values for each component of the vector."""
    step: float
    """Step size for incrementing/decrementing each component of the vector."""
    precision: int
    """Number of decimal places to display for each component of the vector."""


@dataclasses.dataclass
class GuiVector2Message(_CreateGuiComponentMessage):
    value: tuple[float, float]
    container_uuid: str
    props: GuiVector2Props


@dataclasses.dataclass
class GuiVector3Props(GuiBaseProps):
    min: tuple[float, float, float] | None
    """Minimum allowed values for each component of the vector."""
    max: tuple[float, float, float] | None
    """Maximum allowed values for each component of the vector."""
    step: float
    """Step size for incrementing/decrementing each component of the vector."""
    precision: int
    """Number of decimal places to display for each component of the vector."""


@dataclasses.dataclass
class GuiVector3Message(_CreateGuiComponentMessage):
    value: tuple[float, float, float]
    container_uuid: str
    props: GuiVector3Props


@dataclasses.dataclass
class GuiTextProps(GuiBaseProps):
    multiline: bool
    has_focus_listener: bool = False
    """Whether Python has registered a focus callback."""
    has_blur_listener: bool = False
    """Whether Python has registered a blur callback."""


@dataclasses.dataclass
class GuiTextMessage(_CreateGuiComponentMessage):
    value: str
    container_uuid: str
    props: GuiTextProps


@dataclasses.dataclass
class GuiDropdownProps(GuiBaseProps):
    # This will actually be manually overridden for better types.
    options: tuple[str, ...]
    """Tuple of options for the dropdown."""
    searchable: bool
    """Whether the dropdown is searchable."""


@dataclasses.dataclass
class GuiDropdownMessage(_CreateGuiComponentMessage):
    value: str
    container_uuid: str
    props: GuiDropdownProps


@dataclasses.dataclass
class GuiButtonGroupProps(GuiBaseProps):
    options: tuple[str, ...]
    """Tuple of options for the button group."""


@dataclasses.dataclass
class GuiButtonGroupMessage(_CreateGuiComponentMessage):
    value: str
    container_uuid: str
    props: GuiButtonGroupProps


@dataclasses.dataclass
class GuiMenuProps(GuiBaseProps):
    _icon_name: str | None
    """HTML for the icon to display on the menu button."""
    menu_trigger: Literal["click", "hover", "context_menu"] = "click"
    """How the menu is triggered."""


@dataclasses.dataclass
class GuiMenuMessage(_CreateGuiComponentMessage):
    value: bool
    container_uuid: str
    props: GuiMenuProps


@dataclasses.dataclass
class GuiActivityBarItemProps:
    order: float
    """Order value for arranging activity bar items."""
    _icon_name: str
    """HTML for the icon to display."""
    hint: str | None
    """Tooltip text for the item."""
    visible: bool
    """Visibility state of the item."""
    disabled: bool
    """Disabled state of the item."""
    active: bool
    """Whether this item is currently active/selected."""
    linked_container_uuid: str | None = None
    """Optional UUID of a container to show when this item is active."""
    has_click_listener: bool = False
    """Whether Python has registered a click callback."""


@dataclasses.dataclass
class GuiActivityBarItemMessage(_CreateGuiComponentMessage):
    value: bool
    """Whether the item is active."""
    container_uuid: str
    props: GuiActivityBarItemProps


@dataclasses.dataclass
class GuiRadioProps(GuiBaseProps):
    options: tuple[str, ...]
    """Tuple of options for the radio group."""
    orientation: Literal["horizontal", "vertical"]
    """Orientation of the radio buttons."""
    variant: Literal["default", "segmented"] = "default"
    """Variant of the radio group. 'segmented' looks like a button group."""


@dataclasses.dataclass
class GuiRadioMessage(_CreateGuiComponentMessage):
    value: str
    container_uuid: str
    props: GuiRadioProps


# ============================================================================
# Toolbar System
# ============================================================================


@dataclasses.dataclass
class GuiToolbarContainerProps:
    """Properties for a toolbar container."""

    order: float
    """Order value for arranging toolbar containers."""
    visible: bool
    """Visibility state of the toolbar."""
    orientation: Literal["horizontal", "vertical"]
    """Orientation of the toolbar items."""


@dataclasses.dataclass
class GuiToolbarContainerMessage(_CreateGuiComponentMessage):
    """GUI component message for a toolbar container."""

    container_uuid: str
    props: GuiToolbarContainerProps


@dataclasses.dataclass
class GuiToolbarIconButtonProps:
    """Properties for a toolbar icon button."""

    order: float
    """Order value for arranging toolbar items."""
    _icon_name: str
    """HTML for the icon to display."""
    hint: str | None
    """Tooltip text for the button."""
    visible: bool
    """Visibility state of the button."""
    disabled: bool
    """Disabled state of the button."""
    active: bool
    """Whether this button is in an active/pressed state."""
    color: LiteralColor | tuple[int, int, int] | None
    """Optional color for the button icon."""
    has_click_listener: bool = False
    """Whether Python has registered a click callback."""


@dataclasses.dataclass
class GuiToolbarIconButtonMessage(_CreateGuiComponentMessage):
    """GUI component message for a toolbar icon button."""

    value: bool
    """Set to True when clicked."""
    container_uuid: str
    props: GuiToolbarIconButtonProps


@dataclasses.dataclass
class GuiToolbarSeparatorProps:
    """Properties for a toolbar separator."""

    order: float
    """Order value for arranging toolbar items."""
    visible: bool
    """Visibility state of the separator."""


@dataclasses.dataclass
class GuiToolbarSeparatorMessage(_CreateGuiComponentMessage):
    """GUI component message for a toolbar separator."""

    container_uuid: str
    props: GuiToolbarSeparatorProps


@dataclasses.dataclass
class GuiToolbarDropdownProps:
    """Properties for a toolbar dropdown menu."""

    order: float
    """Order value for arranging toolbar items."""
    _icon_name: str
    """HTML for the icon to display."""
    hint: str | None
    """Tooltip text for the dropdown."""
    visible: bool
    """Visibility state of the dropdown."""
    disabled: bool
    """Disabled state of the dropdown."""
    options: tuple[str, ...]
    """Available options in the dropdown."""


@dataclasses.dataclass
class GuiToolbarDropdownMessage(_CreateGuiComponentMessage):
    """GUI component message for a toolbar dropdown menu."""

    value: str
    """Currently selected option."""
    container_uuid: str
    props: GuiToolbarDropdownProps


@dataclasses.dataclass
class GuiDateProps(GuiBaseProps):
    min_date: str | None
    """Minimum selectable date in ISO format (YYYY-MM-DD)."""
    max_date: str | None
    """Maximum selectable date in ISO format (YYYY-MM-DD)."""
    clearable: bool
    """Whether the date can be cleared."""
    placeholder: str
    """Placeholder text when no date is selected."""


@dataclasses.dataclass
class GuiDateMessage(_CreateGuiComponentMessage):
    value: str | None
    """Selected date in ISO format (YYYY-MM-DD), or None if no date is selected."""
    container_uuid: str
    props: GuiDateProps


# Type for tree node data: {"label": str, "value": str, "children": list[...]}
TreeNodeData = dict[str, Any]

# Type for row action button: {"id": str, "label": str, "icon": str | None, "show_on_hover": bool}
TreeRowAction = dict[str, Any]


@dataclasses.dataclass
class GuiTreeProps(GuiBaseProps):
    data: tuple[TreeNodeData, ...]
    """Tree node data as a tuple of dicts with label, value, and optional children."""
    selectable: bool
    """Whether nodes can be selected."""
    multi_select: bool
    """Whether multiple nodes can be selected."""
    default_expanded: bool
    """Whether to expand all nodes by default."""
    row_actions: tuple[TreeRowAction, ...]
    """Row action buttons that appear on the right side of each row."""


@dataclasses.dataclass
class GuiTreeMessage(_CreateGuiComponentMessage):
    value: tuple[str, ...] | str | None
    """Selected node value(s). Tuple for multi-select, string for single, None for no selection."""
    container_uuid: str
    props: GuiTreeProps


@dataclasses.dataclass
class TreeRowActionMessage(Message):
    """Client -> server message when a tree row action button is clicked."""

    _redundancy_disabled: ClassVar[bool] = True

    uuid: str
    """Tree component UUID."""
    action_id: str
    """Unique identifier for the row action."""
    node_id: str
    """ID/value of the node the action was triggered on."""


# Type for file browser node data: {"path": str, "label": str, "is_folder": bool, "children": list[...], "icon": str | None}
FileBrowserNodeData = dict[str, Any]

# Type for custom context menu action: {"id": str, "label": str, "icon": str | None, "shortcut": str | None, "show_for": "file" | "folder" | "both"}
FileBrowserContextAction = dict[str, Any]

# FileBrowser row actions extend TreeRowAction with show_for field
# Type: {"id": str, "label": str, "icon": str | None, "show_on_hover": bool, "show_for": "file" | "folder" | "both"}
FileBrowserRowAction = (
    TreeRowAction  # Alias - same structure, FileBrowser adds show_for
)


@dataclasses.dataclass
class GuiFileBrowserProps(GuiBaseProps):
    """Properties for a file browser GUI component."""

    data: tuple[FileBrowserNodeData, ...]
    """File tree data as a tuple of dicts with path, label, is_folder, and optional children/icon."""
    selectable: bool
    """Whether files/folders can be selected."""
    multi_select: bool
    """Whether multiple files/folders can be selected."""
    default_expanded: bool
    """Whether to expand all folders by default."""
    show_search: bool
    """Whether to show the search/filter input."""
    show_breadcrumbs: bool
    """Whether to show breadcrumb navigation."""
    editable: bool
    """Whether rename/delete/create operations are enabled."""
    draggable: bool
    """Whether drag-and-drop reordering is enabled."""
    custom_actions: tuple[FileBrowserContextAction, ...]
    """Custom context menu actions registered by the user."""
    row_actions: tuple[FileBrowserRowAction, ...]
    """Row action buttons that appear on the right side of each row."""


@dataclasses.dataclass
class GuiFileBrowserMessage(_CreateGuiComponentMessage):
    """GUI component message for a file browser widget."""

    value: tuple[str, ...] | str | None
    """Selected file path(s). Tuple for multi-select, string for single, None for no selection."""
    container_uuid: str
    props: GuiFileBrowserProps


@dataclasses.dataclass
class FileBrowserRenameMessage(Message):
    """Client -> server message when a file/folder is renamed."""

    _redundancy_disabled: ClassVar[bool] = True

    uuid: str
    """FileBrowser component UUID."""
    old_path: str
    """Original file path."""
    new_name: str
    """New file/folder name (not full path)."""


@dataclasses.dataclass
class FileBrowserDeleteMessage(Message):
    """Client -> server message when files/folders are deleted."""

    _redundancy_disabled: ClassVar[bool] = True

    uuid: str
    """FileBrowser component UUID."""
    paths: tuple[str, ...]
    """Paths of files/folders to delete."""


@dataclasses.dataclass
class FileBrowserCreateMessage(Message):
    """Client -> server message when a new file/folder is created."""

    _redundancy_disabled: ClassVar[bool] = True

    uuid: str
    """FileBrowser component UUID."""
    parent_path: str
    """Parent folder path where the new item will be created."""
    name: str
    """Name of the new file/folder."""
    is_folder: bool
    """Whether to create a folder (True) or file (False)."""


@dataclasses.dataclass
class FileBrowserMoveMessage(Message):
    """Client -> server message when files/folders are moved via drag-and-drop."""

    _redundancy_disabled: ClassVar[bool] = True

    uuid: str
    """FileBrowser component UUID."""
    source_paths: tuple[str, ...]
    """Paths of files/folders being moved."""
    target_path: str
    """Target location path."""
    position: Literal["before", "after", "inside"]
    """Where to place relative to target: before, after, or inside (for folders)."""


@dataclasses.dataclass
class FileBrowserCustomActionMessage(Message):
    """Client -> server message when a custom context menu action is triggered."""

    _redundancy_disabled: ClassVar[bool] = True

    uuid: str
    """FileBrowser component UUID."""
    action_id: str
    """Unique identifier for the custom action."""
    paths: tuple[str, ...]
    """Selected file/folder paths when the action was triggered."""


@dataclasses.dataclass
class FileBrowserRowActionMessage(Message):
    """Client -> server message when a row action button is clicked."""

    _redundancy_disabled: ClassVar[bool] = True

    uuid: str
    """FileBrowser component UUID."""
    action_id: str
    """Unique identifier for the row action."""
    path: str
    """Path of the file/folder the action was triggered on."""


@dataclasses.dataclass
class FileEditorOpenMessage(Message):
    """Server -> client message to open a file in the editor dialog."""

    _redundancy_key_fields: ClassVar[tuple[str, ...]] = ("uuid", "file_path")

    uuid: str
    """FileBrowser component UUID that triggered this."""
    file_path: str
    """Path of the file to open."""
    content: str
    """File content to display."""
    language: str
    """Language ID for syntax highlighting (e.g., 'python', 'javascript')."""
    readonly: bool
    """Whether the file should be opened in read-only mode."""


@dataclasses.dataclass
class FileEditorSaveMessage(Message):
    """Client -> server message when user saves a file in the editor."""

    _redundancy_disabled: ClassVar[bool] = True

    uuid: str
    """FileBrowser component UUID."""
    file_path: str
    """Path of the file being saved."""
    content: str
    """New file content."""


@dataclasses.dataclass
class FileEditorCloseMessage(Message):
    """Client -> server message when user closes the editor."""

    _redundancy_disabled: ClassVar[bool] = True

    uuid: str
    """FileBrowser component UUID."""
    file_path: str
    """Path of the file that was closed."""
    dirty: bool
    """Whether the file had unsaved changes."""


@dataclasses.dataclass
class GuiUpdateMessage(Message):
    """Sent client<->server when any property of a GUI component is changed."""

    uuid: str
    updates: dict[str, Any]
    """Mapping from property name to new value."""

    @override
    def redundancy_key(self) -> str:
        # Key excludes field names so consecutive updates to different
        # properties of the same element can be merged in the buffer.
        return type(self).__name__ + "-" + self.uuid


@dataclasses.dataclass
class GuiFocusMessage(Message):
    """Client -> server message when a GUI input receives focus."""

    _redundancy_disabled: ClassVar[bool] = True

    uuid: str


@dataclasses.dataclass
class GuiBlurMessage(Message):
    """Client -> server message when a GUI input loses focus."""

    _redundancy_disabled: ClassVar[bool] = True

    uuid: str


@dataclasses.dataclass
class GuiDragStartMessage(Message):
    """Client -> server message when dragging starts on a GUI slider/number input."""

    _redundancy_disabled: ClassVar[bool] = True

    uuid: str


@dataclasses.dataclass
class GuiDragEndMessage(Message):
    """Client -> server message when dragging ends on a GUI slider/number input."""

    _redundancy_disabled: ClassVar[bool] = True

    uuid: str


@dataclasses.dataclass
class SceneNodeUpdateMessage(Message):
    """Sent client<->server when any property of a scene node is changed."""

    name: str
    updates: dict[str, Any]
    """Mapping from property name to new value."""
    scene_id: str = ""

    @override
    def redundancy_key(self) -> str:
        # Key excludes field names so consecutive updates to different
        # properties of the same node can be merged in the buffer.
        prefix = f"{self.scene_id}:" if self.scene_id else ""
        return type(self).__name__ + "-" + prefix + self.name


@dataclasses.dataclass
class ThemeConfigurationMessage(Message):
    """Message from server->client to configure parts of the GUI."""

    _redundancy_key_fields: ClassVar[tuple[str, ...]] = ()

    titlebar_content: theme.TitlebarConfig | None
    show_share_button: bool
    # Left panel configuration
    left_panel_visible: bool
    left_panel_width: Literal["small", "medium", "large"]
    # Right panel configuration
    right_panel_visible: bool = True
    """Whether the right panel is visible. Defaults to True for backwards compatibility."""
    right_panel_layout: Literal["floating", "collapsible", "fixed"] = "collapsible"
    """Layout mode for the right panel. Defaults to floating for backwards compatibility."""
    right_panel_width: Literal["small", "medium", "large"] = "large"
    """Width of the right panel. Defaults to large."""
    # Other panels
    top_panel_visible: bool = False
    vscode_theme: str | None = None
    """VS Code theme JSON string. When provided, applies the theme's colors directly.
    Supports any VS Code theme format with 'name', 'type', and 'colors' fields."""
    page_title: str = "Viewer"
    """Browser page title. Defaults to 'Viewer'."""
    show_hover_info: bool = True
    """Whether to show hover info tooltips on UI elements. Defaults to True."""
