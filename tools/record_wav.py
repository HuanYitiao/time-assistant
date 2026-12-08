"""Save a recording from the INMP441 test as a WAV file.

Usage: python tools/record_wav.py PORT [recording.wav]
Run it in an ESP-IDF terminal (it needs pyserial), then press BOOT on the board.
"""

import base64
import os
import sys
import wave
import zlib

import serial


def receive(port):
    """Print what the board sends until a recording arrives. Return (sample rate, audio)."""
    while True:
        line = port.readline().decode("ascii", "replace").strip()
        if not line.startswith("WAV_BEGIN"):
            if line:
                print(line, flush=True)
            continue

        _, rate, size, checksum = line.split()
        text = []
        while (line := port.readline().decode("ascii", "replace").strip()) != "WAV_END":
            if not line:
                sys.exit("The board stopped sending. Try again.")
            text.append(line)
        try:
            audio = b"".join(base64.b64decode(part, validate=True) for part in text)
        except ValueError:
            audio = b""
        if len(audio) != int(size) or zlib.crc32(audio) != int(checksum, 16):
            sys.exit("The recording was damaged during transfer. Try again.")
        return int(rate), audio


def main(port_name, path="recording.wav"):
    port = serial.Serial(baudrate=115200, timeout=2)
    port.port = port_name
    # Keep the board running instead of resetting it.
    port.dtr = False
    port.rts = False
    port.open()

    print("Connected. Press BOOT on the board to record 5 seconds (Ctrl+C to quit).")
    rate, audio = receive(port)
    with wave.open(path, "wb") as wav:
        wav.setnchannels(1)
        wav.setsampwidth(2)
        wav.setframerate(rate)
        wav.writeframes(audio)
    print(f"Saved {os.path.abspath(path)}")


if __name__ == "__main__":
    try:
        main(*sys.argv[1:])
    except KeyboardInterrupt:
        pass
