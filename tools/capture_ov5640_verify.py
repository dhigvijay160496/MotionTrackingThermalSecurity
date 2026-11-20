#!/usr/bin/env python3
"""UART receiver v3: robust serial reads, wait for ESP32-S3 ready handshake.

Usage from MotionTrackingThermalSecurity project root:
  python tools/capture_ov5640_verify.py prepare
  # Rebuild/flash Zephyr ONLY if prepare changed camera_capture.c
  python tools/capture_ov5640_verify.py capture COM9 p19_verified

Other modes:
  python tools/capture_ov5640_verify.py decode existing_uart_log.txt p19_from_log
  python tools/capture_ov5640_verify.py selftest

Only external package needed for live UART: pyserial (pip install pyserial).
Saved PNG files are produced with Python's standard library, no Pillow required.
Incomplete images are labeled _PARTIAL and magenta marks missing UART data.
"""

from __future__ import annotations

import argparse
import hashlib
import json
import re
import struct
import sys
import time
import zlib
from datetime import datetime
from pathlib import Path

WIDTH = 320
HEIGHT = 240
FRAME_BYTES = WIDTH * HEIGHT * 2
CHUNK_BYTES = 32
CHUNKS = FRAME_BYTES // CHUNK_BYTES
BEGIN = b"FRAME_RGB565_BEGIN"
END = b"FRAME_RGB565_END"
ANSI_RE = re.compile(rb"\x1b\[[0-9;]*[A-Za-z]")
DATA_RE = re.compile(rb"RGB565\s+(\d{1,6})\s+([0-9a-fA-F]{64})(?![0-9a-fA-F])")
CHECKSUM_RE = re.compile(rb"\[Capture\]\s*Checksum:\s*0x([0-9a-fA-F]{8})")


class CaptureError(Exception):
    pass


def fname_prefix(value: str) -> Path:
    path = Path(value).expanduser()
    path.parent.mkdir(parents=True, exist_ok=True)
    return path


def prepare(args: argparse.Namespace) -> int:
    """Safely enable the pre-existing 32-byte hex export in camera_capture.c."""
    p = Path(args.source)
    if not p.is_file():
        raise CaptureError(f"Camera source not found: {p}")
    source = p.read_text(encoding="utf-8")
    marker_pos = source.find('output("FRAME_RGB565_BEGIN\\n")')
    end_pos = source.find('output("FRAME_RGB565_END\\n")')
    if marker_pos < 0 or end_pos < marker_pos:
        raise CaptureError("The expected FRAME_RGB565_BEGIN/END export block was not found; not editing source.")
    block_start = source.rfind("if (", 0, marker_pos)
    if block_start < 0 or "uart_dump_enabled" not in source[block_start:marker_pos]:
        raise CaptureError("Expected uart_dump_enabled condition not found near marker; no edit made.")
    block = source[block_start:end_pos]
    original = block

    # An earlier debugging change put 'false &&' in front of this condition.
    block = re.sub(r"if\s*\(\s*(?:false|0)\s*&&\s*(?=uart_dump_enabled)",
                   "if (", block, count=1)
    block = re.sub(r"captured_second->bytesused\s*==\s*(?:38400|153600)U",
                   f"captured_second->bytesused == {FRAME_BYTES}U", block, count=1)
    block = re.sub(r"offset\s*<\s*(?:38400|153600)U",
                   f"offset < {FRAME_BYTES}U", block, count=1)
    if f"captured_second->bytesused == {FRAME_BYTES}U" not in block or f"offset < {FRAME_BYTES}U" not in block:
        raise CaptureError("Could not verify QVGA export size/loop; no edit made.")

    # Yield from long, polling-UART output periodically to avoid starving other tasks.
    if "UART_EXPORT_YIELD" not in block:
        pattern = r"(?m)^(\s*)output\(dump_line\);\s*$"
        matches = list(re.finditer(pattern, block))
        if len(matches) != 1:
            raise CaptureError(f"Expected one output(dump_line) in export block, found {len(matches)}; no edit made.")
        # Preserve only the indentation of this line.
        match = matches[0]
        indent = match.group(1)
        old = match.group(0)
        new = (f"{indent}output(dump_line);\n"
               f"{indent}/* UART_EXPORT_YIELD: prevent a long busy UART dump from starving threads. */\n"
               f"{indent}if (((offset / 32U) % 64U) == 63U) {{\n"
               f"{indent}    k_sleep(K_MSEC(1));\n"
               f"{indent}}}")
        block = block[:match.start()] + new + block[match.end():]

    patched = source[:block_start] + block + source[end_pos:]
    if patched == source:
        print("RGB565 QVGA UART export is already enabled. No firmware edits needed.")
        return 0
    backup = p.with_name(p.name + ".before_uart_export_" + datetime.now().strftime("%Y%m%d_%H%M%S"))
    backup.write_text(source, encoding="utf-8")
    p.write_text(patched, encoding="utf-8")
    print(f"Updated: {p}")
    print(f"Backup:  {backup}")
    print("QVGA RGB565 export enabled (153,600 bytes; 4,800 lines).")
    print("REBUILD AND FLASH before capture, then close the serial monitor.")
    return 0


class Decoder:
    """Position-addressed receiver; missing/out-of-order lines never shift image rows."""
    def __init__(self):
        self.started = False
        self.finished = False
        self.frame = bytearray(FRAME_BYTES)
        self.seen = bytearray(CHUNKS)
        self.lines = 0
        self.duplicates = 0
        self.conflicts = []
        self.malformed = []
        self.out_of_range = []
        self.reported_fnv = None
        self.warnings = []

    @property
    def received_blocks(self):
        return self.seen.count(1)

    @property
    def missing_offsets(self):
        return [i * CHUNK_BYTES for i, flag in enumerate(self.seen) if not flag]

    @property
    def complete(self):
        return (self.started and self.finished and
                self.received_blocks == CHUNKS and not self.conflicts and
                not self.malformed and not self.out_of_range)

    def feed(self, line: bytes):
        stripped = ANSI_RE.sub(b'', line).strip()
        msum = CHECKSUM_RE.search(stripped)
        if msum and not self.started:
            self.reported_fnv = int(msum.group(1), 16)
        if not self.started:
            if BEGIN in stripped:
                self.started = True
                print(f'Frame marker detected. Expecting {FRAME_BYTES:,} bytes in {CHUNKS:,} lines.')
            return
        if self.finished:
            return
        if END in stripped:
            self.finished = True
            missing = self.missing_offsets
            print(f'End marker received. Blocks: {self.received_blocks:,}/{CHUNKS:,}; '
                  f'missing: {len(missing)}; malformed: {len(self.malformed)}.')
            if missing:
                print('First missing offsets:', ', '.join(map(str, missing[:20])))
            return
        match = DATA_RE.search(stripped)
        if match:
            offset = int(match.group(1))
            payload = bytes.fromhex(match.group(2).decode('ascii'))
            if offset % CHUNK_BYTES != 0 or offset < 0 or offset + CHUNK_BYTES > FRAME_BYTES:
                if len(self.out_of_range) < 30:
                    self.out_of_range.append(stripped[:120].decode('ascii', 'replace'))
                return
            block = offset // CHUNK_BYTES
            if self.seen[block]:
                self.duplicates += 1
                if self.frame[offset:offset + CHUNK_BYTES] != payload:
                    self.conflicts.append(offset)
            else:
                self.frame[offset:offset + CHUNK_BYTES] = payload
                self.seen[block] = 1
                self.lines += 1
                if self.lines % 600 == 0:
                    print(f'Received {self.lines:,}/{CHUNKS:,} unique lines ({self.lines * CHUNK_BYTES:,} bytes)')
        elif b'RGB565' in stripped:
            if len(self.malformed) < 30:
                self.malformed.append(stripped[:180].decode('ascii', 'replace'))
        elif stripped and len(self.warnings) < 12:
            self.warnings.append(stripped[:150].decode('ascii', 'replace'))


def fnv1a(data: bytes) -> int:
    h = 2166136261
    for x in data:
        h = ((h ^ x) * 16777619) & 0xFFFFFFFF
    return h


def rgba_frame(raw: bytes, order: str) -> bytes:
    out = bytearray(WIDTH * HEIGHT * 3)
    for i in range(0, len(raw), 2):
        pix = (raw[i] | (raw[i + 1] << 8)) if order == 'little' else ((raw[i] << 8) | raw[i + 1])
        o = (i // 2) * 3
        r = (pix >> 11) & 31
        g = (pix >> 5) & 63
        b = pix & 31
        out[o] = (r << 3) | (r >> 2)
        out[o + 1] = (g << 2) | (g >> 4)
        out[o + 2] = (b << 3) | (b >> 2)
    return bytes(out)


def png_chunk(code: bytes, body: bytes) -> bytes:
    return struct.pack('>I', len(body)) + code + body + struct.pack('>I', zlib.crc32(code + body) & 0xFFFFFFFF)


def save_png(path: Path, width: int, height: int, rgb: bytes):
    if len(rgb) != width * height * 3:
        raise CaptureError('Bad PNG RGB payload size')
    scanlines = b''.join(b'\0' + rgb[y * width * 3:(y + 1) * width * 3] for y in range(height))
    png = (b'\x89PNG\r\n\x1a\n' + png_chunk(b'IHDR', struct.pack('>IIBBBBB', width, height, 8, 2, 0, 0, 0))
           + png_chunk(b'IDAT', zlib.compress(scanlines, 6)) + png_chunk(b'IEND', b''))
    path.write_bytes(png)


def seam_results(rgb: bytes):
    diffs = []
    for y in range(1, HEIGHT):
        a = (y - 1) * WIDTH * 3
        b = y * WIDTH * 3
        d = sum(abs(rgb[a + x] - rgb[b + x]) for x in range(WIDTH * 3)) / (WIDTH * 3)
        diffs.append(d)
    ordinary = sorted(diffs)[len(diffs) // 2] if diffs else 0
    seams = {str(y): round(diffs[y - 1], 2) for y in range(24, HEIGHT, 24)}
    # This is a heuristic, not a frame-validity guarantee.
    unusual = [y for y in range(24, HEIGHT, 24) if diffs[y - 1] > max(25, ordinary * 3)]
    return round(ordinary, 2), seams, unusual


def write_outputs(decoder: Decoder, prefix: Path):
    """Write exact aligned bytes; if gaps exist, explicitly mark output PARTIAL."""
    if not decoder.started or not decoder.received_blocks:
        raise CaptureError('No data blocks found after FRAME_RGB565_BEGIN.')
    prefix = fname_prefix(str(prefix))
    good = decoder.complete
    suffix = '' if good else '_PARTIAL'
    raw = bytes(decoder.frame)
    raw_path = prefix.with_name(prefix.name + suffix + '.rgb565')
    raw_path.write_bytes(raw)
    fnv = fnv1a(raw) if good else None
    missing = decoder.missing_offsets
    details = {
        'status': 'FULL_FRAME_RECEIVED' if good else 'INCOMPLETE_UART_DATA_NOT_VERIFIED',
        'width': WIDTH, 'height': HEIGHT, 'format': 'RGB565',
        'frame_end_marker_received': decoder.finished,
        'expected_bytes': FRAME_BYTES,
        'received_unique_bytes': decoder.received_blocks * CHUNK_BYTES,
        'expected_blocks': CHUNKS,
        'received_blocks': decoder.received_blocks,
        'missing_blocks': len(missing),
        'missing_offsets_bytes': missing,
        'malformed_lines_first_30': decoder.malformed,
        'out_of_range_first_30': decoder.out_of_range,
        'duplicate_lines': decoder.duplicates,
        'conflicting_offsets': decoder.conflicts,
        'sha256_of_output_including_gap_placeholders': hashlib.sha256(raw).hexdigest(),
        'fnv1a32_of_full_frame': f'0x{fnv:08X}' if fnv is not None else None,
        'fnv1a32_reported': f'0x{decoder.reported_fnv:08X}' if decoder.reported_fnv is not None else None,
        'fnv_matches_reported': (fnv == decoder.reported_fnv) if fnv is not None and decoder.reported_fnv is not None else None,
        'other_uart_messages': decoder.warnings,
        'IMPORTANT': ('Complete offset coverage only proves bytes transferred over UART, not image alignment. '
                      'A partial file contains zero placeholder bytes for missing 32-byte chunks; '
                      'colored stripes in the partial PNG show missing UART data, not camera pixels. '
                      'Firmware checksum may refer to a different capture buffer.'),
    }
    for order in ('little', 'big'):
        rgb = bytearray(rgba_frame(raw, order))
        if not good:
            # Highlight missing blocks in magenta. Never present padded data as verified.
            for off in missing:
                a = (off // 2) * 3
                for k in range(CHUNK_BYTES // 2):
                    rgb[a + 3*k: a + 3*k + 3] = b'\xff\x00\xff'
        target = prefix.with_name(prefix.name + suffix + f'_{order}.png')
        save_png(target, WIDTH, HEIGHT, bytes(rgb))
        print('Saved:', target)
        if good:
            median, seams, unusual = seam_results(rgb)
            details[f'{order}_median_row_difference'] = median
            details[f'{order}_24row_boundary_differences'] = seams
            details[f'{order}_suspect_boundaries'] = unusual
    detail_path = prefix.with_name(prefix.name + suffix + '_verification.json')
    detail_path.write_text(json.dumps(details, indent=2), encoding='utf-8')
    print('Saved:', raw_path)
    print('Saved:', detail_path)
    if good:
        print(f'FULL UART FRAME: {FRAME_BYTES:,} bytes, {CHUNKS:,} unique offsets.')
        if decoder.reported_fnv is not None and fnv != decoder.reported_fnv:
            print(f'NOTE: Checksum differs (UART 0x{fnv:08X}, firmware 0x{decoder.reported_fnv:08X}); '
                  'firmware checksum may refer to another buffer. Check visual image.')
    else:
        print(f'PARTIAL UART FRAME: received {decoder.received_blocks*32:,}/{FRAME_BYTES:,} bytes. '
              f'{len(missing)} chunks missing; the MAGENTA areas in PNGs are placeholders.')
    print('Open both PNG images and check for stripes, tearing, and color accuracy.')
    return good


def decode_log(args: argparse.Namespace) -> int:
    decoder = Decoder()
    with Path(args.path).open('rb') as f:
        for line in f:
            decoder.feed(line)
            if decoder.finished:
                break
    if not decoder.started:
        raise CaptureError('No FRAME_RGB565_BEGIN marker in this log.')
    return 0 if write_outputs(decoder, fname_prefix(args.prefix)) else 2


class LineAssembler:
    """Preserve UART lines even when read() splits one across multiple chunks."""
    def __init__(self):
        self.pending = bytearray()

    def add(self, chunk: bytes):
        self.pending.extend(chunk)
        while True:
            index = self.pending.find(b'\n')
            if index < 0:
                break
            line = bytes(self.pending[:index + 1])
            del self.pending[:index + 1]
            yield line
        if len(self.pending) > 16384:
            # Non-newline bursts are logged raw; suppress a runaway buffer.
            self.pending.clear()


def ready_probe(ser, logfile, ready_timeout: float) -> bool:
    """Only start a camera command after Zephyr answered ping with PONG."""
    parser = LineAssembler()
    deadline = time.monotonic() + ready_timeout
    next_ping = 0.0
    line_count = 0
    print(f'Checking firmware readiness via ping/PONG for up to {ready_timeout:g} seconds...')
    with logfile.open('wb') as log:
        while time.monotonic() < deadline:
            now = time.monotonic()
            if now >= next_ping:
                ser.write(b'ping\r\n')
                ser.flush()
                next_ping = now + 4.0
            chunk = ser.read(2048)
            if chunk:
                log.write(chunk)
                for line in parser.add(chunk):
                    line_count += 1
                    clean = ANSI_RE.sub(b'', line).strip()
                    if clean == b'PONG' or re.search(rb'(^|[\s>])PONG\b', clean):
                        print('Firmware replied PONG: serial command interface ready.')
                        return True
    print(f'No PONG received after {line_count} UART lines. Probe saved: {logfile}')
    return False


def capture(args: argparse.Namespace) -> int:
    try:
        import serial
    except ImportError as exc:
        raise CaptureError('pyserial is missing. Install it using: python -m pip install pyserial') from exc
    prefix = fname_prefix(args.prefix)
    print(f'Opening {args.port} at {args.baud} baud; close miniterm first.')
    print('If a previous export is still running, reset the board BEFORE starting this command.')
    print('Only complete, verified-offset frames are named without _PARTIAL.')
    try:
        # Configure control lines *before* opening to avoid unintended toggles
        # on adapters that map RTS/DTR to ESP32 reset/boot pins.
        ser = serial.Serial(port=None, baudrate=args.baud, timeout=0.2,
                            write_timeout=3)
        ser.port = args.port
        ser.dtr = False
        ser.rts = False
        ser.open()
        try:
            time.sleep(args.settle)
            probe_path = prefix.with_name(prefix.name + '_probe_uart.log')
            if not ready_probe(ser, probe_path, args.ready_timeout):
                print('Capture NOT started; ESP32-S3 did not answer ping.')
                print('Possible causes: firmware still booting, previous UART dump still running,')
                print('wrong COM port, board reset, or firmware unresponsive.')
                print('Inspect/upload the probe log before trying another capture.')
                return 2

            for attempt in range(1, args.attempts + 1):
                print(f'\nCAPTURE ATTEMPT {attempt}/{args.attempts}')
                decoder = Decoder()
                assembler = LineAssembler()
                log_path = prefix.with_name(prefix.name + f'_attempt{attempt}_uart.log')
                last_lines = []
                lines = 0
                total_bytes = 0
                # Probe finished; the only unread bytes should be command prompt.
                ser.reset_input_buffer()
                with log_path.open('wb') as log:
                    ser.write(b'camcapture\r\n')
                    ser.flush()
                    deadline = time.monotonic() + args.timeout
                    last_data = time.monotonic()
                    next_status = time.monotonic() + 30
                    stop_reason = 'total capture timeout'
                    while time.monotonic() < deadline:
                        chunk = ser.read(4096)
                        if chunk:
                            last_data = time.monotonic()
                            total_bytes += len(chunk)
                            log.write(chunk)
                            for line in assembler.add(chunk):
                                lines += 1
                                preview = ANSI_RE.sub(b'', line).strip().decode('ascii', 'replace')
                                if len(preview) > 150: preview = preview[:150] + '...'
                                if len(last_lines) >= 12: last_lines.pop(0)
                                last_lines.append(preview)
                                decoder.feed(line)
                                if decoder.finished: break
                            if decoder.finished:
                                stop_reason = 'frame end marker'
                                break
                        now = time.monotonic()
                        if now >= next_status:
                            print(f'  UART progress: {total_bytes:,} bytes, '
                                  f'begin={decoder.started}, blocks={decoder.received_blocks:,}/{CHUNKS:,}, '
                                  f'end={decoder.finished}')
                            next_status = now + 30
                        if now - last_data >= args.idle_timeout:
                            stop_reason = f'no UART data for {args.idle_timeout:g} seconds'
                            break
                print('UART log:', log_path)
                print(f'Capture stopped: {stop_reason}. Received {total_bytes:,} raw UART bytes '
                      f'across {lines:,} lines.')
                if decoder.started and decoder.received_blocks:
                    partial_prefix = prefix if decoder.complete else prefix.with_name(
                        prefix.name + f'_attempt{attempt}')
                    if write_outputs(decoder, partial_prefix):
                        import shutil
                        shutil.copyfile(log_path, prefix.with_name(prefix.name + '_uart.log'))
                        print('Full UART image received. Examine both PNGs for image quality.')
                        return 0
                else:
                    print('No usable RGB565 frame blocks were received.')
                    print('Begin marker seen:', decoder.started,
                          'End marker seen:', decoder.finished)
                    print('Last received UART lines:')
                    for item in last_lines[-8:]:
                        print(' ', item)
                if not decoder.finished:
                    print('DO NOT automatically retry: the camera may still be exporting.')
                    print('Inspect/upload this log. Reset the ESP32-S3 before a new attempt.')
                    return 2
                if attempt < args.attempts:
                    print('Attempt finished with end marker but missing lines; retrying.')
                    time.sleep(2)
            print('No complete UART frame after all completed attempts.')
            return 2
        finally:
            ser.close()
    except serial.SerialException as exc:
        raise CaptureError(f'Serial I/O error: {exc}') from exc


def diagnose_log(args: argparse.Namespace) -> int:
    p = Path(args.path)
    raw = p.read_bytes()
    d = Decoder()
    for line in raw.splitlines(keepends=True):
        d.feed(line)
    print('Log:', p)
    print('Total UART bytes:', len(raw))
    print('FRAME_RGB565_BEGIN present:', BEGIN in raw)
    print('FRAME_RGB565_END present:', END in raw)
    print('Parsed RGB565 blocks:', d.received_blocks, '/', CHUNKS)
    print('First 12 nonempty log lines:')
    for line in [x for x in raw.splitlines() if x.strip()][:12]:
        print(' ', ANSI_RE.sub(b'',line)[:190].decode('ascii','replace'))
    print('Last 12 nonempty log lines:')
    for line in [x for x in raw.splitlines() if x.strip()][-12:]:
        print(' ', ANSI_RE.sub(b'',line)[:190].decode('ascii','replace'))
    return 0


def selftest(_args: argparse.Namespace) -> int:
    pixels = bytearray(FRAME_BYTES)
    for y in range(HEIGHT):
        for x in range(WIDTH):
            p = ((x * 31 // (WIDTH-1)) << 11) | ((y * 63 // (HEIGHT-1)) << 5) | (x * 31 // (WIDTH-1))
            offset = (y * WIDTH + x) * 2
            pixels[offset:offset+2] = p.to_bytes(2, 'little')
    lines = [f'RGB565 {offset:05d} '.encode() + pixels[offset:offset+32].hex().upper().encode() + b'\r\n'
             for offset in range(0, FRAME_BYTES, CHUNK_BYTES)]
    d = Decoder()
    d.feed(f'[Capture] Checksum: 0x{fnv1a(pixels):08X}\n'.encode())
    d.feed(BEGIN + b'\n')
    for line in lines:
        d.feed(line)
    d.feed(END + b'\n')
    assert d.complete and bytes(d.frame) == bytes(pixels)
    assert write_outputs(d, fname_prefix('selftest_full'))
    d2 = Decoder()
    d2.feed(BEGIN + b'\n')
    for i, line in enumerate(lines):
        if i != 192:  # offset 6144 (user's observed missing line)
            d2.feed(line)
    d2.feed(END + b'\n')
    assert not d2.complete and d2.missing_offsets == [6144]
    assert not write_outputs(d2, fname_prefix('selftest_missing6144'))
    print('SELFTEST PASSED: full frame and one missing 32-byte line at offset 6144.')
    return 0


def main():
    parser = argparse.ArgumentParser(description='OV5640 Zephyr UART capture and RGB565 verification')
    sub = parser.add_subparsers(dest='command', required=True)
    source = sub.add_parser('prepare', help='Enable 320x240 RGB565 dump in existing Zephyr camera_capture.c, after backup')
    source.add_argument('--source', default=r'modules/11_esp32s3/19_ov5640_image_email/src/camera_capture.c')
    source.set_defaults(func=prepare)
    live = sub.add_parser('capture', help='Send camcapture to ESP32-S3 and save/decode complete frame')
    live.add_argument('port', help='e.g. COM9')
    live.add_argument('prefix', nargs='?', default='p19_verified')
    live.add_argument('--baud', type=int, default=115200)
    live.add_argument('--timeout', type=int, default=300)
    live.add_argument('--settle', type=float, default=1.5)
    live.add_argument('--ready-timeout', type=float, default=40, help='Maximum wait for ping/PONG before capture')
    live.add_argument('--idle-timeout', type=float, default=60, help='Abort on long UART silence')
    live.add_argument('--attempts', type=int, default=1, help='Retry only after a completed transfer with missing lines (default: 1)')
    live.set_defaults(func=capture)
    offline = sub.add_parser('decode', help='Decode previously saved UART log')
    offline.add_argument('path')
    offline.add_argument('prefix', nargs='?', default='p19_verified')
    offline.set_defaults(func=decode_log)
    dg = sub.add_parser('diagnose', help='Diagnose an existing UART log even if no image marker was received')
    dg.add_argument('path')
    dg.set_defaults(func=diagnose_log)
    tests = sub.add_parser('selftest', help='Generate synthetic test frame and verify end-to-end decoder')
    tests.set_defaults(func=selftest)
    args = parser.parse_args()
    try:
        return args.func(args)
    except (CaptureError, OSError, ValueError) as exc:
        print('ERROR:', exc, file=sys.stderr)
        return 1


if __name__ == '__main__':
    raise SystemExit(main())
