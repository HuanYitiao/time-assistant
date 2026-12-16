"""Generate a C action enum from config/actions.json."""
import json
import re
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
SOURCE = ROOT / "config" / "actions.json"
OUTPUT = ROOT / "firmware" / "main" / "application" / "action_types.h"

def c_identifier(name):
    value = re.sub(r"[^A-Za-z0-9_]", "_", name.upper())
    if not value or value[0].isdigit():
        value = "_" + value
    return value

def main():
    data = json.loads(SOURCE.read_text(encoding="utf-8"))
    lines = [
        "#ifndef ACTION_TYPES_H",
        "#define ACTION_TYPES_H",
        "",
        "#include <stdint.h>",
        "",
        f"/* Generated from config/actions.json; schema_version={data['schema_version']}. */",
        "typedef enum {",
        "    ACTION_NONE = 0,"
    ]
    seen_ids = {0}
    seen_names = set()
    for action in data["actions"]:
        if not action.get("enabled", True):
            continue
        action_id = int(action["id"])
        name = c_identifier(action["name"])
        if action_id in seen_ids:
            raise ValueError(f"Duplicate action ID: {action_id}")
        if name in seen_names:
            raise ValueError(f"Duplicate action name: {name}")
        seen_ids.add(action_id)
        seen_names.add(name)
        lines.append(f"    ACTION_{name} = {action_id},")
    lines += ["} voice_action_t;", "", "#endif /* ACTION_TYPES_H */", ""]
    OUTPUT.parent.mkdir(parents=True, exist_ok=True)
    OUTPUT.write_text("\n".join(lines), encoding="utf-8")
    print(f"Generated {OUTPUT}")

if __name__ == "__main__":
    main()
