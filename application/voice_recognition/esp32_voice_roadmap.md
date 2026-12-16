# Offline Voice Recognition on ESP32-S3

## Personal project roadmap --- M0 and M1 through deployment

**Project goal:** Build a small, fully offline voice interface on an
ESP32-S3 using an INMP441 I2S microphone. The first version recognizes a
custom wake phrase, then recognizes 3--4 simple commands.

**Chosen approach** - Firmware: existing ESP-IDF project - Microphone:
INMP441 - Audio format: mono, 16 kHz, signed 16-bit PCM (verify the
actual I2S output format) - Dataset format: WAV - Training: Python +
PyTorch - Initial model direction: small CNN / depthwise-separable CNN -
Deployment target: ESP32-S3, initially using a lightweight C/C++
inference runtime

> Scope rule: do not build a general speech-to-text system. This is
> keyword spotting for a small, known set of phrases.

------------------------------------------------------------------------

## Overall roadmap

  -----------------------------------------------------------------------
  Milestone               Main outcome            Status
  ----------------------- ----------------------- -----------------------
  M0 --- Audio recording  Reliable, correctly     Next
  pipeline                formatted WAV           
                          recordings from the     
                          ESP32                   

  M1 --- Dataset          Labeled, balanced,      Next
  collection and          reproducible dataset    
  validation                                      

  M2 --- Wake phrase      Small model detects the Later
  model                   custom wake phrase      

  M3 --- Command model    Small model recognizes  Later
                          3--4 commands           

  M4 --- Embedded         Models and feature      Later
  inference               extraction run on       
                          ESP32-S3                

  M5 --- Integration and  Wake → command → action Later
  tuning                  loop works reliably     
  -----------------------------------------------------------------------

The first practical target is to complete M0 and create a small,
verified M1 dataset. Avoid training until the recordings and labels are
trustworthy.

------------------------------------------------------------------------

# M0 --- Audio recording pipeline

## Objective

Record audio using the existing INMP441 + ESP-IDF implementation and
save recordings as standard WAV files on the workstation.

## 0.1 Confirm the audio format

Use the following target format:

-   Sample rate: **16,000 samples/second**
-   Channels: **1 (mono)**
-   WAV encoding: **PCM signed 16-bit little-endian**
-   Recording duration: configurable, initially 1--2 seconds for short
    words and phrases

Important checks:

1.  Confirm what the I2S driver actually returns. INMP441 data is
    commonly transported in 24-bit slots or 32-bit I2S words; do not
    assume the raw DMA buffer is already 16-bit PCM.
2.  Confirm channel selection and alignment. The INMP441 L/R pin
    determines which I2S channel contains the microphone data.
3.  Convert the captured samples to signed 16-bit PCM consistently.
4.  Avoid clipping. Inspect peak amplitude and listen to recordings.
5.  Keep the same sample rate and preprocessing conventions for training
    and device inference.

Do not change a working I2S driver unnecessarily. Add a recording/export
layer above the existing capture code.

## 0.2 Add a simple recording mode to the firmware

Implement a temporary recording mode that:

1.  Waits for a recording trigger (button press, serial command, or
    fixed test mode).
2.  Captures a known number of samples.
3.  Writes a small header or metadata describing the sample format.
4.  Transfers the audio data to the workstation over USB serial.
5.  Indicates when the recording is complete.

For a 16 kHz, mono, 16-bit recording:

-   1 second = 32,000 bytes
-   2 seconds = 64,000 bytes
-   3 seconds = 96,000 bytes

For early tests, sending raw PCM over serial is often simpler than
implementing a WAV filesystem writer on the ESP32. The workstation can
wrap the received PCM in a WAV header.

If the board already has a suitable filesystem and you prefer saving WAV
files locally, that is also fine. The important requirement is that the
resulting files are standard PCM WAV files with correct metadata.

## 0.3 Workstation recording utility

Create a small Python utility that:

-   Receives or reads the captured PCM data.
-   Converts it to WAV using the agreed format.
-   Plays the recording back for a quick sanity check.
-   Reports duration, sample rate, peak level and RMS level.
-   Saves each recording with a unique filename and label.

Suggested project structure:

``` text
esp32-voice/
├── firmware/
│   └── your-existing-esp-idf-project/
├── tools/
│   ├── capture_serial.py
│   ├── inspect_wav.py
│   └── play_wav.py
├── dataset/
│   ├── raw/
│   └── processed/
├── training/
│   ├── config/
│   └── scripts/
└── models/
```

## 0.4 M0 acceptance checklist

-   [ ] Capture a 2-second recording from the INMP441.
-   [ ] Produce a valid mono, 16 kHz, 16-bit PCM WAV file.
-   [ ] Open and play the WAV on the workstation.
-   [ ] Speech is intelligible and not distorted.
-   [ ] Silence is reasonably quiet.
-   [ ] No obvious channel-selection or sample-alignment problem.
-   [ ] Repeat recordings produce consistent audio format and levels.

**M0 is complete when recordings are repeatable and sound correct.**

------------------------------------------------------------------------

# M1 --- Dataset collection and validation

## Objective

Build a labeled dataset for two separate classifiers:

1.  Wake phrase detector: custom phrase versus everything else.
2.  Command classifier: 3--4 commands plus unknown/non-command speech.

The custom wake phrase is intentionally undecided. Choose a short phrase
that is easy to say consistently and unlikely to occur frequently in
ordinary conversation.

## 1.1 Define the labels

Keep wake-word and command datasets separate initially.

### Wake-word dataset

Suggested directory layout:

``` text
dataset/raw/wake/
├── positive/
├── negative_speech/
├── noise/
└── silence/
```

-   `positive`: the exact custom wake phrase.
-   `negative_speech`: ordinary speech that does not contain the wake
    phrase.
-   `noise`: room noise, fans, keyboard sounds, music, etc.
-   `silence`: quiet recordings from the actual environment.

The wake model should learn the difference between the target phrase and
realistic non-target audio, not merely speech versus silence.

### Command dataset

Example labels (replace these with the commands you actually want):

``` text
dataset/raw/commands/
├── command_1/
├── command_2/
├── command_3/
├── command_4/
├── unknown_speech/
├── noise/
└── silence/
```

Use one folder per class. Keep the spoken wording reasonably consistent
for the first experiment. Later, add paraphrases if you want the same
intent to accept multiple expressions.

## 1.2 Initial collection targets

These are practical starting targets, not hard requirements.

  Data type                  Initial target
  ------------------------ ----------------
  Wake phrase positive       200--300 clips
  Wake negative speech       300--500 clips
  Wake noise/silence         100--200 clips
  Each command               100--200 clips
  Command unknown speech     200--300 clips
  Command noise/silence      100--200 clips

Start with a smaller pilot dataset first: around 30--50 examples of the
wake phrase and 20--30 examples of each command. Use it to validate the
recording and labeling workflow before collecting hundreds of clips.

## 1.3 Recording procedure

For each class:

1.  Record multiple separate takes, not one long recording chopped into
    many nearly identical clips.
2.  Vary speaking volume and distance from the microphone.
3.  Use natural variations in pace and intonation.
4.  Record in more than one session.
5.  Include realistic room noise.
6.  Keep clips long enough to contain the full phrase, with a little
    leading and trailing context.
7.  Listen to a sample of every session and inspect levels.

For the wake phrase, vary the pause and intonation naturally, but keep
the actual words unchanged during the first experiment.

For commands, initially choose short phrases that are acoustically
distinct. Avoid commands that sound almost identical.

## 1.4 Prevent dataset leakage

Do not randomly split individual clips if many clips come from the same
recording session or continuous recording. Very similar audio can end up
in both training and validation sets and make the model look better than
it really is.

Instead, split by recording session or collection day:

-   Training: approximately 70%
-   Validation: approximately 15%
-   Test: approximately 15%

Keep the test set untouched until model evaluation.

If only one speaker is available, this first dataset will primarily
measure recognition of that speaker. Add other speakers later if
multi-speaker recognition becomes a requirement.

## 1.5 Metadata

Keep a CSV manifest so every clip can be traced to its recording
conditions.

Suggested columns:

``` text
filename,label,task,session,speaker,distance,environment,notes
```

Example:

``` text
wake_0001.wav,wake,wake,session_01,speaker_01,30cm,quiet,normal pace
wake_0002.wav,negative_speech,wake,session_01,speaker_01,30cm,quiet,ordinary sentence
cmd1_0001.wav,command_1,commands,session_02,speaker_01,50cm,fan_noise,normal pace
```

Do not put personal information in filenames. Use anonymous speaker IDs
if you add more speakers.

## 1.6 Data validation script

Before training, run a validation pass over the entire dataset. Check:

-   File is readable.
-   Sample rate is 16 kHz.
-   Channel count is one.
-   Encoding is PCM 16-bit.
-   Duration is within the expected range.
-   Audio is not empty or nearly silent unless silence is the intended
    label.
-   Audio is not clipped.
-   Manifest label matches the directory and filename.

Reject or flag malformed recordings rather than silently fixing them.

## 1.7 M1 acceptance checklist

-   [ ] Wake phrase has been selected and documented.
-   [ ] Command phrases and labels have been selected.
-   [ ] Pilot recordings have been reviewed.
-   [ ] WAV format is consistent across the dataset.
-   [ ] Positive and negative examples are both present.
-   [ ] Noise and silence are represented.
-   [ ] Training/validation/test splits are separated by session.
-   [ ] CSV manifest exists and matches the files.
-   [ ] A script validates every WAV file.
-   [ ] Test data is held out from training and tuning.

**M1 is complete when the dataset can be loaded and validated
automatically, with no manual relabeling required.**

------------------------------------------------------------------------

# M2 --- Train the wake phrase model (later)

## Initial approach

Train a small PyTorch classifier to detect the selected wake phrase.

Candidate pipeline:

``` text
16 kHz PCM audio
       |
       v
Fixed-length audio window
       |
       v
Log-mel spectrogram or MFCC
       |
       v
Small CNN / DS-CNN
       |
       v
Wake phrase probability
```

Start with a small CNN. Compare MFCC and log-mel inputs only after the
basic pipeline works.

The wake phrase may straddle consecutive audio windows. The eventual
firmware should use overlapping windows and temporal confirmation rather
than relying on one isolated prediction.

Evaluate more than classification accuracy:

-   False accepts per hour in realistic background audio.
-   Missed wake phrases.
-   Detection delay.
-   Performance at different distances and noise levels.

------------------------------------------------------------------------

# M3 --- Train the command model (later)

After the wake model works, train a separate command classifier.

Initial classes:

-   3--4 actual commands.
-   Unknown speech.
-   Noise/silence, if useful for the chosen input-window design.

Initially use a fixed recording window after wake detection. This avoids
having to solve voice activity detection and command endpoint detection
at the same time.

Evaluate the confusion matrix and per-class precision/recall. A wrong
command is more harmful than rejecting a command, so tune the rejection
threshold conservatively.

------------------------------------------------------------------------

# M4 --- Deploy to ESP32-S3 (later)

The embedded pipeline will be:

``` text
INMP441
   |
   v
Existing ESP-IDF I2S capture
   |
   v
PCM conversion / ring buffer
   |
   v
Feature extraction in C/C++
   |
   v
Wake model inference
   |
   +---- no wake ----> continue listening
   |
   +---- wake -------> command capture
                           |
                           v
                     Command model
                           |
                           v
                     Application action
```

Important deployment requirements:

-   Python and C/C++ feature extraction must match closely.
-   Use INT8 quantization if supported by the selected inference
    runtime.
-   Measure tensor arena/RAM requirements on the actual board.
-   Measure inference time and CPU use.
-   Keep audio capture responsive while inference runs.
-   Do not assume the board has PSRAM; check the exact module and
    configuration.

------------------------------------------------------------------------

# M5 --- Integration and tuning (later)

Implement a simple state machine:

``` text
WAIT_FOR_WAKE
      |
      | wake phrase detected
      v
CAPTURE_COMMAND
      |
      | command window complete
      v
CLASSIFY_COMMAND
      |
      | accepted command
      v
EXECUTE_ACTION
      |
      v
COOLDOWN
      |
      v
WAIT_FOR_WAKE
```

Tune:

-   Wake threshold.
-   Number of consecutive detections required.
-   Cooldown duration.
-   Command rejection threshold.
-   Command capture duration.
-   Behavior when no command is spoken after wake activation.

A useful first behavior is to return to wake listening after a timeout
if no valid command is recognized.

------------------------------------------------------------------------

# Recommended first work session

Do these tasks in order:

1.  Inspect the current ESP-IDF I2S capture code and identify the actual
    sample representation.
2.  Add a temporary capture mode that records a fixed duration.
3.  Export one recording as WAV.
4.  Verify it is mono, 16 kHz, signed 16-bit PCM.
5.  Listen to it and inspect its waveform and peak/RMS levels.
6.  Repeat with speech, silence and ordinary room noise.
7.  Only then write the batch recording and dataset-manifest tools.

## Decisions intentionally deferred

-   Exact wake phrase.
-   Exact 3--4 commands.
-   MFCC versus log-mel input.
-   CNN architecture and model dimensions.
-   Inference runtime and quantization details.
-   Whether the two models share feature extraction code.

These decisions are easier to make after we have real recordings and
know the audio quality and memory constraints.

------------------------------------------------------------------------

## Definition of success for the first phase

At the end of M0 and M1, you should have:

1.  A working ESP32-S3 audio capture path.
2.  A workstation toolchain for creating WAV recordings.
3.  A labeled dataset for wake phrase and command recognition.
4.  A CSV manifest and automated dataset validator.
5.  Reproducible train/validation/test splits.

**Do not optimize the neural network yet. First make sure the audio and
dataset are correct.**
