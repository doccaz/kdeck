#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 Kulanzi contributors
# SPDX-License-Identifier: BSD-3-Clause
"""Unpack Ulanzi Studio's Windows installer (modified NSIS: 64-bit length fields,
per-file LZMA) so it can be studied. Usage: extract_installer.py INSTALLER.exe OUTDIR
Reverse-engineering aid only; the extracted files are Ulanzi's and are never committed."""
import lzma, os, re, struct, sys

def lz(buf):
    d = lzma.LZMADecompressor(lzma.FORMAT_ALONE)
    return d.decompress(buf[:5] + b'\xff' * 8 + buf[5:])

def main(exe_path, out):
    exe = open(exe_path, 'rb').read()
    first = exe.index(b'\xef\xbe\xad\xdeNullsoftInst') - 4
    base = first + 28 + 16
    hsz = struct.unpack_from('<Q', exe, base - 8)[0] & (2**63 - 1)
    hdr = lz(exe[base:base + hsz])
    start = base + hsz
    blocks = [struct.unpack_from('<II', hdr, 4 + 8 * i) for i in range(8)]
    (eoff, ecount), (soff, _) = blocks[2], blocks[3]
    def st(o):
        b = hdr[soff + o * 2:]; i = 0
        while b[i:i + 2] != b'\0\0': i += 2
        return b[:i].decode('utf-16le', 'replace')
    cur, n = '', 0
    for i in range(ecount):               # 9 x u32 per entry in this fork
        e = struct.unpack_from('<9I', hdr, eoff + 36 * i)
        if e[0] == 11: cur = st(e[1])
        if e[0] != 20: continue
        name = st(e[2]); full = name if name.startswith('\x03') else cur + '\\' + name
        m = re.match(r'\x03(.)(.*)', full, re.S)
        rel = ('v%x' % ord(m.group(1)) + m.group(2)) if m else full
        path = os.path.join(out, rel.replace('\\', '/').replace('..', '_'))
        if os.path.exists(path): continue
        p = start + e[3]
        s = struct.unpack_from('<Q', exe, p)[0]; ln = s & (2**63 - 1)
        raw = exe[p + 8:p + 8 + ln]
        os.makedirs(os.path.dirname(path), exist_ok=True)
        open(path, 'wb').write(lz(raw) if s >> 63 else raw); n += 1
    print(n, 'files written to', out, '(v8095 = install dir, v809f = shared data dir)')

if __name__ == '__main__':
    main(*sys.argv[1:3])
