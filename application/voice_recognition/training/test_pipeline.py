import tempfile
import unittest
from pathlib import Path

import numpy as np
import soundfile as sf
import torch

from dataset import DatasetExample, discover_examples, split_examples
from model import build_model
from preprocessing import preprocess_audio


class VoicePipelineTests(unittest.TestCase):
    def setUp(self):
        self.config = {
            "audio": {"sample_rate": 16000, "clip_seconds": 1.0},
            "features": {
                "type": "mfcc",
                "n_mfcc": 40,
                "n_mels": 40,
                "n_fft": 512,
                "hop_length": 160,
            },
            "models": {
                "wake": {
                    "architecture": "ds_cnn",
                    "classes": ["wake_up", "not_wake_up"],
                }
            },
            "dataset": {
                "train_ratio": 0.7,
                "validation_ratio": 0.15,
                "test_ratio": 0.15,
                "split_group": "session",
            },
        }

    def test_preprocessing_resamples_and_returns_fixed_mfcc_shape(self):
        waveform = torch.zeros(8000)
        features = preprocess_audio(waveform, 8000, self.config)
        self.assertEqual(tuple(features.shape), (1, 40, 101))
        self.assertTrue(torch.isfinite(features).all())

    def test_model_returns_one_score_per_class(self):
        model = build_model(self.config, 2, "wake")
        logits = model(torch.zeros(3, 1, 40, 101))
        self.assertEqual(tuple(logits.shape), (3, 2))

    def test_discovery_rejects_non_pcm16_wav(self):
        with tempfile.TemporaryDirectory() as temporary_directory:
            root = Path(temporary_directory)
            positive = root / "wake_up" / "positive"
            negative = root / "wake_up" / "negative"
            positive.mkdir(parents=True)
            negative.mkdir(parents=True)
            sf.write(positive / "valid.wav", np.zeros(16000, dtype=np.int16), 16000)
            sf.write(
                negative / "invalid.wav",
                np.zeros(16000, dtype=np.float32),
                16000,
                subtype="FLOAT",
            )

            with self.assertRaisesRegex(ValueError, "expected mono PCM_16 WAV"):
                discover_examples(root, "wake", self.config)

    def test_session_split_keeps_groups_separate(self):
        examples = [
            DatasetExample(Path(f"{label}-{session}.wav"), label, f"{label}-{session}")
            for label in ("wake_up", "not_wake_up")
            for session in range(10)
        ]
        splits = split_examples(examples, self.config, seed=42)
        groups = [
            {examples[index].group for index in split}
            for split in splits
        ]
        self.assertFalse(groups[0] & groups[1])
        self.assertFalse(groups[0] & groups[2])
        self.assertFalse(groups[1] & groups[2])
        for split in splits:
            self.assertEqual(
                {examples[index].label for index in split},
                {"wake_up", "not_wake_up"},
            )


if __name__ == "__main__":
    unittest.main()
