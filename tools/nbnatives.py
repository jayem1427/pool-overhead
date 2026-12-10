#!/usr/bin/env python3
"""Builds tools\\natives.json: native handler RVA -> name, for the script disassembler (build 1.0.2.1).

Run with:  python -I tools\\nbnatives.py <game_scarlett_master.exe> <vise-sdk\\include\\vise_natives.hpp>

The script interpreter calls a native through a 6-byte instruction (handler 139) whose operand is the
handler's RVA, not the native's hash (docs\\game-notes.md). Every native handler of this build starts with
`cmp dword ptr [rcx+10h],0 / js <error>`, and the error path stores the native's own 64-bit hash into the
call context: `mov rcx, imm64` (48 B9 <hash>) then `mov [rax], rcx` (48 89 08). So the hash is in the
handler. This tool finds every such store, takes the function that contains it from the exception table
(.pdata, following chained unwind entries to the primary one), and names it from VISE's native list.
Nothing is run; the exe is only read.
"""
import bisect
import json
import os
import re
import struct
import sys

HERE = os.path.dirname(os.path.abspath(__file__))


def sections(pe):
    peo = struct.unpack_from('<I', pe, 0x3C)[0]
    nsec = struct.unpack_from('<H', pe, peo + 6)[0]
    optsz = struct.unpack_from('<H', pe, peo + 20)[0]
    opt = peo + 24
    stamp = struct.unpack_from('<I', pe, peo + 8)[0]
    size = struct.unpack_from('<I', pe, opt + 56)[0]
    exc_rva, exc_size = struct.unpack_from('<II', pe, opt + 112 + 3 * 8)
    out = []
    s = opt + optsz
    for i in range(nsec):
        name = pe[s:s + 8].rstrip(b'\0').decode('ascii', 'replace')
        vsize, va, rsize, rptr = struct.unpack_from('<IIII', pe, s + 8)
        out.append((name, va, vsize, rptr, rsize))
        s += 40
    return stamp, size, exc_rva, exc_size, out


def rva_to_off(secs, rva):
    for name, va, vsize, rptr, rsize in secs:
        if va <= rva < va + max(vsize, rsize):
            return rptr + (rva - va)
    return None


def main(argv):
    if len(argv) < 3:
        print(__doc__)
        return 2
    with open(argv[1], 'rb') as f:
        pe = f.read()
    stamp, size, exc_rva, exc_size, secs = sections(pe)
    print('image time stamp 0x%08X size 0x%X' % (stamp, size))
    names = {}
    with open(argv[2], 'r', encoding='utf-8', errors='replace') as f:
        ns = None
        for line in f:
            m = re.match(r'\s*namespace (\w+) \{', line)
            if m:
                ns = m.group(1)
                continue
            m = re.search(r'std::uint64_t (\w+) = 0x([0-9A-Fa-f]+)ULL', line)
            if m:
                names[int(m.group(2), 16)] = '%s::%s' % (ns, m.group(1))
    # .pdata: begin, end, unwind (RVAs); chained entries point at their primary
    off = rva_to_off(secs, exc_rva)
    funcs = []
    for i in range(exc_size // 12):
        b, e, u = struct.unpack_from('<III', pe, off + i * 12)
        funcs.append((b, e, u))
    funcs.sort()
    begins = [f[0] for f in funcs]

    def primary(rva):
        i = bisect.bisect_right(begins, rva) - 1
        if i < 0 or not (funcs[i][0] <= rva < funcs[i][1]):
            return None
        b, e, u = funcs[i]
        for _ in range(8):
            uo = rva_to_off(secs, u & ~1)
            if uo is None:
                break
            flags = pe[uo] >> 3
            if not flags & 4:  # UNW_FLAG_CHAININFO
                break
            count = pe[uo + 2]
            co = uo + 4 + ((count + 1) & ~1) * 2
            b, e, u = struct.unpack_from('<III', pe, co)
        return b

    text = [s for s in secs if s[0] == '.text'][0]
    _, tva, tvsize, tptr, trsize = text
    blob = pe[tptr:tptr + trsize]
    out = {}
    pat = re.compile(rb'\x48\xB9(.{8})\x48\x89\x08', re.S)
    unnamed = 0
    for m in pat.finditer(blob):
        h = struct.unpack('<Q', m.group(1))[0]
        rva = tva + m.start()
        fn = primary(rva)
        if fn is None:
            continue
        nm = names.get(h)
        if nm is None:
            unnamed += 1
            nm = '0x%016X' % h
        out.setdefault('0x%X' % fn, nm)
    doc = {'build': '1.0.2.1', 'image_time_stamp': '0x%08X' % stamp, 'image_size': '0x%X' % size,
           'how': 'handler RVA (the operand of the native-call instruction) -> the name of the hash the handler stores on its error path',
           'natives': dict(sorted(out.items(), key=lambda kv: int(kv[0], 16)))}
    path = os.path.join(HERE, 'natives.json')
    with open(path, 'w', encoding='utf-8') as f:
        json.dump(doc, f, indent=0)
    print('%d handlers named (%d hashes not in VISE\'s list) -> %s' % (len(out), unnamed, path))
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv))
