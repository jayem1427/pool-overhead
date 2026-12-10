#!/usr/bin/env python3
"""Offline helpers for the files NineBall's research modes write (nineball-research\\...).

Run with:  python -I tools\\nbresearch.py <command> ...

  disasm <code.bin> [--start N] [--count N] [--base N]
      Lists script bytecode. Instruction lengths and operands come from tools\\opcodes.json (all 530
      handlers, read from the game's interpreter, build 1.0.2.1; see docs\\game-notes.md), native names
      from tools\\natives.json (python -I tools\\nbnatives.py builds it from the exe). Offsets are from the
      start of the file; --base adds a code offset (a window that does not start at the code start).
      An unknown opcode is reported and the listing resyncs at the next function entry.

  window <caller_NN_<native>.txt>
      The 0x400 bytes of bytecode around a trap hit (trap = 1 dump), decoded from the first start that
      lands exactly on the hit's instruction, offsets as code offsets.

  natives <code.bin>
      Every native call in a program's code: offset, the function it is in, the native.

  funcs <code.bin> [--calls-to OFFSET]
      The functions (entry instructions), with the natives and calls in each; or who calls OFFSET.

  cells <game folder> [--max-changes N] [--event NAME] [--region A|B]
      Reads every NNN_event_diff.txt (dumps = 1) and lists the heap cells that changed in few snapshots.

  events <game folder>
      The snapshots of one game, in order, with what the plugin saw at each.
"""
import json
import os
import re
import struct
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
_table = None


def load_table():
    global _table
    if _table is None:
        with open(os.path.join(HERE, 'opcodes.json'), 'r', encoding='utf-8') as f:
            doc = json.load(f)
        natives = {}
        p = os.path.join(HERE, 'natives.json')
        if os.path.exists(p):
            with open(p, 'r', encoding='utf-8') as f:
                natives = {int(k, 16): v for k, v in json.load(f)['natives'].items()}
        _table = (doc, {h['i']: h for h in doc['handlers']}, natives)
    return _table


class Ins:
    __slots__ = ('pos', 'idx', 'h', 'length', 'dec', 'text', 'target', 'native', 'call', 'end')


def decode_one(code, pos):
    """One instruction at pos, or None if the opcode is not one the interpreter knows."""
    doc, handlers, natives = load_table()
    if pos + 2 > len(code):
        return None
    op = struct.unpack_from('<H', code, pos)[0]
    idx = (op * 0x3315) & 0xFFFF
    h = handlers.get(idx)
    if h is None:
        return None
    key, mul = doc['operand_key'], doc['operand_mul']
    raw = code[pos + 2:pos + 10].ljust(8, b'\0')
    dec = bytes(((raw[i] ^ key[i]) * mul) & 0xFF for i in range(8))
    ins = Ins()
    ins.pos, ins.idx, ins.h, ins.length, ins.dec = pos, idx, h, h['len'], dec
    ins.target = ins.native = ins.call = None
    ins.end = h['kind'] in ('ret', 'jmp', 'tailcall')
    k = h['kind']
    u = lambda o, w: int.from_bytes(dec[o:o + w], 'little')
    s = lambda o, w: int.from_bytes(dec[o:o + w], 'little', signed=True)
    if k == 'native':
        ins.native = u(0, 4)
        name = natives.get(ins.native, 'rva 0x%X' % ins.native)
        ins.text = 'NATIVE %s (%d args, %d returns)' % (name, dec[4], dec[5])
    elif k in ('jmp', 'jcc'):
        w = h['len']
        ins.target = pos + 2 + s(0, w)
        ins.text = '%s -> %06X' % ('JUMP' if k == 'jmp' else 'IF', ins.target)
    elif k == 'call':
        w = 4 if h['len'] == 5 else 2
        ins.call = (dec[0], u(1, w))
        ins.text = 'CALL %s%06X' % ('' if dec[0] == 0 else 'ref%d:' % dec[0], u(1, w))
    elif k == 'ret':
        ins.text = 'RETURN' + (' %d values' % dec[0] if h['len'] == 1 else ' a value' if idx == 145 else '')
    elif k == 'switch':
        ins.text = 'SWITCH %d cases, table at data+0x%X (targets: operand start + entry)' % (u(0, 4), u(4, 4))
    elif k == 'enter':
        ins.text = 'ENTER %d args, %d locals' % (dec[0] >> 4, dec[0] & 15)
    elif k == 'vcall':
        ins.text = 'CALL through an object (%s)' % ' '.join('%d:%X' % (o, u(o, w)) for o, w in h['ops'] if o + w <= h['len'])
    elif k == 'tailcall':
        ins.text = 'TAIL CALL'
    else:
        ins.text = ' '.join('%d:%s' % (o, ('0x%X' % u(o, w)) if w > 1 else str(dec[o])) for o, w in h['ops'] if o + w <= h['len'])
    return ins


def sweep(code, start=0, stop=None):
    """Linear decode; on an unknown opcode, resync at the next byte that decodes as a function entry."""
    pos = start
    stop = len(code) if stop is None else min(stop, len(code))
    while pos + 2 <= stop:
        ins = decode_one(code, pos)
        if ins is None:
            yield ('bad', pos)
            q = pos + 1
            while q + 2 <= stop:
                n = decode_one(code, q)
                if n is not None and n.h['kind'] == 'enter':
                    break
                q += 1
            pos = q
            continue
        yield ('ins', ins)
        pos += 2 + ins.length


def fmt(ins, base=0):
    return '%06X: op%03d %-6s %s  ; %s' % (base + ins.pos, ins.idx, ins.h['kind'], ins.text, ' | '.join(ins.h['head'][:2]))


def disasm(path, start, count, base):
    with open(path, 'rb') as f:
        code = f.read()
    done = 0
    for kind, x in sweep(code, start):
        if count is not None and done >= count:
            break
        if kind == 'bad':
            print('%06X: not an opcode: resync at the next function entry' % (base + x))
        else:
            print(fmt(x, base))
        done += 1


def read_window(path):
    """(code offset of the hit, code offset of the window start, bytes) from a trap caller file."""
    txt = open(path, 'r', encoding='utf-8', errors='replace').read()
    m = re.search(r'ip (0x[0-9A-F]+) = code\+(0x[0-9A-F]+)', txt)
    if not m or 'bytecode ip - 0x200 .. ip + 0x200' not in txt:
        return None
    ip, off = int(m.group(1), 16), int(m.group(2), 16)
    part = txt.split('bytecode ip - 0x200 .. ip + 0x200')[1]
    data = bytearray()
    first = None
    for line in part.splitlines():
        mm = re.match(r'\s+([0-9A-F]{16})\s+((?:[0-9A-F]{2} ?)+)$', line)
        if not mm:
            if data:
                break
            continue
        if first is None:
            first = int(mm.group(1), 16)
        data += bytes(int(x, 16) for x in mm.group(2).split())
    return off, off - (ip - first), bytes(data)


def sync_start(data, target):
    """The first start offset whose decode lands exactly on target, or None."""
    for s in range(0, target):
        pos = s
        while pos < target:
            ins = decode_one(data, pos)
            if ins is None:
                break
            pos += 2 + ins.length
        if pos == target:
            return s
    return None


def window(path):
    got = read_window(path)
    if not got:
        print('no script position or bytecode window in', path)
        return
    off, base, data = got
    target = off - base
    s = sync_start(data, target)
    if s is None:
        print('no start before the hit decodes onto it')
        return
    print('synced from %06X; the hit is at %06X' % (base + s, off))
    for kind, x in sweep(data, s):
        if kind == 'bad':
            print('%06X: not an opcode' % (base + x))
            break
        print(('>> ' if x.pos == target else '   ') + fmt(x, base))


def functions(code):
    """[(entry offset, [instructions])] by linear sweep."""
    out = []
    cur = None
    for kind, x in sweep(code):
        if kind == 'bad':
            cur = None
            continue
        if x.h['kind'] == 'enter':
            cur = (x.pos, [])
            out.append(cur)
        if cur is not None:
            cur[1].append(x)
    return out


def natives_cmd(path):
    with open(path, 'rb') as f:
        code = f.read()
    for entry, body in functions(code):
        for x in body:
            if x.native is not None:
                print('%06X  in %06X  %s' % (x.pos, entry, x.text))


def funcs_cmd(path, calls_to):
    with open(path, 'rb') as f:
        code = f.read()
    fs = functions(code)
    if calls_to is not None:
        for entry, body in fs:
            for x in body:
                if x.call and x.call[0] == 0 and x.call[1] == calls_to:
                    print('%06X in %06X calls %06X' % (x.pos, entry, calls_to))
        return
    for entry, body in fs:
        nat = sorted({x.text.split(' (')[0][7:] for x in body if x.native is not None})
        calls = sorted({x.call[1] for x in body if x.call and x.call[0] == 0})
        print('%06X  %s  %d instructions; calls %s; natives %s' % (entry, body[0].text, len(body),
              ' '.join('%06X' % c for c in calls) or '-', ', '.join(nat) or '-'))


DIFF_LINE = re.compile(r'^([AB])\+0x([0-9A-Fa-f]+): (-?\d+) -> (-?\d+) \| (\S+) -> (\S+)')
DIFF_NAME = re.compile(r'^(\d{3})_(.+)_diff\.txt$')


def read_diffs(folder):
    out = []
    for name in sorted(os.listdir(folder)):
        m = DIFF_NAME.match(name)
        if not m:
            continue
        changes = {}
        with open(os.path.join(folder, name), 'r', encoding='utf-8', errors='replace') as f:
            header = f.readline().strip()
            for line in f:
                d = DIFF_LINE.match(line)
                if d:
                    changes[(d.group(1), int(d.group(2), 16))] = (int(d.group(3)), int(d.group(4)), d.group(6))
        out.append((int(m.group(1)), m.group(2), header, changes))
    return out


def cells(folder, max_changes, event, region):
    diffs = read_diffs(folder)
    if not diffs:
        print('no NNN_event_diff.txt files in', folder)
        return
    per_cell = {}
    for seq, name, _, changes in diffs:
        for cell, (old, new, newf) in changes.items():
            per_cell.setdefault(cell, []).append((seq, name, old, new, newf))
    rows = []
    for cell, hist in per_cell.items():
        if len(hist) > max_changes:
            continue
        if region and cell[0] != region:
            continue
        if event and not any(h[1] == event for h in hist):
            continue
        rows.append((len(hist), cell, hist))
    rows.sort(key=lambda r: (r[0], r[1]))
    print('%d snapshots with a diff; %d cells changed at least once; %d listed' % (len(diffs), len(per_cell), len(rows)))
    for n, cell, hist in rows:
        steps = ', '.join('%03d %s: %d->%d (%s)' % (seq, name, old, new, newf) for seq, name, old, new, newf in hist)
        print('%s+0x%06X  %d change(s): %s' % (cell[0], cell[1], n, steps))


def events(folder):
    with open(os.path.join(folder, 'index.txt'), 'r', encoding='utf-8', errors='replace') as f:
        for line in f:
            if line.startswith(('snapshot ', 'event ', 'pool sim', 'programs that', 'program ')) and 'pool_natives=[]' not in line:
                print(line.rstrip())


def main(argv):
    cmds = ('disasm', 'window', 'natives', 'funcs', 'cells', 'events')
    if len(argv) < 3 or argv[1] not in cmds:
        print(__doc__)
        return 2
    opts = {'--start': '0', '--count': None, '--base': '0', '--max-changes': '6', '--event': None, '--region': None,
            '--calls-to': None}
    rest = argv[3:]
    for i in range(0, len(rest) - 1, 2):
        if rest[i] in opts:
            opts[rest[i]] = rest[i + 1]
    if argv[1] == 'disasm':
        disasm(argv[2], int(opts['--start'], 0), int(opts['--count'], 0) if opts['--count'] else None, int(opts['--base'], 0))
    elif argv[1] == 'window':
        window(argv[2])
    elif argv[1] == 'natives':
        natives_cmd(argv[2])
    elif argv[1] == 'funcs':
        funcs_cmd(argv[2], int(opts['--calls-to'], 0) if opts['--calls-to'] else None)
    elif argv[1] == 'cells':
        cells(argv[2], int(opts['--max-changes'], 0), opts['--event'], opts['--region'])
    else:
        events(argv[2])
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv))
