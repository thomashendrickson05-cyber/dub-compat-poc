#!/usr/bin/env python3
# SPDX-License-Identifier: AGPL-3.0-only
"""Recompute the expected bits of tests/unit/test_decimal_number.cpp's edge-case table.

Each row is {"token", status, 0xBITS}. Python's float() rounds correctly (round half to
even), so it is an implementation independent of both C++ readers. Expected status: 1 (out
of range) when the token overflows to infinity or a token with a non-zero digit rounds to
zero; otherwise 0. Usage: python3 -I tools/scripts/check_decimal_table.py [test file]
"""
import math, re, struct, sys

path = sys.argv[1] if len(sys.argv) > 1 else "tests/unit/test_decimal_number.cpp"
rows = re.findall(r'\{"([^"]*)",\s*([01]),\s*0x([0-9a-fA-F]{16})ull\}', open(path).read())
bad = 0
for token, status, hexbits in rows:
    v = float(token)
    nonzero_digit = any(c in "123456789" for c in re.split(r"[eE]", token)[0])
    want_status = 1 if math.isinf(v) or (v == 0.0 and nonzero_digit) else 0
    bits = struct.unpack("<Q", struct.pack("<d", v))[0]
    ok = want_status == int(status) and (want_status == 1 or bits == int(hexbits, 16))
    if not ok:
        bad += 1
        print(f"MISMATCH {token!r}: table status {status} bits 0x{hexbits}, "
              f"Python status {want_status} bits 0x{bits:016x}")
print(f"{len(rows)} rows checked, {bad} mismatches")
sys.exit(1 if bad or not rows else 0)
