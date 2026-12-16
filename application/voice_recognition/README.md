# Offline Voice Recognition – ESP32-S3

This package contains a runnable Python keyword-spotting training pipeline and
ESP-IDF firmware integration points. Trained model artifacts are generated
locally and are not committed.

The intended workflow is:
1. Wake phrase detection while listening.
2. After wake-up, classify commands from `dataset/cmd_list/`.
3. Map recognized command labels to stable application action IDs from `config/actions.json`.
4. Generate shared C definitions for the ESP32 and downstream receiver.

## Layout
- `dataset/`: put WAV files into the class folders.
- `config/actions.json`: source of truth for application action IDs.
- `training/`: WAV validation, MFCC preprocessing, DS-CNN training, evaluation,
  and TFLite export.
- `models/`: generated checkpoints and deployment artifacts.
- `firmware/main/`: ESP-IDF C modules.
- `tools/generate_actions.py`: generates `action_types.h` from the JSON contract.

## Action ID contract
Treat action IDs as permanent protocol values. Never reuse an ID for a different action.
Both the ESP32 and downstream receiver should consume the same generated header or
generate their language-specific enum from the same `actions.json`.

## Train and evaluate

From the repository root, install the training requirements and train either
model:

```bash
python -m pip install -r application/voice_recognition/training/requirements.txt
python application/voice_recognition/training/train.py --task wake
python application/voice_recognition/training/evaluate.py --task wake
python application/voice_recognition/training/train.py --task command
python application/voice_recognition/training/evaluate.py --task command
```

Best checkpoints, test metrics, and confusion matrices are written to
`application/voice_recognition/models/`. WAV files must be mono, 16 kHz,
signed 16-bit PCM. The command model maps `noise/` and `silence/` into its
configured `unknown` class; add ordinary non-command speech examples too
before relying on unknown-command rejection.

When recording sessions are available, add
`application/voice_recognition/dataset/manifest.csv` with at least `filename`
and `session` columns. The split uses session groups when the manifest is
present; otherwise it warns and splits by recording.

## Recording length

Recordings may be longer than `audio.clip_seconds`. With `audio.crop: loudest` (default
in `config.yaml`) training keeps the loudest 1 s window of each file and, for the training
split only, shifts it randomly by `train_jitter_seconds`. Keep the keyword roughly centred
in recordings; do not rely on `crop: center` for long files.

## Loudness and recording levels

`features.zero_c0: true` zeroes MFCC coefficient 0 (overall loudness) in training, and the
firmware does the same (`VOICE_ZERO_C0` in `audio_features.h`). Keep both in sync and
re-export after changing either. Record clips at a normal level: if `peak` reaches 32767 the
recording is clipped, which distorts the sound. Keywords and negatives should span similar
loudness ranges.

## Export for TFLite Micro

Use a Python 3.11+ virtual environment for export (`litert-torch` requirement).
After exporting, run `python tools/list_tflite_ops.py firmware/main/models/*.tflite` and make
sure every listed op is registered in `voice_inference.cpp`.

Install the optional converter and export a trained task:

```bash
python -m pip install litert-torch
python application/voice_recognition/training/export.py --task wake
python application/voice_recognition/training/export.py --task command
```

Export writes a float32 `.tflite` model, a C++ byte-array source/header, and
metadata into `firmware/main/models/`. Export both tasks before using the
firmware component; generated model sources are added automatically during the
next ESP-IDF build. `litert-torch` currently requires Python 3.11 or newer. The
current pipeline does not perform INT8 quantization; validate operator support
and memory usage on the target before deployment.

## Generate the action enum
```bash
python application/voice_recognition/tools/generate_actions.py
```
This writes `firmware/main/application/action_types.h`.

## Python setup
```bash
python -m venv .venv
# activate the environment, then:
python -m pip install -r application/voice_recognition/training/requirements.txt
```

## Dataset convention
- `dataset/wake_up/positive/`: recordings of the wake phrase.
- `dataset/wake_up/negative/`: non-wake speech.
- `dataset/noise/` and `dataset/silence/`: background examples.
- `dataset/cmd_list/<command_label>/`: recordings for each command.

The command classifier must also be trained with suitable unknown/non-command examples;
do not assume noise and silence alone represent unknown speech.

## Firmware integration

The firmware component is registered by the project and uses the existing
INMP441 driver and Espressif's `esp-tflite-micro`. After exporting both models,
call `voice_controller_init()` and `voice_controller_run()` from an application
task. Register an action callback with `voice_controller_set_action_handler()`
before initialization to connect recognized action IDs to the application's
transport or event system.
