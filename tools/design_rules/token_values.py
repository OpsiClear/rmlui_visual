"""Read design tokens and resolve a token name to a dp number."""
import json
import re
from pathlib import Path

# the forms tools/design_tokens/generate.py turns into px, so every token it ships is read here
_DP = re.compile(r"([+-]?(?:\d+(?:\.\d+)?|\.\d+))dp")


def read_tokens(path: Path) -> dict[str, str]:
    data = json.loads(path.read_text(encoding="utf-8"))
    tokens = {entry["name"]: entry["value"] for entry in data["metrics"]}
    scale = data.get("scale", {})
    roles = scale.get("type_roles", {})
    if "body" in roles:
        tokens.setdefault("--font-card-body", f"{roles['body']}dp")
    if "cardTitle" in roles:
        tokens.setdefault("--font-card-title", f"{roles['cardTitle']}dp")
    return tokens


def token_dp(tokens: dict[str, str], name: str) -> int | float:
    match = _DP.fullmatch(tokens.get(name, ""))
    if not match:
        raise ValueError(f"{name}: not a dp token in tokens.json")
    number = float(match.group(1))
    return int(number) if number.is_integer() else number
