"""Evaluate a saved checkpoint on the held-out test split."""

import argparse
import csv
import json
from pathlib import Path

import torch
from sklearn.metrics import classification_report, confusion_matrix
from torch.utils.data import DataLoader

from dataset import AudioDataset, discover_examples, split_examples
from model import build_model

TRAINING_ROOT = Path(__file__).resolve().parent
PROJECT_ROOT = TRAINING_ROOT.parent


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--task", choices=("wake", "command"), required=True)
    parser.add_argument("--checkpoint", type=Path)
    parser.add_argument("--dataset-root", type=Path, default=PROJECT_ROOT / "dataset")
    parser.add_argument("--output-dir", type=Path, default=PROJECT_ROOT / "models")
    parser.add_argument("--device", default="cuda" if torch.cuda.is_available() else "cpu")
    args = parser.parse_args()

    checkpoint_path = args.checkpoint or args.output_dir / f"{args.task}_best.pt"
    if not checkpoint_path.is_file():
        parser.error(f"Checkpoint does not exist: {checkpoint_path}")

    device = torch.device(args.device)
    checkpoint = torch.load(checkpoint_path, map_location=device, weights_only=False)
    if checkpoint.get("task") != args.task:
        parser.error(
            f"Checkpoint task is {checkpoint.get('task')!r}, not requested task {args.task!r}"
        )

    config = checkpoint["config"]
    examples = discover_examples(args.dataset_root, args.task, config)
    _, _, test_indices = split_examples(
        examples, config, int(checkpoint["seed"])
    )
    if not test_indices:
        parser.error("The configured test split is empty")

    class_names = checkpoint["class_names"]
    class_to_index = {name: index for index, name in enumerate(class_names)}
    test_examples = [examples[index] for index in test_indices]
    unknown_labels = sorted({example.label for example in test_examples} - set(class_to_index))
    if unknown_labels:
        parser.error(f"Test split contains labels missing from checkpoint: {unknown_labels}")

    loader = DataLoader(
        AudioDataset(test_examples, class_to_index, config),
        batch_size=int(config["training"]["batch_size"]),
        shuffle=False,
    )
    model = build_model(config, len(class_names), args.task).to(device)
    model.load_state_dict(checkpoint["model_state"])
    model.eval()

    expected = []
    predicted = []
    with torch.no_grad():
        for features, labels in loader:
            logits = model(features.to(device))
            expected.extend(labels.tolist())
            predicted.extend(logits.argmax(dim=1).cpu().tolist())

    matrix = confusion_matrix(
        expected, predicted, labels=list(range(len(class_names)))
    )
    report = classification_report(
        expected,
        predicted,
        labels=list(range(len(class_names))),
        target_names=class_names,
        output_dict=True,
        zero_division=0,
    )
    args.output_dir.mkdir(parents=True, exist_ok=True)
    matrix_path = args.output_dir / f"{args.task}_confusion_matrix.csv"
    with matrix_path.open("w", newline="", encoding="utf-8") as output:
        writer = csv.writer(output)
        writer.writerow(["actual/predicted", *class_names])
        for label, row in zip(class_names, matrix.tolist()):
            writer.writerow([label, *row])

    report_path = args.output_dir / f"{args.task}_evaluation.json"
    report_path.write_text(json.dumps(report, indent=2), encoding="utf-8")
    print(classification_report(
        expected,
        predicted,
        labels=list(range(len(class_names))),
        target_names=class_names,
        zero_division=0,
    ))
    print(f"Confusion matrix: {matrix_path}")
    print(f"Metrics: {report_path}")


if __name__ == "__main__":
    main()
