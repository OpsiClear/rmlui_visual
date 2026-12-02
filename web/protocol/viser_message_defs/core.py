"""Core protocol message base classes and shared aliases."""

from __future__ import annotations

import dataclasses
from typing import ClassVar, Literal, TypeVar, override

from .. import infra


@dataclasses.dataclass(frozen=True)
class GuiSliderMark:
    value: float
    label: str | None


TagLiteral = Literal["GuiComponentMessage", "SceneNodeMessage"]

LabelAnchor = Literal[
    "top-left",
    "top-center",
    "top-right",
    "center-left",
    "center-center",
    "center-right",
    "bottom-left",
    "bottom-center",
    "bottom-right",
]


class Message(infra.Message):
    _tags: ClassVar[tuple[TagLiteral, ...]] = tuple()
    _redundancy_key_fields: ClassVar[tuple[str, ...]] = ()
    _optional_redundancy_key_fields: ClassVar[tuple[str, ...]] = tuple()
    _redundancy_disabled: ClassVar[bool] = False

    @override
    def redundancy_key(self) -> str | None:
        """Returns a unique key for deduplication in the message buffer.

        There is no implicit "auto-sniff" of message fields. Every concrete
        ``Message`` subclass must declare its dedup behavior in exactly one of
        three ways:

        1. **Opt out of dedup.** Set ``_redundancy_disabled: ClassVar[bool] =
           True`` on the subclass. ``get_redundancy_key()`` will then return
           ``None`` and the message will never be culled from the buffer. Use
           this for event-style messages (e.g. pointer events, run-once
           commands).

        2. **Declare dedup fields.** Set
           ``_redundancy_key_fields: ClassVar[tuple[str, ...]] = (...)`` to a
           tuple of field names. The key is then
           ``"ClassName_field1:value1_field2:value2_..."``. Field names listed
           in ``_optional_redundancy_key_fields`` are included only when their
           value is non-empty / non-``None``. An empty tuple yields a global
           singleton key (``"ClassName"``).

        3. **Custom logic.** Override ``redundancy_key()`` and return a
           ``str`` (groups equivalent messages) or ``None`` (never dedup). Use
           this only when the key can't be expressed declaratively (for
           example, when a single key needs to span two message classes).

        To isolate dedup across scenes, add ``"scene_id"`` to
        ``_optional_redundancy_key_fields`` (it is then included only when
        non-empty).

        If none of the above is declared this method raises
        ``NotImplementedError``. The eventual caller is
        ``Message.get_redundancy_key()`` in ``viser/infra/_messages.py``, which
        caches the result on the first call — so any per-message randomness
        (e.g. ``uuid4()``) would be silently squashed and must be modeled with
        ``_redundancy_disabled = True`` instead.
        """
        if type(self)._redundancy_disabled:
            return None

        declaring_cls = next(
            (
                base
                for base in type(self).__mro__
                if "_redundancy_key_fields" in base.__dict__
            ),
            Message,
        )
        if declaring_cls is Message:
            raise NotImplementedError(
                f"{type(self).__name__} must declare _redundancy_key_fields, "
                "set _redundancy_disabled = True, or override redundancy_key()."
            )

        key_fields = type(self)._redundancy_key_fields
        parts = [type(self).__name__]
        for field_name in type(self)._optional_redundancy_key_fields:
            value = getattr(self, field_name)
            if value not in ("", None):
                parts.append(f"{field_name}:{value}")
        for field_name in key_fields:
            parts.append(f"{field_name}:{getattr(self, field_name)}")

        return "_".join(parts)

    @classmethod
    def __init_subclass__(cls, tag: TagLiteral | None = None):
        """Tag will be used to create a union type in TypeScript."""
        super().__init_subclass__()
        if tag is not None:
            cls._tags = cls._tags + (tag,)


@dataclasses.dataclass
class _CreateSceneNodeMessage(Message, tag="SceneNodeMessage"):
    name: str
    scene_id: str = dataclasses.field(default="", kw_only=True)
    """Scene this node belongs to. Empty string = default scene."""

    @override
    def redundancy_key(self) -> str:
        """All scene nodes will have the same redundancy key."""
        prefix = f"{self.scene_id}:" if self.scene_id else ""
        return f"create-or-remove-scene-{prefix}{self.name}"


@dataclasses.dataclass
class RemoveSceneNodeMessage(Message):
    """Remove a particular node from the scene."""

    name: str
    scene_id: str = ""
    """Scene this node belongs to. Empty string = default scene."""

    @override
    def redundancy_key(self) -> str:
        # This is intentionally the same as the redundancy key for
        # _CreateSceneNodeMessage: this way, when we remove a scene node the
        # message for creating the scene node will automatically be culled.
        prefix = f"{self.scene_id}:" if self.scene_id else ""
        return f"create-or-remove-scene-{prefix}{self.name}"


@dataclasses.dataclass
class CreateSceneMessage(Message):
    """Server -> client: create a new named scene tab."""

    scene_id: str
    label: str

    @override
    def redundancy_key(self) -> str:
        return f"scene-lifecycle-{self.scene_id}"


@dataclasses.dataclass
class RemoveSceneMessage(Message):
    """Server -> client: remove a scene tab and all its nodes."""

    scene_id: str

    @override
    def redundancy_key(self) -> str:
        return f"scene-lifecycle-{self.scene_id}"


@dataclasses.dataclass
class SetActiveSceneMessage(Message):
    """Server -> client: switch the active scene tab."""

    scene_id: str

    @override
    def redundancy_key(self) -> str:
        return "active-scene"


@dataclasses.dataclass
class _CreateGuiComponentMessage(Message, tag="GuiComponentMessage"):
    uuid: str

    @override
    def redundancy_key(self) -> str:
        return f"create-or-remove-gui-{self.uuid}"


@dataclasses.dataclass
class GuiRemoveMessage(Message):
    """Sent server->client to remove a GUI element."""

    uuid: str

    @override
    def redundancy_key(self) -> str:
        # Intentionally the same as the redundancy key for
        # _CreateGuiComponentMessage.
        return f"create-or-remove-gui-{self.uuid}"


T = TypeVar("T", bound=type[Message])  # Already using Python 3.12+ style
