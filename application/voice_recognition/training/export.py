"""Export a PyTorch checkpoint as a TFLite Micro model and C byte array."""

import argparse
import json
import re
from pathlib import Path

import torch

from model import build_model

TRAINING_ROOT = Path(__file__).resolve().parent
PROJECT_ROOT = TRAINING_ROOT.parent
CHECKPOINT_DIR = PROJECT_ROOT / "models"
FIRMWARE_MODEL_DIR = PROJECT_ROOT / "firmware" / "main" / "models"


def _write_c_array(model_path, output_dir, task):
    symbol = f"g_{task}_model_data"
    header_path = output_dir / f"{task}_model_data.h"
    source_path = output_dir / f"{task}_model_data.cc"
    guard = re.sub(r"[^A-Za-z0-9]", "_", f"{task}_model_data_h").upper()
    model_bytes = model_path.read_bytes()

    header_path.write_text(
        f"#ifndef {guard}\n"
        f"#define {guard}\n\n"
        "#include <stddef.h>\n"
        "#include <stdint.h>\n\n"
        f"extern const unsigned char {symbol}[];\n"
        f"extern const size_t {symbol}_size;\n\n"
        f"#endif  // {guard}\n",
        encoding="utf-8",
    )
    rows = [
        "    " + ", ".join(f"0x{byte:02x}" for byte in model_bytes[offset : offset + 16]) + ","
        for offset in range(0, len(model_bytes), 16)
    ]
    source_path.write_text(
        f'#include "{header_path.name}"\n\n'
        f"alignas(16) const unsigned char {symbol}[] = {{\n"
        + "\n".join(rows)
        + "\n};\n"
        + f"const size_t {symbol}_size = sizeof({symbol});\n",
        encoding="utf-8",
    )
    return header_path, source_path


def _write_command_action_map(output_dir, class_names):
    actions_path = PROJECT_ROOT / "config" / "actions.json"
    actions = json.loads(actions_path.read_text(encoding="utf-8"))["actions"]
    labels = {}
    for action in actions:
        if not action.get("enabled", True):
            continue
        label = action.get("command_label")
        if label:
            if label in labels:
                raise ValueError(f"Duplicate command_label in actions.json: {label}")
            labels[label] = int(action["id"])

    action_header = PROJECT_ROOT / "firmware" / "main" / "application" / "action_types.h"
    if not action_header.is_file():
        raise FileNotFoundError(
            f"Missing generated action definitions: run {PROJECT_ROOT / 'tools' / 'generate_actions.py'}"
        )

    header_path = output_dir / "command_action_map.h"
    source_path = output_dir / "command_action_map.cc"
    values = [str(labels.get(class_name, 0)) for class_name in class_names]
    header_path.write_text(
        "#ifndef VOICE_COMMAND_ACTION_MAP_H\n"
        "#define VOICE_COMMAND_ACTION_MAP_H\n\n"
        "#include <stddef.h>\n"
        "#include \"action_types.h\"\n\n"
        "#ifdef __cplusplus\n"
        "extern \"C\" {\n"
        "#endif\n\n"
        "extern const voice_action_t g_voice_command_actions[];\n"
        "extern const size_t g_voice_command_action_count;\n\n"
        "#ifdef __cplusplus\n"
        "}\n"
        "#endif\n\n"
        "#endif\n",
        encoding="utf-8",
    )
    source_path.write_text(
        f'#include "{header_path.name}"\n\n'
        "extern const voice_action_t g_voice_command_actions[] = {"
        + ", ".join(f"(voice_action_t){value}" for value in values)
        + "};\n"
        f"extern const size_t g_voice_command_action_count = {len(values)};\n",
        encoding="utf-8",
    )
    return header_path, source_path


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--task", choices=("wake", "command"), required=True)
    parser.add_argument("--checkpoint", type=Path)
    parser.add_argument("--output-dir", type=Path, default=FIRMWARE_MODEL_DIR)
    args = parser.parse_args()

    checkpoint_path = args.checkpoint or CHECKPOINT_DIR / f"{args.task}_best.pt"
    if not checkpoint_path.is_file():
        parser.error(f"Checkpoint does not exist: {checkpoint_path}")

    try:
        import litert_torch
    except ImportError as exc:
        raise SystemExit(
            "TFLite export requires LiteRT Torch. Install it with "
            "`python -m pip install litert-torch`."
        ) from exc

    checkpoint = torch.load(checkpoint_path, map_location="cpu", weights_only=False)
    if checkpoint.get("task") != args.task:
        parser.error(
            f"Checkpoint task is {checkpoint.get('task')!r}, not requested task {args.task!r}"
        )

    config = checkpoint["config"]
    model = build_model(config, len(checkpoint["class_names"]), args.task)
    model.load_state_dict(checkpoint["model_state"])
    model.eval()
    input_shape = tuple(checkpoint["input_shape"])
    sample_inputs = (torch.zeros((1, *input_shape), dtype=torch.float32),)

    try:
        edge_model = litert_torch.convert(model, sample_inputs)
    except Exception as exc:
        raise RuntimeError(
            "LiteRT Torch conversion failed. Check the converter's supported operators "
            "and compare its version with the project's PyTorch version."
        ) from exc

    args.output_dir.mkdir(parents=True, exist_ok=True)
    model_path = args.output_dir / f"{args.task}.tflite"
    edge_model.export(str(model_path))
    header_path, source_path = _write_c_array(model_path, args.output_dir, args.task)
    generated_paths = [header_path, source_path]
    if args.task == "command":
        generated_paths.extend(_write_command_action_map(args.output_dir, checkpoint["class_names"]))
    metadata = {
        "task": args.task,
        "classes": checkpoint["class_names"],
        "input_shape": [1, *input_shape],
        "input_type": "float32 MFCC tensor",
        "sample_rate": int(config["audio"]["sample_rate"]),
        "clip_seconds": float(config["audio"]["clip_seconds"]),
        "features": config["features"],
        "quantization": "float32",
    }
    metadata_path = args.output_dir / f"{args.task}_metadata.json"
    metadata_path.write_text(json.dumps(metadata, indent=2), encoding="utf-8")
    print(f"Exported {model_path}")
    print("Generated " + ", ".join(str(path) for path in generated_paths))
    print(f"Metadata: {metadata_path}")


if __name__ == "__main__":
    main()
