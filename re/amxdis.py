#!/usr/bin/env python3
"""Désassembleur AMX (Pawn 4, file_version 11, cellules 32 bits) écrit pour l'analyse du C-Modul iMOW.
Usage: amxdis.py fichier.amx opcodes.txt > sortie.lst
"""
import struct, sys

amx = open(sys.argv[1], 'rb').read()
ops = {}
for line in open(sys.argv[2]):
    n, name, kind = line.split()
    ops[int(n)] = (name, kind)

H = struct.unpack_from('<iHbbhhiiiiiiiiiiii', amx, 0)
(size, magic, fver, aver, flags, defsize, cod, dat, hea, stp, cip0,
 publics, natives, libraries, pubvars, tags, nametable, overlays) = H
assert magic == 0xf1e0, hex(magic)

def cstr(off):
    e = amx.index(b'\0', off)
    return amx[off:e].decode('latin1')

def table(start, end):
    out = []
    for o in range(start, end, defsize):
        a, n = struct.unpack_from('<II', amx, o)
        out.append((a, cstr(n)))
    return out

pubs = table(publics, natives)
nats = table(natives, libraries)
pvars = table(pubvars, tags)
tagl = table(tags, nametable)
pubaddr = {a: n for a, n in pubs}

code = amx[cod:dat]
data = amx[dat:hea]

def cell(o):
    return struct.unpack_from('<i', code, o)[0]

def dstr(addr):
    """Essaie de lire une chaîne Pawn (non packée: 1 char/cellule, ou packée) à une adresse data."""
    if addr < 0 or addr + 4 > len(data):
        return None
    # non packée
    s = []
    o = addr
    while o + 4 <= len(data):
        v = struct.unpack_from('<i', data, o)[0]
        if v == 0:
            break
        if not (9 <= v < 256):
            s = None
            break
        s.append(chr(v)); o += 4
        if len(s) > 200:
            break
    if s and len(s) >= 2:
        return ''.join(s)
    # packée (big-endian dans la cellule)
    s = []
    o = addr
    ok = True
    while o + 4 <= len(data) and len(s) < 200:
        v = struct.unpack_from('<I', data, o)[0]
        bs = v.to_bytes(4, 'big')
        stop = False
        for b in bs:
            if b == 0:
                stop = True; break
            if not (9 <= b < 127):
                ok = False; stop = True; break
            s.append(chr(b))
        if stop:
            break
        o += 4
    if ok and len(s) >= 4:
        return '!' + ''.join(s)
    return None

# Passe 1: découpage + labels
insns = []
labels = {}
pc = 0
while pc < len(code):
    opc = cell(pc)
    op = opc & 0xffff
    if op not in ops:
        insns.append((pc, 'db', [opc], 1)); pc += 4; continue
    name, kind = ops[op]
    p = []
    if kind == 'parm0' or kind == 'do_proc':
        n = 1
    elif kind == 'parm1':
        n = 2; p = [cell(pc + 4)]
    elif kind == 'parm2':
        n = 3; p = [cell(pc + 4), cell(pc + 8)]
    elif kind in ('do_jump', 'do_call', 'do_switch'):
        n = 2; p = [pc + cell(pc + 4)]
        labels.setdefault(p[0], None)
    elif kind == 'parm1_p':
        n = 1; p = [opc >> 16]
    elif kind == 'parmx':
        cnt = cell(pc + 4); p = [cell(pc + 8 + 4 * i) for i in range(cnt)]; n = cnt + 2
    elif kind == 'parmx_p':
        cnt = (opc >> 16) & 0xffff; p = [cell(pc + 4 + 4 * i) for i in range(cnt)]; n = cnt + 1
    elif kind == 'casetbl':
        num = cell(pc + 4) + 1
        dflt = cell(pc + 8) + pc + 8
        cases = [(cell(pc + 4 + 8 * i), cell(pc + 8 + 8 * i) + pc + 8 + 8 * i) for i in range(1, num)]
        p = [dflt, cases]; n = 2 * num + 1
        labels.setdefault(dflt, None)
        for _, a in cases:
            labels.setdefault(a, None)
    elif kind == 'casetbl_ovl':
        num = cell(pc + 4) + 1; n = 2 * num + 1; p = []
    else:
        raise SystemExit('kind inconnu ' + kind)
    insns.append((pc, name, p, n))
    pc += 4 * n

# nommer les fonctions: proc
funcs = {}
for pc, name, p, n in insns:
    if name == 'proc':
        funcs[pc] = pubaddr.get(pc, 'sub_%05x' % pc)

out = sys.stdout
print('; AMX size=%#x flags=%#x cod=%#x dat=%#x hea=%#x stp=%#x cip(main)=%#x' % (size, flags, cod, dat, hea, stp, cip0), file=out)
print('; %d publics, %d natives, %d pubvars, %d tags' % (len(pubs), len(nats), len(pvars), len(tagl)), file=out)
print(';--- natives', file=out)
for i, (a, n) in enumerate(nats):
    print(';  N%-3d %s' % (i, n), file=out)
print(';--- publics', file=out)
for a, n in sorted(pubs):
    print(';  %05x %s' % (a, n), file=out)
print(';--- pubvars', file=out)
for a, n in pvars:
    print(';  data[%05x] %s' % (a, n), file=out)
print(';--- tags', file=out)
for a, n in tagl:
    print(';  %#x %s' % (a, n), file=out)

ADDR_OPS = {'pushr.p.c','pushr.c','push.p.adr','pushm.p.c','const.p.pri','const.p.alt','const.pri', 'const.alt', 'push.c', 'pushr.c', 'const.p.pri', 'const.p.alt', 'push.p.c', 'push.adr',
            'addr.pri', 'addr.alt', 'load.pri', 'load.alt', 'stor', 'push', 'pushm.c', 'pushm.p.c', 'const'}
for pc, name, p, n in insns:
    if pc in funcs:
        print('\n;================ %s ================' % funcs[pc], file=out)
    if pc in labels:
        print('L_%05x:' % pc, file=out)
    cmt = ''
    if name in ('do_jump',):
        pass
    if name == 'sysreq.n':
        cmt = '%s  (%d args)' % (nats[p[0]][1] if p[0] < len(nats) else '?', p[1] // 4)
        ps = '%d, %d' % tuple(p)
    elif name in ('call',):
        ps = '%05x' % p[0]; cmt = funcs.get(p[0], '')
    elif name in ('jump', 'jzer', 'jnz', 'jeq', 'jneq', 'jsless', 'jsleq', 'jsgrtr', 'jsgeq', 'switch'):
        ps = 'L_%05x' % p[0]
    elif name == 'casetbl':
        ps = 'default L_%05x; ' % p[0] + ', '.join('%d:L_%05x' % c for c in p[1])
    else:
        ps = ', '.join(('%#x' % (v & 0xffffffff)) if abs(v) > 9 else str(v) for v in p)
        if name in ADDR_OPS or name.startswith('pushm'):
            ss = []
            for v in p:
                s = dstr(v) if v > 0 and v % 4 == 0 and (name not in ('load.pri', 'load.alt', 'stor', 'push')) else None
                if s:
                    ss.append(repr(s))
            if ss:
                cmt = ' '.join(ss)
    print('  %05x  %-12s %s%s' % (pc, name, ps, ('\t; ' + cmt) if cmt else ''), file=out)
