#!/usr/bin/env python3
# -*- coding: utf-8 -*-
# ============================================================================
#  extract_capture.py — analyse d'une capture COM iMOW (sniffer C3)
#
#  Lit un log au format du sniffer :
#       <ms> A <hex...>      TX tondeuse (seed)
#       <ms> B <hex...>      TX module   (key, identité)
#       <ms> M <texte>       marqueur (bouton, tcp-up, GAP...)
#
#  Produit :
#   1. un résumé (nb trames par sens, trous GAP, marqueurs bouton)
#   2. la liste des handshakes seed-key détectés, avec VÉRIFICATION de
#      key == ROR(ROL(seed ^ 0xDEADBEAF, 11) - 0x13483, 7)
#   3. le découpage en segments délimités par les marqueurs bouton
#      (--split-dir pour écrire un fichier par segment)
#
#  Usage :
#       python3 tools/extract_capture.py captures/capture-tonte-....txt
#       python3 tools/extract_capture.py <log> --split-dir captures/segments
#       python3 tools/extract_capture.py <log> --hex   # dump hex des handshakes
#
#  Aucune dépendance réseau ; python3 standard.
# ============================================================================
import argparse
import os
import re
import sys

# ---- algo seed-key vérifié (cf. re/ANALYSE-SEEDKEY.md) ----
MASK = 0xFFFFFFFF


def rol32(v, n):
    n &= 31
    return ((v << n) | (v >> (32 - n))) & MASK


def ror32(v, n):
    n &= 31
    return ((v >> n) | (v << (32 - n))) & MASK


def compute_key(seed):
    v = (seed ^ 0xDEADBEAF) & MASK
    v = rol32(v, 11)
    v = (v + 0xFFFECB7D) & MASK          # == seed - 0x13483
    v = ror32(v, 7)
    return v


# ---- parsing d'une ligne ----
#  Tolère un préfixe horaire mural optionnel "[2026-12-18 14:32:01] " ajouté
#  côté PC par `ts`/awk à la réception (ignoré, on lit le <ms> A|B qui suit).
LINE_RE = re.compile(r'^\s*(?:\[[^\]]*\]\s*)?(\d+)\s+([AB M])\s*(.*)$')


def parse_hex(s):
    out = []
    for tok in s.split():
        try:
            out.append(int(tok, 16))
        except ValueError:
            return None
    return out


class Frame:
    __slots__ = ('ms', 'dir', 'raw', 'svc', 'payload')

    def __init__(self, ms, d, raw):
        self.ms = ms
        self.dir = d
        self.raw = raw
        # STX LEN ADDR ADDR2 SVC ... CHK
        self.svc = raw[4] if len(raw) >= 6 else None
        self.payload = raw[5:-1] if len(raw) >= 6 else []

    def hexs(self):
        return ' '.join('%02x' % b for b in self.raw)


def load(path):
    frames, markers = [], []
    with open(path, 'r', errors='replace') as f:
        for ln in f:
            m = LINE_RE.match(ln.rstrip('\n'))
            if not m:
                continue
            ms, d, rest = int(m.group(1)), m.group(2), m.group(3)
            if d == 'M':
                markers.append((ms, rest.strip()))
                continue
            raw = parse_hex(rest)
            if raw and len(raw) >= 6:
                frames.append(Frame(ms, d, raw))
    return frames, markers


def u32be(b):
    return (b[0] << 24) | (b[1] << 16) | (b[2] << 8) | b[3]


def find_handshakes(frames):
    """Repère les séquences RequestSeed(03 00) / Seed(83 00) / SendKey(03 01)."""
    hs = []
    cur = {}
    for fr in frames:
        p = fr.payload
        # Seed : dir A, svc 0x83, sub 0x00, + 4 octets
        if fr.svc == 0x83 and len(p) >= 5 and p[0] == 0x00:
            cur = {'seed_ms': fr.ms, 'seed': u32be(p[1:5]), 'seed_fr': fr}
        # SendKey : dir B, svc 0x03, sub 0x01, + 4 octets
        elif fr.svc == 0x03 and len(p) >= 5 and p[0] == 0x01 and 'seed' in cur:
            cur['key_ms'] = fr.ms
            cur['key'] = u32be(p[1:5])
            cur['key_fr'] = fr
            hs.append(cur)
            cur = {}
        # Accès accordé : svc 0x83, sub 0x01
        elif fr.svc == 0x83 and len(p) >= 1 and p[0] == 0x01 and hs:
            hs[-1]['granted_ms'] = fr.ms
    return hs


def main():
    ap = argparse.ArgumentParser(description="Analyse capture COM iMOW")
    ap.add_argument('log')
    ap.add_argument('--split-dir', help="écrit un fichier par segment")
    ap.add_argument('--split-on-session', action='store_true',
                    help="découpe aux handshakes seed-key (mises sous tension) "
                         "au lieu des marqueurs bouton — recommandé robot fermé")
    ap.add_argument('--hex', action='store_true',
                    help="affiche le dump hex des trames de chaque handshake")
    args = ap.parse_args()

    if not os.path.isfile(args.log):
        sys.exit("fichier introuvable : %s" % args.log)

    frames, markers = load(args.log)
    na = sum(1 for f in frames if f.dir == 'A')
    nb = sum(1 for f in frames if f.dir == 'B')
    span = (frames[-1].ms - frames[0].ms) / 1000.0 if frames else 0

    print("=== Résumé ===")
    print("  trames valides : %d  (A/tondeuse=%d, B/module=%d)" % (len(frames), na, nb))
    print("  durée couverte : %.1f s" % span)
    gaps = [m for m in markers if 'GAP' in m[1]]
    btns = [m for m in markers if 'bouton' in m[1]]
    print("  marqueurs bouton : %d" % len(btns))
    if gaps:
        print("  ⚠ TROUS (GAP) : %d" % len(gaps))
        for ms, txt in gaps:
            print("      %8d ms  %s" % (ms, txt))

    # --- handshakes ---
    hs = find_handshakes(frames)
    print("\n=== Handshakes seed-key : %d ===" % len(hs))
    ok = 0
    for i, h in enumerate(hs, 1):
        exp = compute_key(h['seed'])
        good = (exp == h['key'])
        ok += good
        print("  #%d @ %.1fs  seed=%08X  key=%08X  attendu=%08X  %s"
              % (i, h['seed_ms'] / 1000.0, h['seed'], h['key'], exp,
                 "✓ OK" if good else "✗ MISMATCH"))
        if 'granted_ms' in h:
            dt = h['granted_ms'] - h['seed_ms']
            print("        accès accordé (+%d ms)" % dt)
        if args.hex:
            print("        seed : %s" % h['seed_fr'].hexs())
            print("        key  : %s" % h['key_fr'].hexs())
    if hs:
        print("\n  Vérification algo : %d/%d conformes "
              "(key = ROR(ROL(seed^0xDEADBEAF,11) - 0x13483, 7))" % (ok, len(hs)))
        if ok != len(hs):
            print("  ⚠ au moins un mismatch — l'algo ou le parsing diffère sur cette capture")

    # --- découpage en segments ---
    if args.split_dir:
        if args.split_on_session:
            cuts = [h['seed_ms'] for h in hs]
            label = "session (handshake)"
        else:
            cuts = [ms for ms, _ in btns]
            label = "bouton"
        if not cuts:
            print("\n  (aucune frontière de type %s — rien à découper)" % label)
            print()
            return
        os.makedirs(args.split_dir, exist_ok=True)
        print("\n=== Découpage par %s ===" % label)
        bounds = [0] + cuts + [frames[-1].ms + 1 if frames else 0]
        allrows = [(f.ms, f.dir, f.hexs()) for f in frames] + \
                  [(ms, 'M', txt) for ms, txt in markers]
        allrows.sort()
        n = 0
        for a, b in zip(bounds[:-1], bounds[1:]):
            seg = [r for r in allrows if a <= r[0] < b]
            if not seg:
                continue
            n += 1
            out = os.path.join(args.split_dir, "segment-%02d.txt" % n)
            with open(out, 'w') as g:
                for ms, d, data in seg:
                    g.write("%d %s %s\n" % (ms, d, data))
            print("  segment %02d : %6d trames  -> %s" % (n, len(seg), out))

    print()


if __name__ == '__main__':
    main()
