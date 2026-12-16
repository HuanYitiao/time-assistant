"""List the operators a .tflite model needs, to match the firmware's op resolver.

Usage: python tools/list_tflite_ops.py firmware/main/models/wake.tflite [command.tflite ...]
Each printed op must have a matching resolver.AddXxx() call in voice_inference.cpp
(e.g. CONV_2D -> AddConv2D, MEAN -> AddMean, FULLY_CONNECTED -> AddFullyConnected).
"""
import sys

try:
    from ai_edge_litert.interpreter import Interpreter
except ImportError:  # fall back to full TensorFlow if that is what is installed
    from tensorflow.lite.python.interpreter import Interpreter


def main(paths):
    if not paths:
        raise SystemExit(__doc__)
    needed = set()
    for path in paths:
        interpreter = Interpreter(model_path=path)
        ops = sorted({detail["op_name"] for detail in interpreter._get_ops_details()})
        print(f"{path}: {', '.join(ops)}")
        needed.update(ops)
    print("\nUnion:", ", ".join(sorted(needed)))


if __name__ == "__main__":
    main(sys.argv[1:])
