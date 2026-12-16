"""Compact depthwise-separable CNN for MFCC keyword-spotting features."""

import torch.nn as nn


class DepthwiseSeparableBlock(nn.Module):
    def __init__(self, input_channels, output_channels, stride=1):
        super().__init__()
        self.layers = nn.Sequential(
            nn.Conv2d(
                input_channels,
                input_channels,
                kernel_size=3,
                stride=stride,
                padding=1,
                groups=input_channels,
                bias=False,
            ),
            nn.BatchNorm2d(input_channels),
            nn.ReLU(inplace=False),
            nn.Conv2d(input_channels, output_channels, kernel_size=1, bias=False),
            nn.BatchNorm2d(output_channels),
            nn.ReLU(inplace=False),
        )

    def forward(self, inputs):
        return self.layers(inputs)


class KeywordSpotter(nn.Module):
    def __init__(self, num_classes):
        super().__init__()
        self.features = nn.Sequential(
            nn.Conv2d(1, 16, kernel_size=3, stride=2, padding=1, bias=False),
            nn.BatchNorm2d(16),
            nn.ReLU(inplace=False),
            DepthwiseSeparableBlock(16, 24),
            DepthwiseSeparableBlock(24, 32, stride=2),
            DepthwiseSeparableBlock(32, 48, stride=2),
            nn.AdaptiveAvgPool2d((1, 1)),
        )
        self.classifier = nn.Linear(48, num_classes)

    def forward(self, inputs):
        features = self.features(inputs).flatten(1)
        return self.classifier(features)


def build_model(config, num_classes, task=None):
    model_config = config["models"].get(task, {}) if task else config["models"]
    architecture = model_config.get("architecture", "ds_cnn")
    if architecture != "ds_cnn":
        raise ValueError(f"Unsupported model architecture: {architecture!r}")
    if num_classes < 2:
        raise ValueError("A classifier needs at least two classes")
    return KeywordSpotter(num_classes)
