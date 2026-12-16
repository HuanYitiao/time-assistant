Export both trained tasks into this directory:

```bash
python application/voice_recognition/training/export.py --task wake
python application/voice_recognition/training/export.py --task command
```

The exporter writes float32 TFLite models, C++ byte-array sources/headers, a
command-label-to-action map, and metadata. The ESP-IDF component includes the
generated sources automatically. Do not hand-edit generated model bytes or
their label/action mappings. Regenerate them after changing a checkpoint,
feature configuration, or `config/actions.json`.
