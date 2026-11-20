r"""Capture one OV5640 RGB565 frame sent by the Project 19 camcapture command.

Run from Windows PowerShell, with miniterm/monitor closed:
    python .\tools\capture_ov5640_rgb565.py sceneA COM9

Requirements: pyserial (available if python -m serial.tools.miniterm works).
The ESP32-S3 firmware must print FRAME_RGB565_BEGIN, 1200 tagged hex rows,
and FRAME_RGB565_END after its second frame has been dequeued.
"""

import re
import struct
import sys
import time
from pathlib import Path

import serial

WIDTH = 320
HEIGHT = 240
FRAME_BYTES = WIDTH * HEIGHT * 2
CHUNK_BYTES = 32
EXPECTED_ROWS = FRAME_BYTES // CHUNK_BYTES
HEX_LINE = re.compile(r"RGB565\s+(\d{5,6})\s+([0-9a-fA-F]{64})(?![0-9a-fA-F])")
ANSI = re.compile(r"\x1b\[[0-9;]*m")


def next_line(port):
    raw = port.readline()
    return ANSI.sub("", raw.decode("ascii", errors="replace")).strip()


def write_bmp(rgb565, filename, byte_order):
    """Make an ordinary 24-bit BMP; no Pillow dependency required."""
    bgr = bytearray()
    for y in range(HEIGHT - 1, -1, -1):
        for x in range(WIDTH):
            pos = (y * WIDTH + x) * 2
            pixel = int.from_bytes(rgb565[pos:pos + 2], byte_order)
            r5 = (pixel >> 11) & 0x1F
            g6 = (pixel >> 5) & 0x3F
            b5 = pixel & 0x1F
            bgr.extend((b5 * 255 // 31, g6 * 255 // 63, r5 * 255 // 31))

    image_bytes = len(bgr)
    file_header = struct.pack("<2sIHHI", b"BM", 54 + image_bytes, 0, 0, 54)
    dib_header = struct.pack("<IiiHHIIiiII", 40, WIDTH, HEIGHT, 1, 24,
                             0, image_bytes, 2835, 2835, 0, 0)
    Path(filename).write_bytes(file_header + dib_header + bgr)


def main():
    prefix = sys.argv[1] if len(sys.argv) > 1 else "sceneA"
    port_name = sys.argv[2] if len(sys.argv) > 2 else "COM9"

    print(f"Opening {port_name}; make sure miniterm/monitor is closed.")
    with serial.Serial(port_name, 115200, timeout=0.25) as port:
        time.sleep(2)
        port.reset_input_buffer()
        port.write(b"camdev\r\n")
        deadline = time.monotonic() + 15
        ready = False
        while time.monotonic() < deadline:
            line = next_line(port)
            if "OV5640 init error:" in line or "Native video check" in line:
                print(line)
            if "Native video check PASSED" in line:
                ready = True
                break
            if "Native video check FAILED" in line:
                break
        if not ready:
            raise RuntimeError("camdev did not pass. Reset the board and verify camera readiness.")

        print("Sending camcapture; collecting second-frame RGB565 dump...")
        port.write(b"camcapture\r\n")
        deadline = time.monotonic() + 120
        started = False
        ended = False
        chunks = {}
        while time.monotonic() < deadline:
            line = next_line(port)
            if not line:
                continue
            if "FRAME_RGB565_BEGIN" in line:
                started = True
                print("Found start marker.")
                continue
            if "FRAME_RGB565_END" in line:
                ended = True
                break
            if "[Capture]" in line and ("Frame received" in line or
                                         "Second frame" in line or
                                         "Register 0x503D" in line):
                print(line[:140])
            if started:
                match = HEX_LINE.search(line)
                if match:
                    offset = int(match.group(1))
                    if 0 <= offset < FRAME_BYTES and offset % CHUNK_BYTES == 0:
                        chunks[offset] = bytes.fromhex(match.group(2))

        if not started or not ended:
            raise RuntimeError("Missing frame markers. Check the firmware dump and COM port.")
        missing = [i for i in range(0, FRAME_BYTES, CHUNK_BYTES) if i not in chunks]
        if missing:
            raise RuntimeError(f"Received {len(chunks)}/{EXPECTED_ROWS} hex rows; "
                               f"first missing offsets: {missing[:10]}. "
                               "UART debug messages may have interrupted the dump.")

    frame = b"".join(chunks[i] for i in range(0, FRAME_BYTES, CHUNK_BYTES))
    assert len(frame) == FRAME_BYTES
    Path(f"{prefix}.rgb565").write_bytes(frame)
    write_bmp(frame, f"{prefix}_little.bmp", "little")
    write_bmp(frame, f"{prefix}_big.bmp", "big")
    print(f"Saved {FRAME_BYTES} bytes to {prefix}.rgb565")
    print(f"Open {prefix}_little.bmp and {prefix}_big.bmp to check byte order.")


if __name__ == "__main__":
    main()
