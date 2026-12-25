"""Compatibility adapter over the external design_rules checker modules.

Prefers the split module layout (catalog, profile_checks, policy, model_checks,
formal) when present, and falls back to the legacy build.py layout for older
checkouts. The external rules folder is read-only: bytecode writing is disabled
before any import from it.
"""
from __future__ import annotations

from collections.abc import Callable, Mapping
from dataclasses import dataclass
import importlib
import importlib.util
import inspect
from pathlib import Path
import sys
import types

_LEGACY_BUILD_NAME = "design_rules_build"


@dataclass(frozen=True)
class RulesBackend:
    """Loaded design_rules backend independent of its internal module layout."""

    source: str  # "modules" | "legacy_build"
    statuses: tuple[str, ...]
    limits: Mapping[str, float]
    index: Callable[[object, str, list[str]], dict]
    validate: Callable[..., list[str]]
    check_profile: Callable[..., list[tuple[str, str, str]]]
    bind_models: Callable[[dict], None] | None = None
    theorem_lines: Callable[[], dict[str, int]] | None = None

    def wants_proof_lines(self) -> bool:
        return "proof_lines" in inspect.signature(self.validate).parameters

    def validate_graph(
        self,
        rules: dict,
        elements: dict,
        principles: dict,
        evidence: dict,
        checks: dict,
        profile: dict,
    ) -> list[str]:
        """Validate indexed graph records, binding formal models when required."""
        extra: dict[str, object] = {}
        if self.wants_proof_lines():
            if self.bind_models is None or self.theorem_lines is None:
                raise RuntimeError(
                    "design_rules validate() requires proof_lines, but "
                    "model_checks.bind_models or formal.theorem_lines is unavailable"
                )
            # rules with formal models: bind them and index their proofs first,
            # as the rules' own catalog does
            self.bind_models(rules)
            extra["proof_lines"] = self.theorem_lines()
        return self.validate(rules, elements, principles, evidence, checks, profile, **extra)


def has_modern_modules(tools_dir: Path) -> bool:
    return (tools_dir / "catalog.py").is_file() and (tools_dir / "profile_checks.py").is_file()


def has_rules(rules: Path) -> bool:
    """Return whether rules looks like a supported modern or legacy checkout."""
    tools_dir = rules / "tools"
    if not (rules / "graph" / "rules.yaml").is_file():
        return False
    return has_modern_modules(tools_dir) or (tools_dir / "build.py").is_file()


def _clear_sibling_modules(tools_dir: Path) -> None:
    for sibling in tools_dir.glob("*.py"):
        sys.modules.pop(sibling.stem, None)
    for subdir in tools_dir.iterdir():
        if subdir.is_dir() and (subdir / "__init__.py").is_file():
            prefix = f"{subdir.name}."
            for name in [n for n in sys.modules if n == subdir.name or n.startswith(prefix)]:
                sys.modules.pop(name, None)


def _import_optional(tools_dir: Path, name: str) -> types.ModuleType | None:
    if not (tools_dir / f"{name}.py").is_file():
        return None
    return importlib.import_module(name)


def _load_modern(tools_dir: Path) -> RulesBackend | None:
    if not has_modern_modules(tools_dir):
        return None
    catalog = _import_optional(tools_dir, "catalog")
    profile_checks = _import_optional(tools_dir, "profile_checks")
    if (
        catalog is None
        or profile_checks is None
        or not callable(getattr(catalog, "index", None))
        or not callable(getattr(catalog, "validate", None))
        or not callable(getattr(profile_checks, "check_profile", None))
    ):
        return None
    policy = _import_optional(tools_dir, "policy")
    model_checks = _import_optional(tools_dir, "model_checks")
    formal = _import_optional(tools_dir, "formal")
    return RulesBackend(
        source="modules",
        statuses=tuple(getattr(catalog, "STATUSES", ())),
        limits=getattr(policy, "LIMITS", {}) if policy is not None else {},
        index=catalog.index,
        validate=catalog.validate,
        check_profile=profile_checks.check_profile,
        bind_models=getattr(model_checks, "bind_models", None) if model_checks is not None else None,
        theorem_lines=getattr(formal, "theorem_lines", None) if formal is not None else None,
    )


def _load_legacy_build(tools_dir: Path) -> RulesBackend:
    build_path = tools_dir / "build.py"
    spec = importlib.util.spec_from_file_location(_LEGACY_BUILD_NAME, build_path)
    if spec is None or spec.loader is None:
        raise ImportError(f"cannot load legacy rules checker from {build_path}")
    build = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(build)

    catalog = sys.modules.get("catalog") or _import_optional(tools_dir, "catalog")
    policy = sys.modules.get("policy") or _import_optional(tools_dir, "policy")
    model_checks = getattr(build, "model_checks", None) or sys.modules.get("model_checks") or _import_optional(
        tools_dir, "model_checks"
    )
    formal = getattr(build, "formal", None) or sys.modules.get("formal") or _import_optional(tools_dir, "formal")

    statuses = (
        tuple(build.STATUSES)
        if hasattr(build, "STATUSES")
        else tuple(getattr(catalog, "STATUSES", ()))
    )
    limits = (
        build.LIMITS
        if hasattr(build, "LIMITS")
        else (getattr(policy, "LIMITS", {}) if policy is not None else {})
    )
    index = getattr(build, "index", None) or getattr(catalog, "index", None)
    validate = getattr(build, "validate", None) or getattr(catalog, "validate", None)
    check_profile = getattr(build, "check_profile", None)
    if not callable(index) or not callable(validate) or not callable(check_profile):
        raise ImportError(
            f"legacy rules checker at {build_path} is missing required index, validate, or check_profile"
        )
    return RulesBackend(
        source="legacy_build",
        statuses=statuses,
        limits=limits,
        index=index,
        validate=validate,
        check_profile=check_profile,
        bind_models=getattr(model_checks, "bind_models", None) if model_checks is not None else None,
        theorem_lines=getattr(formal, "theorem_lines", None) if formal is not None else None,
    )


def load_rules(rules: Path) -> RulesBackend:
    """Load the checker backend from rules, preferring split modules over build.py."""
    tools_dir = rules / "tools"
    sys.dont_write_bytecode = True  # before the import: the rules folder must stay byte-identical
    _clear_sibling_modules(tools_dir)
    tools_str = str(tools_dir)
    sys.path.insert(0, tools_str)
    try:
        backend = _load_modern(tools_dir)
        if backend is not None:
            return backend
        if (tools_dir / "build.py").is_file():
            return _load_legacy_build(tools_dir)
        raise ImportError(
            f"no supported design_rules backend found in {tools_dir} "
            "(expected catalog.py + profile_checks.py, or legacy build.py)"
        )
    finally:
        sys.path.remove(tools_str)
