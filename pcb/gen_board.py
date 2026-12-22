#!/usr/bin/env python3
"""Générateur de la carte passerelle iMOW (remplacement du C-Modul).

La carte est décrite ici (placement, nets, pistes) puis écrite au format KiCad.
Lancement (Python fourni avec KiCad, voir pcb/README.md) :

    python3 gen_board.py [dossier des empreintes KiCad] [fichier .kicad_pcb]

Sans argument : empreintes de l'installation KiCad, sortie imow-passerelle.kicad_pcb à côté du script.

Repère : origine = coin haut-gauche du rectangle englobant, carte vue de dessus
(côté composants), décroché en haut à gauche. X vers la droite, Y vers le bas, en mm.
"""
import math
import sys

import pcbnew

import os

HERE = os.path.dirname(os.path.abspath(__file__))


def default_fpdir():
    """Empreintes livrées avec KiCad : variable d'environnement, sinon à côté du module pcbnew."""
    cands = [os.environ.get("KICAD10_FOOTPRINT_DIR"), "/usr/share/kicad/footprints"]
    d = os.path.dirname(os.path.realpath(pcbnew.__file__))
    for _ in range(5):
        d = os.path.dirname(d)
        cands.append(os.path.join(d, "share", "kicad", "footprints"))
    for c in cands:
        if c and os.path.isdir(os.path.join(c, "Resistor_SMD.pretty")):
            return c
    sys.exit("Dossier des empreintes KiCad introuvable : le donner en 1er argument.")


FPDIR = sys.argv[1] if len(sys.argv) > 1 else default_fpdir()
OUT = sys.argv[2] if len(sys.argv) > 2 else os.path.join(HERE, "imow-passerelle.kicad_pcb")

# ----------------------------------------------------------------------------
# Paramètres mécaniques (mesures de la carte d'origine)
# ----------------------------------------------------------------------------
BOARD_W, BOARD_H = 109.2, 72.0        # mesuré
NOTCH_W, NOTCH_H = 37.2, 18.0         # décroché, mesuré
HOLE_D = 3.4                          # mesuré
HOLE_X, HOLE_Y = 3.4 + HOLE_D / 2, 1.4 + HOLE_D / 2   # bord du trou à 3,4 / 1,4 mm
MOUNT_HOLES = [(HOLE_X, BOARD_H - HOLE_Y), (BOARD_W - HOLE_X, BOARD_H - HOLE_Y)]

J1_X, J1_Y = 21.7, 24.3               # centre du connecteur 20 points (estimé sur photo)
SMB_GPS = (22.5, 47.8)                # embase SMB GPS (estimé sur photo : 45,7 ; décalé de 2 mm pour dégager J2)
SMB_GSM = (42.5, 6.0)                 # embase SMB « parking » du câble GSM (libre)

GPS_C = (56.0, 57.3)                  # centre du module GPS (36 x 25 mm)
GPS_DX, GPS_DY = 30.8, 21.0           # entraxe des trous du module GPS, mesuré
GPS_L = 36.0                          # longueur du module GPS
GPS_HDR_EDGE = 1.5                    # bord des trous à 1 mm du petit côté (mesuré) + rayon d'un trou de 1 mm
GPS_HDR_DX = GPS_L / 2 - GPS_HDR_EDGE  # du centre du module à la rangée de 4 broches

OX, OY = 40.0, 40.0                   # décalage dans la page KiCad

# Règles de tracé
W_SIG, W_PWR, W_RF = 0.25, 0.8, 1.2
VIA_D, VIA_DRILL = 0.6, 0.3

F, B = pcbnew.F_Cu, pcbnew.B_Cu
MM = pcbnew.FromMM


def P(x, y):
    return pcbnew.VECTOR2I(MM(x + OX), MM(y + OY))


board = pcbnew.CreateEmptyBoard()
NETS = {}


def net(name):
    if name is None:
        return None
    if name not in NETS:
        ni = pcbnew.NETINFO_ITEM(board, name)
        board.Add(ni)
        NETS[name] = ni
    return NETS[name]


FPS = {}


def place(lib, name, ref, x, y, rot=0, value="", nets=None):
    fp = pcbnew.FootprintLoad(f"{FPDIR}/{lib}.pretty", name)
    assert fp is not None, (lib, name)
    fp.SetReference(ref)
    fp.SetValue(value)
    fp.SetPosition(P(x, y))
    fp.SetOrientationDegrees(rot)
    fp.Value().SetVisible(False)
    board.Add(fp)
    for num, n in (nets or {}).items():
        pads = [p for p in fp.Pads() if p.GetNumber() == str(num)]
        assert pads, (ref, num)
        for p in pads:
            p.SetNet(net(n))
    FPS[ref] = fp
    return fp


def pad(ref, num):
    p = [q for q in FPS[ref].Pads() if q.GetNumber() == str(num)][0]
    pos = p.GetPosition()
    return (pcbnew.ToMM(pos.x) - OX, pcbnew.ToMM(pos.y) - OY)


def expect(ref, num, x, y, tol=0.06):
    px, py = pad(ref, num)
    assert abs(px - x) < tol and abs(py - y) < tol, (ref, num, (px, py), (x, y))


TRACKS = []   # (x1, y1, x2, y2, largeur, couche, net)
VIAS = []     # (x, y, net)


def track(n, pts, layer=F, w=W_SIG):
    for (x1, y1), (x2, y2) in zip(pts, pts[1:]):
        if (x1, y1) == (x2, y2):
            continue
        t = pcbnew.PCB_TRACK(board)
        t.SetStart(P(x1, y1))
        t.SetEnd(P(x2, y2))
        t.SetWidth(MM(w))
        t.SetLayer(layer)
        t.SetNet(net(n))
        board.Add(t)
        TRACKS.append((x1, y1, x2, y2, w, layer, n))


def via(n, x, y):
    v = pcbnew.PCB_VIA(board)
    v.SetPosition(P(x, y))
    v.SetDrill(MM(VIA_DRILL))
    v.SetWidth(F, MM(VIA_D))
    v.SetLayerPair(F, B)
    v.SetNet(net(n))
    board.Add(v)
    VIAS.append((x, y, n))


def text(s, x, y, size=1.0, layer=pcbnew.F_SilkS, rot=0, bold=False):
    t = pcbnew.PCB_TEXT(board)
    t.SetText(s)
    t.SetPosition(P(x, y))
    t.SetLayer(layer)
    t.SetTextSize(pcbnew.VECTOR2I(MM(size), MM(size)))
    t.SetTextThickness(MM(size * (0.2 if bold else 0.15)))
    t.SetTextAngleDegrees(rot)
    board.Add(t)


def line(x1, y1, x2, y2, layer, w=0.12, parent=None):
    s = pcbnew.PCB_SHAPE(parent or board)
    s.SetShape(pcbnew.SHAPE_T_SEGMENT)
    s.SetStart(P(x1, y1))
    s.SetEnd(P(x2, y2))
    s.SetLayer(layer)
    s.SetWidth(MM(w))
    (parent or board).Add(s)


def rect(x1, y1, x2, y2, layer, w=0.12, parent=None):
    for a, b in (((x1, y1), (x2, y1)), ((x2, y1), (x2, y2)), ((x2, y2), (x1, y2)), ((x1, y2), (x1, y1))):
        line(*a, *b, layer, w, parent)


# ----------------------------------------------------------------------------
# Contour
# ----------------------------------------------------------------------------
OUTLINE = [(NOTCH_W, 0), (BOARD_W, 0), (BOARD_W, BOARD_H), (0, BOARD_H), (0, NOTCH_H), (NOTCH_W, NOTCH_H)]
for a, b in zip(OUTLINE, OUTLINE[1:] + OUTLINE[:1]):
    line(*a, *b, pcbnew.Edge_Cuts, 0.1)

for i, (x, y) in enumerate(MOUNT_HOLES):
    fp = place("MountingHole", "MountingHole_3.2mm_M3", f"H{i + 1}", x, y)
    for p in fp.Pads():
        p.SetSize(F, pcbnew.VECTOR2I(MM(HOLE_D), MM(HOLE_D)))
        p.SetDrillSize(pcbnew.VECTOR2I(MM(HOLE_D), MM(HOLE_D)))
    fp.Reference().SetVisible(False)

# ----------------------------------------------------------------------------
# J1 : connecteur de nappe 2x10 au pas 2,0 mm, CMS, détrompé (empreinte dédiée)
# Rangée côté détrompeur (bas) = broches impaires, broche 1 à gauche.
# ----------------------------------------------------------------------------
J1_NETS = {n: f"NAPPE_{n}" for n in range(1, 21)}
J1_NETS.update({3: "COM_RX_M", 4: "COM_TX_M", 9: "GND", 10: "GND", 15: "GND", 16: "GND",
                17: "NAPPE_3V3", 18: "NAPPE_3V3", 19: "+12V_IN", 20: "+12V_IN"})
J1_PAD_DY, J1_PAD_LEN = 2.9, 3.6


def j1_x(n):
    return J1_X - 9.0 + 2.0 * ((n - 1) // 2)


def j1_y(n):
    return J1_Y + (J1_PAD_DY if n % 2 else -J1_PAD_DY)


j1 = pcbnew.FOOTPRINT(board)
j1.SetReference("J1")
j1.SetValue("Embase 2x10 P2.0 CMS détrompée")
j1.SetPosition(P(J1_X, J1_Y))
j1.SetAttributes(pcbnew.FP_SMD)
board.Add(j1)
for n in range(1, 21):
    p = pcbnew.PAD(j1)
    p.SetNumber(str(n))
    p.SetAttribute(pcbnew.PAD_ATTRIB_SMD)
    p.SetShape(F, pcbnew.PAD_SHAPE_ROUNDRECT)
    p.SetRoundRectRadiusRatio(F, 0.2)
    p.SetSize(F, pcbnew.VECTOR2I(MM(1.0), MM(J1_PAD_LEN)))
    p.SetLayerSet(p.SMDMask())
    p.SetPosition(P(j1_x(n), j1_y(n)))
    p.SetNet(net(J1_NETS[n]))
    j1.Add(p)
FPS["J1"] = j1
j1.Reference().SetPosition(P(J1_X - 13.6, J1_Y + 6.6))
j1.Value().SetVisible(False)
rect(J1_X - 14.6, J1_Y - 5.0, J1_X + 14.6, J1_Y + 5.0, pcbnew.F_CrtYd, 0.05, j1)
rect(J1_X - 14.2, J1_Y - 2.9, J1_X + 14.2, J1_Y + 2.9, pcbnew.F_Fab, 0.1, j1)
line(J1_X - 2.0, J1_Y + 2.9, J1_X + 2.0, J1_Y + 2.9, pcbnew.F_Fab, 0.4, j1)      # détrompeur
for sx in (-1, 1):                                                              # extrémités du boîtier
    x0 = J1_X + sx * 14.2
    line(x0, J1_Y - 2.9, x0, J1_Y + 2.9, pcbnew.F_SilkS, 0.15, j1)
    line(x0, J1_Y - 2.9, x0 - sx * 3.6, J1_Y - 2.9, pcbnew.F_SilkS, 0.15, j1)
    line(x0, J1_Y + 2.9, x0 - sx * 3.6, J1_Y + 2.9, pcbnew.F_SilkS, 0.15, j1)
text("1", J1_X - 11.2, J1_Y + 4.2, 1.0, bold=True)
text("2", J1_X - 11.2, J1_Y - 4.0, 1.0)
text("19", J1_X + 11.6, J1_Y + 4.2, 1.0)
text("DETROMPEUR DE CE COTE", J1_X, J1_Y + 6.6, 0.8)
text("20", J1_X + 11.6, J1_Y - 4.0, 1.0)

# ----------------------------------------------------------------------------
# J2 : report des 20 broches au pas 2,54 mm (sondage). Non peuplé par défaut.
# ----------------------------------------------------------------------------
J2_X, J2_Y = 21.7, 37.5
place("Connector_PinHeader_2.54mm", "PinHeader_2x10_P2.54mm_Vertical_SMD", "J2", J2_X, J2_Y, 90,
      "Report nappe 2x10 P2.54 (option)", J1_NETS)


def j2_col(n):
    return J2_X - 11.43 + 2.54 * ((n - 1) // 2)


J2_TOP, J2_BOT = J2_Y - 2.525, J2_Y + 2.525      # rangée haute = paires, basse = impaires
expect("J2", 1, j2_col(1), J2_BOT)
expect("J2", 2, j2_col(1), J2_TOP)
expect("J2", 20, j2_col(20), J2_TOP)
FPS["J2"].Reference().SetPosition(P(J2_X + 14.2, J2_Y + 3.2))
text("1", j2_col(1) - 2.2, J2_BOT + 1.0, 0.8)
text("2", j2_col(1) - 2.2, J2_TOP - 1.0, 0.8)

# Bus J1 -> J2 (20 pistes, couche dessus)
Y_FAN0, Y_FAN1 = 29.9, 32.6
for n in range(1, 21):
    nm = J1_NETS[n]
    xs, xt = J1_X - 9.0 + (n - 1), J2_X - 12.7 + 1.27 * (n - 1)
    if n % 2:      # impaire : part du bas de la pastille, passe entre les pastilles hautes de J2
        pts = [(xs, j1_y(n)), (xs, Y_FAN0), (xt, Y_FAN1), (xt, J2_BOT), (j2_col(n), J2_BOT)]
    else:          # paire : descend entre deux pastilles impaires
        pts = [(xs - 1.0, j1_y(n)), (xs - 1.0, J1_Y - 0.3), (xs, J1_Y + 0.7), (xs, Y_FAN0),
               (xt, Y_FAN1), (xt, J2_TOP)]
    track(nm, pts)
# masses de la nappe : liaison 9-10 et 15-16 + vias vers le plan
for n in (9, 15):
    track("GND", [(j2_col(n) - 1.27, 33.4), (j2_col(n), 33.4)])
    via("GND", j2_col(n) - 1.27, 33.3)

# ----------------------------------------------------------------------------
# Modules
# ----------------------------------------------------------------------------
# D1 mini ESP32 : rangées intérieures (compatibles D1 mini), entraxe 22,86 mm, antenne en haut
D1_X, D1_Y1 = 87.0, 15.0
D1L, D1R = D1_X - 11.43, D1_X + 11.43
HDR = "Connector_PinHeader_2.54mm"
place(HDR, "PinHeader_1x08_P2.54mm_Vertical_SMD_Pin1Left", "J10", D1L, D1_Y1 + 8.89, 0,
      "D1 mini ESP32 : RST SVP 26 18 19 23 5 3V3",
      {2: "VSENSE", 4: "GPS_RXD", 5: "GPS_TXD", 8: "+3V3"})
place(HDR, "PinHeader_1x08_P2.54mm_Vertical_SMD_Pin1Left", "J11", D1R, D1_Y1 + 8.89, 0,
      "D1 mini ESP32 : TXD RXD 22 21 17 16 GND 5V",
      {3: "SCL", 4: "SDA", 5: "D1_TX2", 6: "D1_RX2", 7: "GND", 8: "+5V_D1"})
expect("J10", 1, D1L - 1.655, D1_Y1)
expect("J11", 8, D1R + 1.655, D1_Y1 + 17.78)


def d1y(k):
    return D1_Y1 + 2.54 * (k - 1)


# ESP32-C3 Zero : 2 x 9 broches, entraxe 15,24 mm, USB en haut. Seule la rangée gauche est câblée.
C3_X, C3_Y1 = 61.0, 4.0
C3L, C3R = C3_X - 7.62, C3_X + 7.62
place(HDR, "PinHeader_1x09_P2.54mm_Vertical_SMD_Pin1Left", "J12", C3L, C3_Y1 + 10.16, 0,
      "C3 Zero : 5V GND 3V3 GP0 GP1 GP2 GP3 GP4 GP5",
      {1: "+5V_C3", 2: "GND", 4: "C3_GP0", 5: "C3_GP1", 6: "C3_GP2", 7: "C3_GP3", 8: "C3_GP4", 9: "C3_GP5"})
place(HDR, "PinHeader_1x09_P2.54mm_Vertical_SMD_Pin1Left", "J13", C3R, C3_Y1 + 10.16, 0,
      "C3 Zero : rangée droite (maintien mécanique)")


def c3y(k):
    return C3_Y1 + 2.54 * (k - 1)


C3_PL, C3_PR = C3L - 1.655, C3L + 1.655       # pastilles impaires à gauche, paires à droite

# Module GPS : 4 entretoises CMS M3 + 4 pastilles pour fils
for i, (sx, sy) in enumerate(((-1, -1), (1, -1), (-1, 1), (1, 1))):
    fp = place("Mounting_Wuerth", "Mounting_Wuerth_WA-SMSI-M3_H2.5mm_9774025360", f"H{i + 3}",
               GPS_C[0] + sx * GPS_DX / 2, GPS_C[1] + sy * GPS_DY / 2, 0, "Entretoise CMS M3 H2,5", {1: "GND"})
    fp.Reference().SetVisible(False)
# barrette 1x4 centrée sur le petit côté droit du module ; de haut en bas : GND TX RX VCC
J7_X, J7_Y = GPS_C[0] + GPS_HDR_DX, GPS_C[1]
place(HDR, "PinHeader_1x04_P2.54mm_Vertical_SMD_Pin1Left", "J7", J7_X, J7_Y, 0, "GPS : GND TX RX 5V",
      {1: "GND", 2: "GPS_TXD", 3: "GPS_RXD", 4: "+5V"})
# I2C (magnétomètre) : JST XH 4 points CMS coudé, entrée du câble vers le bas ; 3V3 GND SCL SDA
J3_X, J3_Y = 100.0, 53.0
place("Connector_JST", "JST_XH_S4B-XH-SM4-TB_1x04-1MP_P2.50mm_Horizontal", "J3", J3_X, J3_Y, 0,
      "JST XH S4B-XH-SM4-TB : 3V3 GND SCL SDA", {1: "+3V3", 2: "GND", 3: "SCL", 4: "SDA", "MP": "GND"})
expect("J3", 1, J3_X - 3.75, J3_Y - 3.25)
J3_PY = J3_Y - 5.5        # haut des pastilles

# RF
place("Connector_Coaxial", "SMB_Jack_Vertical", "J4", *SMB_GPS, 0, "SMB antenne GPS", {1: "RF_ANT", 2: "GND"})
place("Connector_Coaxial", "SMB_Jack_Vertical", "J6", *SMB_GSM, 0, "SMB parking GSM (non relié)", {2: "GND"})
UFL_X = 32.6
place("Connector_Coaxial", "U.FL_Hirose_U.FL-R-SMT-1_Vertical", "J5", UFL_X, SMB_GPS[1], 0, "U.FL vers module GPS",
      {1: "RF_MOD", 2: "GND"})
expect("J5", 1, UFL_X - 1.525, SMB_GPS[1])

# ----------------------------------------------------------------------------
# Composants passifs et actifs.  H = horizontal (pastille 1 à gauche), V = vertical (1 en haut)
# ----------------------------------------------------------------------------
RY = SMB_GPS[1]
Y3V3 = RY + 15.0      # couloir 3V3 (dessous)
R, C6, C12 = ("Resistor_SMD", "R_0805_2012Metric"), ("Capacitor_SMD", "C_0603_1608Metric"), ("Capacitor_SMD", "C_1206_3216Metric")
PARTS = [
    # ref, (lib, empreinte), x, y, orientation, valeur, net pastille 1, net pastille 2
    ("F1", ("Fuse", "Fuse_1812_4532Metric"), 41.0, 27.2, "H", "PTC 0,75 A / 30 V", "+12V_IN", "+12V_F"),
    ("D4", ("Diode_SMD", "D_SMB"), 46.5, 30.5, "V", "TVS SMBJ15A", "+12V_F", "GND"),
    ("FB1", ("Inductor_SMD", "L_1206_3216Metric"), 51.3, 28.35, "H", "Ferrite 1206 600R 2A", "+12V_F", "+12V"),
    ("C1", ("Capacitor_SMD", "CP_Elec_6.3x7.7"), 58.5, 30.0, "H", "47 µF / 35 V", "+12V", "GND"),
    ("C2", C12, 62.6, 35.0, "H", "10 µF / 50 V X7R", "+12V", "GND"),
    ("C4", C6, 59.0, 40.9, "H", "100 nF", "BOOT", "SW"),
    ("L1", ("Inductor_SMD", "L_Bourns_SRN6045TA"), 68.5, 38.0, "H", "10 µH 3 A (SRN6045TA-100M)", "SW", "+5V"),
    ("C5", C12, 74.0, 39.0, "V", "22 µF / 16 V X7R", "+5V", "GND"),
    ("C6", C12, 76.6, 39.0, "V", "22 µF / 16 V X7R", "+5V", "GND"),
    ("R1", R, 56.3, 39.3, "V", "100 k 1 %", "FB", "+5V"),
    ("R2", R, 56.3, 35.4, "V", "13,3 k 1 %", "GND", "FB"),
    ("D2", ("Diode_SMD", "D_SOD-123"), D1R + 1.655, 37.0, "V", "B5819W", "+5V_D1", "+5V"),
    ("D3", ("Diode_SMD", "D_SOD-123"), 59.4, 4.0, "H", "B5819W", "+5V_C3", "+5V"),
    ("R3", R, 43.14, 31.0, "V", "10 k", "+12V_F", "LED1_A"),
    ("LED1", ("LED_SMD", "LED_0805_2012Metric"), 43.14, 34.4, "Vk", "LED verte (12 V)", "GND", "LED1_A"),
    ("R4", R, 85.6, 45.0, "V", "2,2 k", "+5V", "LED2_A"),
    ("LED2", ("LED_SMD", "LED_0805_2012Metric"), 85.6, 48.6, "Vk", "LED verte (5 V)", "GND", "LED2_A"),
    ("R5", R, 51.4, 31.2, "H", "100 k 1 %", "VSENSE", "+12V"),
    ("R6", R, 50.488, 34.0, "V", "10 k 1 %", "VSENSE", "GND"),
    ("C7", C6, 84.6, d1y(2), "H", "100 nF", "VSENSE", "GND"),
    ("R7", R, 103.7, d1y(6), "H", "100 R", "D1_RX2", "COM_RX_M"),
    ("R8", R, 48.1, c3y(6), "H", "470 R", "COM_TX_M", "D1_TX2"),
    ("R9", R, 58.5, c3y(4), "H", "1 k", "C3_GP0", "COM_RX_M"),
    ("R10", R, 48.1, c3y(5), "H", "1 k", "COM_TX_M", "C3_GP1"),
    ("R12", R, 41.0, c3y(7), "H", "100 k", "GND", "NAPPE_6"),
    ("R13", R, 41.0, 21.3, "H", "100 k", "GND", "NAPPE_7"),
    ("R14", R, 41.0, 23.4, "H", "100 k", "GND", "NAPPE_8"),
    ("R15", R, 48.1, c3y(7), "H", "10 k (non monté)", "NAPPE_6", "C3_GP3"),
    ("R16", R, 58.5, c3y(8), "H", "10 k (non monté)", "C3_GP4", "NAPPE_7"),
    ("R17", R, 48.1, c3y(9), "H", "10 k (non monté)", "NAPPE_8", "C3_GP5"),
    ("C8", C6, 28.5, SMB_GPS[1], "H", "0 R (ou 100 pF, voir README)", "RF_ANT", "RF_MOD"),
    ("L2", ("Inductor_SMD", "L_0603_1608Metric"), 27.725, RY + 2.4, "V", "27 nH (option polarisation)", "RF_ANT", "VBIAS"),
    ("C10", C6, 28.5, RY + 5.1, "H", "100 pF (option)", "VBIAS", "GND"),
    ("C9", C6, 28.5, RY + 6.9, "H", "100 nF (option)", "VBIAS", "GND"),
    ("R20", R, 27.725, RY + 9.5, "V", "10 R (option)", "VBIAS", "BIAS_IN"),
    ("JP5", ("Jumper", "SolderJumper-2_P1.3mm_Open_RoundedPad1.0x1.5mm"), 27.725, RY + 13.0, "V", "3V3 -> antenne", "BIAS_IN", "+3V3"),
    ("JP4", ("Jumper", "SolderJumper-2_P1.3mm_Open_RoundedPad1.0x1.5mm"), 35.5, RY + 13.0, "V", "3V3 -> nappe 17/18", "NAPPE_3V3", "+3V3"),
    ("TP1", ("TestPoint", "TestPoint_Pad_D2.0mm"), 53.0, 35.0, "H", "+12V", "+12V", None),
    ("TP2", ("TestPoint", "TestPoint_Pad_D2.0mm"), 82.0, 39.9, "H", "+5V", "+5V", None),
    ("TP3", ("TestPoint", "TestPoint_Pad_D2.0mm"), 84.5, 36.0, "H", "+3V3", "+3V3", None),
    ("TP4", ("TestPoint", "TestPoint_Pad_D2.0mm"), 84.0, 66.0, "H", "GND", "GND", None),
    ("TP5", ("TestPoint", "TestPoint_Pad_D1.5mm"), 33.0, 54.0, "H", "Nappe 17/18", "NAPPE_3V3", None),
    ("TP6", ("TestPoint", "TestPoint_Pad_D1.5mm"), 58.5, c3y(6), "H", "C3 GP2", "C3_GP2", None),
]
ROT = {"H": 0, "V": -90, "Vk": 90}
REF_HIDDEN = {"R5", "R6", "C4", "C7", "R9", "R16", "L2", "C8", "C9", "C10"}      # zones denses : voir le plan d'implantation
REF_OFF = {"R12": (-3.3, 0), "R13": (-3.3, 0), "R14": (-3.3, 0), "R8": (-3.3, 0.6), "R10": (-3.3, -0.4),
           "R15": (-3.3, -0.9), "R17": (-3.3, 1.2), "F1": (-2.2, 3.0), "C5": (0, -3.3), "C6": (2.3, 0),
           "R3": (-2.0, 0), "R20": (-2.0, 0), "R1": (-2.0, 0), "R2": (1.9, -1.0),
           "FB1": (0, -1.9), "D3": (0, -1.9), "R7": (0.6, -1.7), "C2": (2.0, -1.9)}
for ref, (lib, name), x, y, o, val, n1, n2 in PARTS:
    nets = {1: n1}
    if n2:
        nets[2] = n2
    fp = place(lib, name, ref, x, y, ROT[o], val, nets)
    rt = fp.Reference()
    rt.SetTextSize(pcbnew.VECTOR2I(MM(0.8), MM(0.8)))
    rt.SetTextThickness(MM(0.12))
    if ref.startswith("TP") or ref in REF_HIDDEN:
        rt.SetVisible(False)
    if ref in REF_OFF:
        rt.SetPosition(P(x + REF_OFF[ref][0], y + REF_OFF[ref][1]))

# U1 : abaisseur TPS54302 (SOT-23-6), tourné de 180° : GND/SW/VIN à droite
place("Package_TO_SOT_SMD", "SOT-23-6", "U1", 60.0, 38.0, 180, "TPS54302DDCR",
      {1: "GND", 2: "SW", 3: "+12V", 4: "FB", 6: "BOOT"})
FPS["U1"].Reference().SetPosition(P(63.6, 41.0))
expect("U1", 1, 61.137, 38.95)
expect("U1", 3, 61.137, 37.05)
expect("U1", 6, 58.863, 38.95)
# contrôles d'orientation
expect("D4", 1, 46.5, 28.35)
expect("D2", 1, D1R + 1.655, 35.35)
expect("D3", 1, 57.75, 4.0)
expect("LED1", 2, 43.14, 33.462)
expect("LED2", 2, 85.6, 47.662)
expect("R1", 1, 56.3, 38.388)
expect("C1", 1, 55.8, 30.0)
expect("L1", 2, 70.575, 38.0)

# ----------------------------------------------------------------------------
# Pistes : alimentation
# ----------------------------------------------------------------------------
track("+12V_IN", [(j1_x(20), j1_y(20)), (34.0, j1_y(20)), (34.0, j1_y(19))], w=W_PWR)
track("+12V_IN", [(j1_x(19), j1_y(19)), (38.862, 27.2)], w=W_PWR)
track("+12V_F", [(43.138, 27.2), (43.138, 28.35), (49.725, 28.35)], w=W_PWR)
track("+12V_F", [(43.14, 28.35), (43.14, 30.088)], w=0.4)
track("LED1_A", [(43.14, 31.912), (43.14, 33.462)])
track("+12V", [(52.875, 28.35), (55.8, 28.35), (55.8, 30.0)], w=W_PWR)
track("+12V", [(52.6, 28.35), (52.6, 31.2), (52.312, 31.2)], w=0.4)
track("+12V", [(55.8, 30.0), (55.8, 32.6), (61.125, 32.6), (61.125, 35.0)], w=W_PWR)
track("+12V", [(61.137, 35.0), (61.137, 37.05)], w=0.5)
track("+12V", [(53.0, 35.0), (53.0, 32.6), (55.8, 32.6)], w=0.4)
track("VSENSE", [(50.488, 31.2), (50.488, 33.088)], w=0.3)
track("VSENSE", [(50.488, 33.088), (51.9, 33.3)])
via("VSENSE", 51.9, 33.3)
track("VSENSE", [(51.9, 33.3), (51.9, 26.43), (70.9, 26.43)], B)
via("VSENSE", 70.9, 26.43)
track("VSENSE", [(70.9, 26.43), (80.5, 26.43), (80.5, d1y(2)), (D1L + 1.655, d1y(2))])
track("VSENSE", [(80.5, d1y(2)), (83.825, d1y(2))])
# abaisseur
track("SW", [(61.137, 38.0), (66.425, 38.0)], w=0.6)
track("SW", [(61.137, 38.0), (60.0, 38.0), (60.0, 40.9), (59.775, 40.9)])
track("BOOT", [(58.863, 38.95), (58.225, 38.95), (58.225, 40.9)])
track("FB", [(56.3, 36.312), (56.3, 38.388)])
track("FB", [(56.3, 37.05), (58.863, 37.05)])
track("GND", [(61.137, 38.95), (61.6, 38.95), (61.6, 40.3)], w=0.4)
via("GND", 61.6, 40.3)
via("GND", 62.5, 39.9)
track("GND", [(61.6, 40.3), (62.5, 39.9)], w=0.4)
via("GND", 63.9, 36.7)
via("GND", 63.0, 36.7)
track("GND", [(64.075, 35.0), (63.9, 36.7), (63.0, 36.7)], w=0.4)
via("GND", 75.3, 40.6)
track("GND", [(74.0, 40.475), (76.6, 40.475)], w=0.6)
via("GND", 47.4, 34.7)
track("GND", [(46.5, 32.65), (47.4, 34.7)], w=0.5)
Y5 = 42.2
track("+5V", [(70.575, 38.0), (70.575, Y5), (D1R + 1.655, Y5), (D1R + 1.655, 38.65)], w=W_PWR)
track("+5V", [(70.575, Y5), (56.3, Y5), (56.3, 40.212)])
track("+5V", [(70.575, 37.525), (76.6, 37.525)], w=W_PWR)
track("+5V", [(78.2, Y5), (78.2, J7_Y + 3.81), (J7_X + 1.655, J7_Y + 3.81)], w=0.5)
track("+5V", [(85.6, Y5), (85.6, 44.088)], w=0.4)
track("LED2_A", [(85.6, 45.912), (85.6, 47.662)])
track("+5V", [(82.0, 39.9), (82.0, Y5)], w=0.4)
track("+5V_D1", [(D1R + 1.655, 35.35), (D1R + 1.655, d1y(8))], w=0.6)
track("+5V", [(70.575, 38.0), (70.575, 33.5), (64.3, 33.5), (64.3, 4.0), (61.05, 4.0)], w=0.5)
track("+5V_C3", [(57.75, 4.0), (C3_PL, 4.0)], w=0.5)

# ----------------------------------------------------------------------------
# Pistes : liaisons série et signaux de la nappe
# ----------------------------------------------------------------------------
# prises sur J2 (vias entre les rangées) puis couloirs horizontaux sous J2, couche dessous
TAPS = {  # net: (x via, y via, y couloir, x remontée)
    "COM_RX_M": (j2_col(3) - 1.27, 34.7, 34.7, 43.6),
    "COM_TX_M": (j2_col(4), 37.05, 35.6, 44.3),
    "NAPPE_6": (j2_col(6), 37.05, 36.5, 45.0),
    "NAPPE_8": (j2_col(8), 37.95, 37.95, 45.7),
    "NAPPE_7": (j2_col(7) - 1.27, 39.0, 39.0, 46.4),
}
DEST_Y = {"COM_RX_M": c3y(4), "COM_TX_M": c3y(5), "NAPPE_6": c3y(7), "NAPPE_8": c3y(9), "NAPPE_7": c3y(8)}
for n, (vx, vy, ly, ux) in TAPS.items():
    via(n, vx, vy)
    if n in ("COM_TX_M", "NAPPE_6", "NAPPE_8"):          # via au bout de la pastille haute (paire)
        track(n, [(vx, J2_TOP), (vx, vy)])
    pts = [(vx, vy)]
    if vy != ly:
        pts.append((vx + (vy - ly), ly))
    pts += [(ux, ly), (ux, DEST_Y[n])]
    track(n, pts, B)

# COM_RX_M (nappe 3, TX tondeuse) -> R9 (C3 GP0) puis R7 -> D1 mini GPIO16
track("COM_RX_M", [(43.6, c3y(4)), (60.9, c3y(4)), (62.9, 9.6), (106.1, 9.6), (106.1, d1y(6))], B)
via("COM_RX_M", 60.9, c3y(4))
track("COM_RX_M", [(59.412, c3y(4)), (60.9, c3y(4))])
via("COM_RX_M", 106.1, d1y(6))
track("COM_RX_M", [(104.612, d1y(6)), (106.1, d1y(6))])
track("C3_GP0", [(C3_PR, c3y(4)), (57.588, c3y(4))])
track("D1_RX2", [(D1R + 1.655, d1y(6)), (102.788, d1y(6))])
# COM_TX_M (nappe 4, vers tondeuse) -> R10 (C3 GP1) et R8 <- D1 mini GPIO17
via("COM_TX_M", 44.3, c3y(5))
track("COM_TX_M", [(44.3, c3y(5)), (47.188, c3y(5)), (47.188, c3y(6))])
track("C3_GP1", [(49.012, c3y(5)), (C3_PL, c3y(5))])
track("D1_TX2", [(49.012, c3y(6)), (51.2, c3y(6))])
via("D1_TX2", 51.2, c3y(6))
track("D1_TX2", [(51.2, c3y(6)), (52.5, 15.4), (94.6, 15.4), (94.6, d1y(5))], B)
via("D1_TX2", 94.6, d1y(5))
track("D1_TX2", [(94.6, d1y(5)), (D1R - 1.655, d1y(5))])
# nappe 6, 7, 8 -> résistances de rappel + résistances série (non montées) vers C3
via("NAPPE_6", 45.0, c3y(7))
track("NAPPE_6", [(41.912, c3y(7)), (47.188, c3y(7))])
track("C3_GP3", [(49.012, c3y(7)), (C3_PL, c3y(7))])
via("NAPPE_8", 45.7, c3y(9))
track("NAPPE_8", [(41.912, 23.4), (42.9, c3y(9)), (47.188, c3y(9))])
track("C3_GP5", [(49.012, c3y(9)), (C3_PL, c3y(9))])
via("NAPPE_7", 46.4, c3y(8))
track("NAPPE_7", [(41.912, 21.3), (42.5, c3y(8)), (46.4, c3y(8))])
track("NAPPE_7", [(46.4, c3y(8)), (60.9, c3y(8))], B)
via("NAPPE_7", 60.9, c3y(8))
track("NAPPE_7", [(59.412, c3y(8)), (60.9, c3y(8))])
track("C3_GP4", [(C3_PR, c3y(8)), (57.588, c3y(8))])
track("C3_GP2", [(C3_PR, c3y(6)), (58.5, c3y(6))])

# GPS
track("GPS_RXD", [(D1L + 1.655, d1y(4)), (79.5, d1y(4)), (79.5, 24.0)])
via("GPS_RXD", 79.5, 24.0)
track("GPS_RXD", [(79.5, 24.0), (79.5, J7_Y + 2.9), (J7_X - 3.8, J7_Y + 2.9), (J7_X - 3.8, J7_Y + 1.27)], B)
via("GPS_RXD", J7_X - 3.8, J7_Y + 1.27)
track("GPS_RXD", [(J7_X - 3.8, J7_Y + 1.27), (J7_X - 1.655, J7_Y + 1.27)])
GVX = J7_X + 3.8
track("GPS_TXD", [(J7_X + 1.655, J7_Y - 1.27), (GVX, J7_Y - 1.27)])
via("GPS_TXD", GVX, J7_Y - 1.27)
track("GPS_TXD", [(GVX, J7_Y - 1.27), (GVX, 42.0), (71.9, 42.0), (71.9, d1y(5))], B)
via("GPS_TXD", 71.9, d1y(5))
track("GPS_TXD", [(71.9, d1y(5)), (D1L - 1.655, d1y(5))])

# 3V3 (fourni par le D1 mini) et I2C
track("+3V3", [(D1L + 1.655, d1y(8)), (84.5, d1y(8)), (84.5, 36.0)])
via("+3V3", 84.5, d1y(8))
track("+3V3", [(84.5, d1y(8)), (84.5, Y3V3), (27.725, Y3V3)], B)
track("+3V3", [(84.5, 45.8), (J3_X - 3.75, 45.8)], B)
via("+3V3", J3_X - 3.75, 45.8)
track("+3V3", [(J3_X - 3.75, 45.8), (J3_X - 3.75, J3_PY + 1.0)], w=0.4)
via("+3V3", 27.725, Y3V3)
track("+3V3", [(27.725, Y3V3), (27.725, RY + 13.65)])
via("+3V3", 35.5, Y3V3)
track("+3V3", [(35.5, Y3V3), (35.5, RY + 13.65)])
track("SCL", [(D1R - 1.655, d1y(3)), (93.5, d1y(3))])
via("SCL", 93.5, d1y(3))
track("SCL", [(93.5, d1y(3)), (93.5, 44.6), (J3_X + 1.25, 44.6)], B)
via("SCL", J3_X + 1.25, 44.6)
track("SCL", [(J3_X + 1.25, 44.6), (J3_X + 1.25, J3_PY + 1.0)])
track("SDA", [(D1R + 1.655, d1y(4)), (102.2, d1y(4))])
via("SDA", 102.2, d1y(4))
track("SDA", [(102.2, d1y(4)), (102.2, 45.8), (J3_X + 3.75, 45.8)], B)
via("SDA", J3_X + 3.75, 45.8)
track("SDA", [(J3_X + 3.75, 45.8), (J3_X + 3.75, J3_PY + 1.0)])

# nappe 17/18 (rail 3,3 V de la nappe) : point de test + cavalier vers le 3V3
track("NAPPE_3V3", [(j2_col(17) - 1.27, 33.4), (j2_col(18), 33.4)])
track("NAPPE_3V3", [(j2_col(17), J2_BOT), (j2_col(17), 42.6), (35.5, 42.6), (35.5, RY + 12.35)])
track("NAPPE_3V3", [(33.0, 54.0), (35.5, 54.0)])

# RF : SMB -> C8 -> U.FL, + polarisation optionnelle de l'antenne active
track("RF_ANT", [SMB_GPS, (27.725, SMB_GPS[1])], w=W_RF)
track("RF_MOD", [(29.275, SMB_GPS[1]), (UFL_X - 1.525, SMB_GPS[1])], w=0.9)
track("RF_ANT", [(27.725, RY), (27.725, RY + 1.613)], w=0.5)
track("VBIAS", [(27.725, RY + 3.187), (27.725, RY + 8.588)], w=0.4)
track("BIAS_IN", [(27.725, RY + 10.412), (27.725, RY + 12.35)], w=0.4)

# ----------------------------------------------------------------------------
# Plans de masse, zones interdites, vias de couture
# ----------------------------------------------------------------------------
def zone(layer, pts, netname=None, keepout=False):
    z = pcbnew.ZONE(board)
    z.SetLayer(layer)
    o = z.Outline()
    o.NewOutline()
    for x, y in pts:
        o.Append(MM(x + OX), MM(y + OY))
    if keepout:
        z.SetIsRuleArea(True)
        z.SetDoNotAllowZoneFills(True)
        z.SetDoNotAllowTracks(False)
        z.SetDoNotAllowVias(False)
        z.SetDoNotAllowPads(False)
        z.SetDoNotAllowFootprints(False)
    else:
        z.SetNet(net(netname))
        z.SetLocalClearance(MM(0.25))
        z.SetMinThickness(MM(0.25))
        z.SetPadConnection(pcbnew.ZONE_CONNECTION_THERMAL)
        z.SetThermalReliefGap(MM(0.25))
        z.SetThermalReliefSpokeWidth(MM(0.4))
        z.SetIslandRemovalMode(pcbnew.ISLAND_REMOVAL_MODE_ALWAYS)
    board.Add(z)
    return z


ANT = [(D1_X - 10.5, -1.0), (D1_X + 10.5, -1.0), (D1_X + 10.5, 8.0), (D1_X - 10.5, 8.0)]   # antenne Wi-Fi du D1 mini
E = 0.6
ZOUT = [(NOTCH_W + E, E), (BOARD_W - E, E), (BOARD_W - E, BOARD_H - E), (E, BOARD_H - E), (E, NOTCH_H + E), (NOTCH_W + E, NOTCH_H + E)]
for layer in (F, B):
    zone(layer, ZOUT, "GND")
    zone(layer, ANT, keepout=True)


def seg_dist(px, py, x1, y1, x2, y2):
    dx, dy = x2 - x1, y2 - y1
    L2 = dx * dx + dy * dy
    t = 0 if L2 == 0 else max(0, min(1, ((px - x1) * dx + (py - y1) * dy) / L2))
    return math.hypot(px - (x1 + t * dx), py - (y1 + t * dy))


def stitch_ok(x, y):
    if not (1.5 < x < BOARD_W - 1.5 and 1.5 < y < BOARD_H - 1.5):
        return False
    if x < NOTCH_W + 1.5 and y < NOTCH_H + 1.5:
        return False
    if ANT[0][0] - 1 < x < ANT[1][0] + 1 and y < ANT[2][1] + 1:
        return False
    for x1, y1, x2, y2, w, _, _ in TRACKS:
        if seg_dist(x, y, x1, y1, x2, y2) < w / 2 + 0.9:
            return False
    for vx, vy, _ in VIAS:
        if math.hypot(x - vx, y - vy) < 1.5:
            return False
    for fp in board.GetFootprints():
        for p in fp.Pads():
            bb = p.GetBoundingBox()
            bb.Inflate(MM(0.9))
            if bb.Contains(P(x, y)):
                return False
    return True


n_stitch = 0
gy = 2.5
while gy < BOARD_H:
    gx = 2.5
    while gx < BOARD_W:
        if stitch_ok(gx, gy):
            via("GND", gx, gy)
            n_stitch += 1
        gx += 4.0
    gy += 4.0

# ----------------------------------------------------------------------------
# Sérigraphie
# ----------------------------------------------------------------------------
text("iMOW passerelle v0.1", 54.0, 70.4, 1.2, bold=True)
text("remplace C-Modul UBF2642", 20.0, 66.0, 1.0)
text("ANT GPS", SMB_GPS[0] - 8.5, SMB_GPS[1], 0.9)
text("GSM", SMB_GSM[0], SMB_GSM[1] + 5.2, 0.9)
text("U.FL", UFL_X + 0.3, SMB_GPS[1] + 3.4, 0.8)
text("D1 mini ESP32", D1_X, 12.0, 1.0)
text("antenne ^", D1_X, 10.2, 0.8)
text("C3 Zero", C3_X, 8.2, 0.9)
text("USB ^", C3_X + 5.6, 1.4, 0.8)
text("MODULE GPS 36x25", GPS_C[0] - 3.0, GPS_C[1] - 2.0, 1.0)
text("4 entretoises M3 H2,5", GPS_C[0] - 3.0, GPS_C[1], 0.8)
for lbl, k in (("GND", 0), ("TX", 1), ("RX", 2), ("VCC", 3)):
    text(lbl, J7_X + 7.7, J7_Y - 3.81 + 2.54 * k, 0.8)
text("I2C  3V3 GND SCL SDA", J3_X - 0.5, J3_Y + 7.2, 0.8)
for lbl, k in zip(("RST", "SVP", "26", "18", "19", "23", "5", "3V3"), range(1, 9)):
    text(lbl, D1L + 4.8, d1y(k), 0.8)
for lbl, k in zip(("TXD", "RXD", "22", "21", "17", "16", "GND", "5V"), range(1, 9)):
    text(lbl, D1R - 6.8, d1y(k), 0.8)
text("JP5 ANT", 22.6, RY + 13.0, 0.8)

text("12V", 53.0, 36.9, 0.8)
text("5V", 82.0, 37.9, 0.8)
text("3V3", 87.3, 36.6, 0.8)
text("GND", 87.4, 66.0, 0.8)
text("N17/18", 33.0, 56.2, 0.8)
text("GP2", 61.3, c3y(6) + 1.2, 0.8)

rect(GPS_C[0] - 18, GPS_C[1] - 12.5, GPS_C[0] + 18, GPS_C[1] + 12.5, pcbnew.F_Fab, 0.1)
rect(D1_X - 15.65, 0.2, D1_X + 15.65, 41.0, pcbnew.F_Fab, 0.1)
rect(C3_X - 9.0, C3_Y1 - 1.7, C3_X + 9.0, C3_Y1 + 21.8, pcbnew.F_Fab, 0.1)

# ----------------------------------------------------------------------------
# Règles, remplissage, écriture
# ----------------------------------------------------------------------------
bds = board.GetDesignSettings()
bds.m_MinClearance = MM(0.2)
bds.m_TrackMinWidth = MM(0.2)
bds.m_ViasMinSize = MM(0.6)
bds.m_MinThroughDrill = MM(0.3)
bds.m_CopperEdgeClearance = MM(0.3)
bds.m_HoleClearance = MM(0.25)
bds.m_HoleToHoleMin = MM(0.5)
bds.m_ViasMinAnnularWidth = MM(0.13)
bds.SetBoardThickness(MM(1.6))

pcbnew.ZONE_FILLER(board).Fill(board.Zones())
pcbnew.SaveBoard(OUT, board)
# nomenclature
import csv
rows = {}
for fp in board.GetFootprints():
    ref = fp.GetReference()
    if ref.startswith("H") and not fp.GetValue().startswith("Entretoise"):
        continue
    key = (fp.GetValue(), str(fp.GetFPID().GetLibItemName()))
    rows.setdefault(key, []).append(ref)
def refkey(r):
    head = r.rstrip("0123456789")
    return (head, int(r[len(head):] or 0))
with open(os.path.join(os.path.dirname(OUT), "nomenclature.csv"), "w", newline="") as f:
    wr = csv.writer(f, delimiter=";")
    wr.writerow(["Repères", "Quantité", "Valeur", "Empreinte"])
    for (val, fpn), refs in sorted(rows.items(), key=lambda kv: refkey(sorted(kv[1], key=refkey)[0])):
        refs = sorted(refs, key=refkey)
        wr.writerow([" ".join(refs), len(refs), val, fpn])
print(f"écrit {OUT} : {len(board.GetFootprints())} empreintes, {len(TRACKS)} segments, "
      f"{len(VIAS)} vias dont {n_stitch} de couture, {len(NETS)} nets")
