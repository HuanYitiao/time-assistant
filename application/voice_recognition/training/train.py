"""Train the wake-word or command classifier."""

import argparse
import random
from pathlib import Path

import numpy as np
import torch
import yaml
from torch.utils.data import DataLoader

from dataset import AudioDataset, discover_examples, split_examples
from model import build_model

TRAINING_ROOT = Path(__file__).resolve().parent
PROJECT_ROOT = TRAINING_ROOT.parent


def _class_names(config, task, examples):
    if task == "wake":
        configured = config["models"]["wake"]["classes"]
        if set(configured) != {example.label for example in examples}:
            raise ValueError(
                f"Wake classes in config {configured} do not match dataset labels "
                f"{sorted({example.label for example in examples})}"
            )
        return list(configured)
    return sorted({example.label for example in examples})


def _set_seed(seed):
    random.seed(seed)
    np.random.seed(seed)
    torch.manual_seed(seed)
    if torch.cuda.is_available():
        torch.cuda.manual_seed_all(seed)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--task", choices=("wake", "command"), required=True)
    parser.add_argument("--dataset-root", type=Path, default=PROJECT_ROOT / "dataset")
    parser.add_argument("--config", type=Path, default=TRAINING_ROOT / "config.yaml")
    parser.add_argument("--output-dir", type=Path, default=PROJECT_ROOT / "models")
    parser.add_argument("--epochs", type=int)
    parser.add_argument("--batch-size", type=int)
    parser.add_argument("--device", default="cuda" if torch.cuda.is_available() else "cpu")
    args = parser.parse_args()

    if args.epochs is not None and args.epochs <= 0:
        parser.error("--epochs must be positive")
    if args.batch_size is not None and args.batch_size <= 0:
        parser.error("--batch-size must be positive")

    config = yaml.safe_load(args.config.read_text(encoding="utf-8"))
    seed = int(config["training"]["seed"])
    _set_seed(seed)

    examples = discover_examples(args.dataset_root, args.task, config)
    class_names = _class_names(config, args.task, examples)
    train_indices, validation_indices, _ = split_examples(examples, config, seed)
    class_to_index = {name: index for index, name in enumerate(class_names)}
    train_examples = [examples[index] for index in train_indices]
    validation_examples = [examples[index] for index in validation_indices]

    batch_size = args.batch_size or int(config["training"]["batch_size"])
    epochs = args.epochs or int(config["training"]["epochs"])
    device = torch.device(args.device)
    train_loader = DataLoader(
        AudioDataset(train_examples, class_to_index, config, training=True),
        batch_size=batch_size,
        shuffle=True,
        generator=torch.Generator().manual_seed(seed),
    )
    validation_loader = DataLoader(
        AudioDataset(validation_examples, class_to_index, config),
        batch_size=batch_size,
        shuffle=False,
    )

    model = build_model(config, len(class_names), args.task).to(device)
    counts = torch.bincount(
        torch.tensor([class_to_index[example.label] for example in train_examples]),
        minlength=len(class_names),
    ).to(device)
    class_weights = counts.sum() / (len(class_names) * counts.clamp_min(1))
    criterion = torch.nn.CrossEntropyLoss(weight=class_weights)
    optimizer = torch.optim.Adam(
        model.parameters(), lr=float(config["training"]["learning_rate"])
    )

    args.output_dir.mkdir(parents=True, exist_ok=True)
    checkpoint_path = args.output_dir / f"{args.task}_best.pt"
    best_loss = float("inf")

    for epoch in range(1, epochs + 1):
        model.train()
        train_loss = 0.0
        train_correct = 0
        train_count = 0
        for features, labels in train_loader:
            features = features.to(device)
            labels = labels.to(device)
            optimizer.zero_grad(set_to_none=True)
            logits = model(features)
            loss = criterion(logits, labels)
            loss.backward()
            optimizer.step()

            train_loss += loss.item() * labels.size(0)
            train_correct += (logits.argmax(dim=1) == labels).sum().item()
            train_count += labels.size(0)

        model.eval()
        validation_loss = 0.0
        validation_correct = 0
        validation_count = 0
        with torch.no_grad():
            for features, labels in validation_loader:
                features = features.to(device)
                labels = labels.to(device)
                logits = model(features)
                loss = criterion(logits, labels)
                validation_loss += loss.item() * labels.size(0)
                validation_correct += (logits.argmax(dim=1) == labels).sum().item()
                validation_count += labels.size(0)

        train_loss /= train_count
        validation_loss /= validation_count
        train_accuracy = train_correct / train_count
        validation_accuracy = validation_correct / validation_count
        print(
            f"epoch {epoch:03d}/{epochs}: "
            f"train_loss={train_loss:.4f} train_accuracy={train_accuracy:.3f} "
            f"validation_loss={validation_loss:.4f} "
            f"validation_accuracy={validation_accuracy:.3f}"
        )

        if validation_loss < best_loss:
            best_loss = validation_loss
            torch.save(
                {
                    "task": args.task,
                    "class_names": class_names,
                    "model_state": model.cpu().state_dict(),
                    "config": config,
                    "input_shape": list(next(iter(train_loader))[0].shape[1:]),
                    "seed": seed,
                    "epoch": epoch,
                    "validation_loss": validation_loss,
                },
                checkpoint_path,
            )
            model.to(device)

    print(f"Saved best checkpoint to {checkpoint_path}")


if __name__ == "__main__":
    main()
