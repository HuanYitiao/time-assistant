"""Audio preprocessing shared by dataset loading and inference export."""

from functools import lru_cache

import torch
import torchaudio


@lru_cache(maxsize=8)
def _mfcc_transform(sample_rate, n_mfcc, n_mels, n_fft, hop_length):
    return torchaudio.transforms.MFCC(
        sample_rate=sample_rate,
        n_mfcc=n_mfcc,
        melkwargs={
            "n_fft": n_fft,
            "hop_length": hop_length,
            "n_mels": n_mels,
            "center": True,
            "power": 2.0,
        },
    )


def _loudest_start(samples, sample_count):
    """Start index of the sample_count-long window with the most energy."""
    energy = torch.cat([torch.zeros(1, dtype=torch.float64), samples.double() ** 2]).cumsum(0)
    window_energy = energy[sample_count:] - energy[:-sample_count]
    return int(torch.argmax(window_energy))


def _fit_clip(samples, sample_count, crop="center", jitter_samples=0):
    """Fit a clip to sample_count samples.

    crop="center"  : keep the middle of long clips (used for on-device parity tests).
    crop="loudest" : keep the loudest window, so the keyword is not cropped out of
                     long recordings. jitter_samples shifts the window randomly
                     (training only) so the model tolerates misaligned windows.
    """
    if crop not in ("center", "loudest"):
        raise ValueError(f"Unknown crop mode {crop!r}")
    if samples.numel() > sample_count:
        if crop == "loudest":
            start = _loudest_start(samples, sample_count)
        else:
            start = (samples.numel() - sample_count) // 2
        if jitter_samples > 0:
            start += int(torch.randint(-jitter_samples, jitter_samples + 1, (1,)))
        start = max(0, min(start, samples.numel() - sample_count))
        return samples[start : start + sample_count]
    if samples.numel() < sample_count:
        padding = sample_count - samples.numel()
        return torch.nn.functional.pad(samples, (padding // 2, padding - padding // 2))
    return samples


def preprocess_audio(samples, sample_rate, config, crop=None, jitter_seconds=0.0):
    """Return one fixed-size MFCC example shaped [1, n_mfcc, frames]."""
    if sample_rate <= 0:
        raise ValueError("sample_rate must be positive")

    audio_config = config["audio"]
    feature_config = config["features"]
    target_rate = int(audio_config["sample_rate"])
    target_count = round(target_rate * float(audio_config["clip_seconds"]))

    waveform = torch.as_tensor(samples, dtype=torch.float32)
    if waveform.ndim == 2:
        if waveform.shape[1] == 1:
            waveform = waveform[:, 0]
        elif waveform.shape[0] == 1:
            waveform = waveform[0]
        else:
            raise ValueError("preprocess_audio expects mono audio")
    if waveform.ndim != 1 or waveform.numel() == 0:
        raise ValueError("samples must be a non-empty mono waveform")

    if sample_rate != target_rate:
        waveform = torchaudio.functional.resample(waveform, sample_rate, target_rate)
    crop = crop or audio_config.get("crop", "center")
    waveform = _fit_clip(waveform, target_count, crop, round(target_rate * jitter_seconds))

    n_mfcc = int(feature_config["n_mfcc"])
    n_mels = int(feature_config.get("n_mels", max(40, n_mfcc)))
    transform = _mfcc_transform(
        target_rate,
        n_mfcc,
        n_mels,
        int(feature_config["n_fft"]),
        int(feature_config["hop_length"]),
    )
    features = transform(waveform.unsqueeze(0))
    if feature_config.get("zero_c0", False):
        # c0 only encodes overall loudness; the firmware zeroes it too (VOICE_ZERO_C0).
        features = features.clone()
        features[:, 0, :] = 0.0
    return features
