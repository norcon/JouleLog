#!/usr/bin/env python3
"""Converts JouleLog logs (.JLG) to candump format (SavvyCAN, python-can) and a CSV file."""
import struct
import sys
from pathlib import Path

MAGIC = b"JOULOG1\n"
REC = struct.Struct("<IIBB8s")


def records(path):
    data = Path(path).read_bytes()
    if data[:8] != MAGIC:
        raise ValueError(f"{path}: not a JouleLog log")
    # a truncated last record (power loss) is ignored
    # the 32 bit time wraps after 119 hours; records may be slightly out of order
    wraps = 0
    last = None
    for off in range(8, len(data) - REC.size + 1, REC.size):
        t, *rest = REC.unpack_from(data, off)
        if last is not None and last - t > 1 << 31:
            wraps += 1
        elif last is not None and t - last > 1 << 31:  # a late record from before the wrap
            yield (t + ((wraps - 1) << 32), *rest)
            continue
        last = t
        yield (t + (wraps << 32), *rest)


def convert(path):
    recs = list(records(path))
    # unix time from the first GPS time stamp, otherwise seconds since boot
    base = 0.0
    for t, _, kind, _, data in recs:
        if kind == 1:
            sec, ms = struct.unpack_from("<IH", data)
            base = sec + ms / 1000 - t / 10000
            break
    can_out = Path(path).with_suffix(".log")
    csv_out = Path(path).with_suffix(".csv")
    with can_out.open("x") as can, csv_out.open("x") as csv:
        csv.write("time,type,value1,value2,value3\n")
        for t, can_id, kind, length, data in recs:
            ts = base + t / 10000
            if kind == 0:
                ident = f"{can_id & 0x1FFFFFFF:08X}" if can_id >> 31 else f"{can_id:03X}"
                body = "R" if can_id & (1 << 30) else data[:length].hex().upper()
                can.write(f"({ts:.6f}) can0 {ident}#{body}\n")
            elif kind == 2:
                lat, lon = struct.unpack_from("<ii", data)
                csv.write(f"{ts:.3f},position,{lat / 1e7:.7f},{lon / 1e7:.7f},\n")
            elif kind == 3:
                speed, sats, fix = struct.unpack_from("<HBB", data)
                csv.write(f"{ts:.3f},speed_kmh_sats_fix,{speed / 100:.2f},{sats},{fix}\n")
            elif kind == 4:
                x, y, z = (v * 0.000061 for v in struct.unpack_from("<hhh", data))
                csv.write(f"{ts:.3f},acceleration_g,{x:.3f},{y:.3f},{z:.3f}\n")
            elif kind == 5:
                a, b = struct.unpack_from("<II", data)
                csv.write(f"{ts:.3f},lost_driver_buffer,{a},{b},\n")
    return can_out, csv_out


if __name__ == "__main__":
    if len(sys.argv) < 2:
        sys.exit("usage: jlg2log.py FILE.JLG ...")
    for name in sys.argv[1:]:
        print(*convert(name))
