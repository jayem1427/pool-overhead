#!/usr/bin/env python3
"""Offline helpers for the files NineBall's research mode writes (nineball-research\\game-...\\).

Run with:  python -I tools\\nbresearch.py <command> ...

  disasm <prog_XXXXXXXX_code.bin> [--start N] [--count N]
      Lists the script bytecode. Instruction lengths and operand bytes come from tools\\opcodes.json,
      which was worked out from the game's interpreter (build 1.0.2.1, see docs\\game-notes.md).
      The opcodes have no names yet: each line gives the handler number, the decoded operands and
      the first instructions of the handler, which usually say what it does.

  cells <game folder> [--max-changes N] [--event NAME] [--region A|B]
      Reads every NNN_event_diff.txt and lists the heap cells that changed in few snapshots, with
      the value after each change. A cell that changes only when the turn passes, a ball goes
      down or a foul is called is a candidate for the script's own state.

  events <game folder>
      The snapshots of one game, in order, with what the plugin saw at each.

Run against a real dump (1.1.0): disasm stops at the first call/return/switch (their lengths are guesses);
see docs\\game-notes.md.
"""
import json
import os
import re
import struct
import sys

HERE = os.path.dirname(os.path.abspath(__file__))


def load_table():
    with open(os.path.join(HERE, 'opcodes.json'), 'r', encoding='utf-8') as f:
        doc = json.load(f)
    return doc, {h['i']: h for h in doc['handlers']}


def disasm(path, start, count):
    doc, handlers = load_table()
    key, mul = doc['operand_key'], doc['operand_mul']
    with open(path, 'rb') as f:
        code = f.read()
    pos, done = start, 0
    while pos + 2 <= len(code) and (count is None or done < count):
        op = struct.unpack_from('<H', code, pos)[0]
        idx = (op * 0x3315) & 0xFFFF
        h = handlers.get(idx)
        if h is None:
            print('%06X: %04X  not an opcode (handler %d): stopped. Try --start at the next function.' % (pos, op, idx))
            return
        raw = code[pos + 2:pos + 10].ljust(8, b'\0')
        dec = bytes(((raw[i] ^ key[i]) * mul) & 0xFF for i in range(8))
        length = h['len'] if h['len'] >= 0 else h['used']
        parts = []
        for off, width in h['ops']:
            if off + width > 8:
                continue
            v = int.from_bytes(dec[off:off + width], 'little')
            parts.append('%d:%s' % (off, ('0x%X' % v) if width > 1 else str(v)))
        note = ''
        if h['kind'] == 'jump' and h['ops']:
            off, width = h['ops'][0]
            rel = int.from_bytes(dec[off:off + width], 'little', signed=True)
            note = '  -> %06X (assumed: operand start + offset)' % (pos + 2 + rel)
        elif h['kind'] == 'flow':
            note = '  (call/return/switch: the length is a guess)'
        print('%06X: op%03d %-5s %-28s%s  ; %s' % (pos, idx, h['kind'], ' '.join(parts), note, ' | '.join(h['head'][:3])))
        pos += 2 + length
        done += 1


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
    if len(argv) < 3 or argv[1] not in ('disasm', 'cells', 'events'):
        print(__doc__)
        return 2
    opts = {'--start': '0', '--count': None, '--max-changes': '6', '--event': None, '--region': None}
    rest = argv[3:]
    for i in range(0, len(rest) - 1, 2):
        if rest[i] in opts:
            opts[rest[i]] = rest[i + 1]
    if argv[1] == 'disasm':
        disasm(argv[2], int(opts['--start'], 0), int(opts['--count'], 0) if opts['--count'] else None)
    elif argv[1] == 'cells':
        cells(argv[2], int(opts['--max-changes'], 0), opts['--event'], opts['--region'])
    else:
        events(argv[2])
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv))
