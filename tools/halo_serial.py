"""halo_serial.py — talk to a Halo board over USB serial without resetting it (DTR=1, RTS=0): send commands, print its
log, take a screenshot. (pyserial: the studio's .venv has it.)

  .venv/bin/python tools/halo_serial.py PORT [--wait S] [--cmd "dbg"]... [--listen S] [--shot out.png]

Commands are sent in order, the log is printed; --shot asks for "shot" and writes the frame (RGB565, low byte first)
as a PNG (no Pillow needed).
"""
import argparse
import struct
import sys
import time
import zlib

import serial


def png(path, w, h, rgb):
    raw = b"".join(b"\x00" + rgb[y * w * 3:(y + 1) * w * 3] for y in range(h))

    def chunk(t, d):
        return struct.pack(">I", len(d)) + t + d + struct.pack(">I", zlib.crc32(t + d) & 0xFFFFFFFF)

    with open(path, "wb") as f:
        f.write(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 2, 0, 0, 0)) +
                chunk(b"IDAT", zlib.compress(raw, 6)) + chunk(b"IEND", b""))


def read_for(s, secs):
    out, end = b"", time.time() + secs
    while time.time() < end:
        out += s.read(4096)
    return out


def shot(s, path):
    s.reset_input_buffer()
    s.write(b"shot\n")
    buf, end = b"", time.time() + 8
    while b"SHOT " not in buf and time.time() < end:
        buf += s.read(4096)
    i = buf.find(b"SHOT ")
    j = buf.find(b"\n", i)
    while j < 0 and time.time() < end:
        buf += s.read(4096)
        j = buf.find(b"\n", i)
    w, h = map(int, buf[i + 5:j].split())
    need = w * h * 2
    data = buf[j + 1:]
    while len(data) < need + 32 and time.time() < end + 20:
        data += s.read(65536)
    px, tail = data[:need], data[need:]
    rgb = bytearray(w * h * 3)
    total = 0
    for k in range(w * h):
        v = px[2 * k] | px[2 * k + 1] << 8  # (shot sends RGB565 as the board's memory holds it: low byte first)
        total += v
        r, g, b = v >> 11, (v >> 5) & 63, v & 31
        rgb[3 * k], rgb[3 * k + 1], rgb[3 * k + 2] = r << 3 | r >> 2, g << 2 | g >> 4, b << 3 | b >> 2
    png(path, w, h, bytes(rgb))
    ok = f"SHOT END {total & 0xFFFFFFFF}".encode() in tail
    print(f"shot: {w}x{h} -> {path} ({'checksum ok' if ok else 'checksum NOT confirmed'})")


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("port")
    ap.add_argument("--wait", type=float, default=0.5)
    ap.add_argument("--cmd", action="append", default=[])
    ap.add_argument("--listen", type=float, default=1.5)
    ap.add_argument("--shot")
    a = ap.parse_args()
    s = serial.Serial()
    s.port, s.baudrate, s.timeout = a.port, 115200, 0.1
    s.dtr, s.rts = True, False
    s.open()
    sys.stdout.write(read_for(s, a.wait).decode(errors="replace"))
    for c in a.cmd:
        s.write(c.encode() + b"\n")
        sys.stdout.write(read_for(s, a.listen).decode(errors="replace"))
    if a.shot:
        shot(s, a.shot)
    s.close()


if __name__ == "__main__":
    main()
