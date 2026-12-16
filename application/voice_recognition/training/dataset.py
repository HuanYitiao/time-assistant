"""Dataset discovery, validation, and reproducible train/validation/test splits."""

import csv
import warnings
from dataclasses import dataclass
from pathlib import Path

import soundfile as sf
import torch
from sklearn.model_selection import GroupShuffleSplit, train_test_split
from torch.utils.data import Dataset

from preprocessing import preprocess_audio


@dataclass(frozen=True)
class DatasetExample:
    path: Path
    label: str
    group: str | None = None


def discover_command_classes(dataset_root):
    command_root = Path(dataset_root) / "cmd_list"
    if not command_root.is_dir():
        return []
    return sorted(
        directory.name
        for directory in command_root.iterdir()
        if directory.is_dir() and any(directory.glob("*.wav"))
    )


def _wav_files(directory):
    if not directory.is_dir():
        return []
    return sorted(
        path for path in directory.rglob("*") if path.is_file() and path.suffix.lower() == ".wav"
    )


def _manifest_groups(dataset_root):
    manifest_path = dataset_root / "manifest.csv"
    if not manifest_path.exists():
        return {}

    groups = {}
    with manifest_path.open(newline="", encoding="utf-8") as manifest:
        for row in csv.DictReader(manifest):
            session = row.get("session", "").strip()
            name = row.get("filename", "").strip() or row.get("path", "").strip()
            if not session or not name:
                continue
            candidate = Path(name)
            resolved = (dataset_root / candidate).resolve() if not candidate.is_absolute() else candidate
            groups[str(resolved)] = session
            groups.setdefault(candidate.name, session)
    return groups


def _add_directory(examples, directory, label, groups, dataset_root):
    for path in _wav_files(directory):
        examples.append(
            DatasetExample(
                path=path,
                label=label,
                group=groups.get(str(path.resolve()), groups.get(path.name)),
            )
        )


def discover_examples(dataset_root, task, config):
    dataset_root = Path(dataset_root).resolve()
    groups = _manifest_groups(dataset_root)
    examples = []

    if task == "wake":
        wake_root = dataset_root / "wake_up"
        _add_directory(examples, wake_root / "positive", "wake_up", groups, dataset_root)
        _add_directory(examples, wake_root / "negative", "not_wake_up", groups, dataset_root)
        _add_directory(examples, dataset_root / "noise", "not_wake_up", groups, dataset_root)
        _add_directory(examples, dataset_root / "silence", "not_wake_up", groups, dataset_root)
    elif task == "command":
        command_root = dataset_root / "cmd_list"
        for label in discover_command_classes(dataset_root):
            _add_directory(examples, command_root / label, label, groups, dataset_root)

        unknown_label = config["models"]["command"].get("unknown_class", "unknown")
        for name in (unknown_label, "unknown_speech", "noise", "silence"):
            _add_directory(examples, dataset_root / name, unknown_label, groups, dataset_root)
    else:
        raise ValueError(f"Unknown task {task!r}; expected 'wake' or 'command'")

    unique = {example.path.resolve(): example for example in examples}
    examples = sorted(unique.values(), key=lambda example: str(example.path))
    if not examples:
        raise ValueError(f"No WAV files found for task {task!r} under {dataset_root}")

    sample_rate = int(config["audio"]["sample_rate"])
    invalid = []
    for example in examples:
        try:
            info = sf.info(example.path)
            if info.format != "WAV" or info.subtype != "PCM_16" or info.channels != 1:
                raise ValueError(
                    f"expected mono PCM_16 WAV, got {info.format}/{info.subtype}, "
                    f"{info.channels} channel(s)"
                )
            if info.samplerate != sample_rate:
                raise ValueError(f"expected {sample_rate} Hz, got {info.samplerate} Hz")
            if info.frames == 0:
                raise ValueError("file is empty")
        except (OSError, RuntimeError, ValueError) as exc:
            invalid.append(f"{example.path}: {exc}")
    if invalid:
        raise ValueError("Invalid dataset audio:\n" + "\n".join(invalid))

    if not groups:
        warnings.warn(
            "dataset/manifest.csv with a session column is missing; splitting by individual "
            "recording can leak recordings from the same session.",
            stacklevel=2,
        )
    elif any(example.group is None for example in examples):
        warnings.warn(
            "Some recordings have no session in manifest.csv; they will be split individually.",
            stacklevel=2,
        )
    return examples


def split_examples(examples, config, seed):
    dataset_config = config["dataset"]
    train_ratio = float(dataset_config["train_ratio"])
    validation_ratio = float(dataset_config["validation_ratio"])
    test_ratio = float(dataset_config["test_ratio"])
    if min(train_ratio, validation_ratio, test_ratio) <= 0 or abs(
        train_ratio + validation_ratio + test_ratio - 1.0
    ) > 1e-6:
        raise ValueError("dataset split ratios must be positive and sum to 1")

    labels = [example.label for example in examples]
    classes = sorted(set(labels))
    if len(examples) < len(classes) * 3:
        raise ValueError("Each class needs at least three recordings to create all dataset splits")

    grouped = (
        dataset_config.get("split_group") == "session"
        and all(example.group is not None for example in examples)
    )
    if not grouped:
        train_validation, test = train_test_split(
            range(len(examples)),
            test_size=test_ratio,
            random_state=seed,
            stratify=labels,
        )
        train, validation = train_test_split(
            train_validation,
            test_size=validation_ratio / (train_ratio + validation_ratio),
            random_state=seed,
            stratify=[labels[index] for index in train_validation],
        )
        return list(train), list(validation), list(test)

    groups = [example.group for example in examples]
    all_classes = set(classes)
    for attempt in range(100):
        first_split = GroupShuffleSplit(
            n_splits=1,
            test_size=test_ratio,
            random_state=seed + attempt,
        )
        train_validation, test = next(first_split.split(range(len(examples)), labels, groups))
        second_split = GroupShuffleSplit(
            n_splits=1,
            test_size=validation_ratio / (train_ratio + validation_ratio),
            random_state=seed + attempt,
        )
        train_local, validation_local = next(
            second_split.split(
                train_validation,
                [labels[index] for index in train_validation],
                [groups[index] for index in train_validation],
            )
        )
        train = [train_validation[index] for index in train_local]
        validation = [train_validation[index] for index in validation_local]
        if all(
            {labels[index] for index in split} == all_classes
            for split in (train, validation, test)
        ):
            return train, validation, list(test)
    raise ValueError(
        "Could not split by session while keeping every class in train, validation, and test. "
        "Collect more sessions per class or use split_group: recording."
    )


class AudioDataset(Dataset):
    def __init__(self, examples, class_to_index, config, training=False):
        self.examples = examples
        self.training = training
        self.class_to_index = class_to_index
        self.config = config
        self.sample_rate = int(config["audio"]["sample_rate"])

    def __len__(self):
        return len(self.examples)

    def __getitem__(self, index):
        example = self.examples[index]
        waveform, sample_rate = sf.read(example.path, dtype="float32")
        jitter = float(self.config["audio"].get("train_jitter_seconds", 0.0)) if self.training else 0.0
        features = preprocess_audio(waveform, sample_rate, self.config, jitter_seconds=jitter)
        return features, self.class_to_index[example.label]
