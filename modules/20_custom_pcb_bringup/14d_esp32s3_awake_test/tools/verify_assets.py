#!/usr/bin/env python3
"""Run from anywhere; verifies generated firmware arrays against source files."""
from pathlib import Path
import base64
import hashlib
import re

root = Path(__file__).resolve().parents[1]
pairs = [
    ("src/test_jpeg.inc", "assets/test.JPG"),
    ("src/gts_root_r4_der.inc", "certs/gts_root_r4.der"),
    ("src/isrgrootx1_der.inc", "certs/isrgrootx1.der"),
]
for generated, original in pairs:
    text = (root / generated).read_text(encoding="utf-8")
    encoded = bytes(int(x, 16) for x in re.findall(r"0x([0-9a-fA-F]{2})", text))
    binary = (root / original).read_bytes()
    assert encoded == binary, f"Mismatch: {generated} vs {original}"
    print(f"PASS {original}: {len(binary)} bytes, SHA256={hashlib.sha256(binary).hexdigest()}")

jpeg = (root / "assets/test.JPG").read_bytes()
assert jpeg[:2] == b"\xff\xd8" and jpeg[-2:] == b"\xff\xd9"
b64 = base64.b64encode(jpeg)
print(f"JPEG Base64 length: {len(b64)}; first12={b64[:12]!r}; last12={b64[-12:]!r}")
assert len(b64) == 51008 and b64[:12] == b"/9j/4AAQSkZJ"
print("All asset checks passed")
