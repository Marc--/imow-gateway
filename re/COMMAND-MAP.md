# Carte commande → index COM (extraction statique)

Chaque fonction du firmware et les lignes de table qu'elle lit/écrit/déclenche.
`WRITE`=pose une valeur, `TRIG`=déclenche l'envoi (service action), `READ`=télémétrie.
idx16/rég = index 16 bits et région réels sur le fil COM. Voir `PARAM-TABLE.md`.

> Extraction automatique (heuristique 2 push.p.c avant l'appel) — à recouper au sniff pour les cas calculés.

### sub_0a2dc  — _recording in %ds\r\n_
- TRIG  ligne 0x7E  →  idx16=0x8200  rég=0x28  (taille 4)
- TRIG  ligne 0x7F  →  idx16=0x4043  rég=0x28  (taille 4)
- TRIG  ligne 0x80  →  idx16=0x4044  rég=0x28  (taille 4)
- TRIG  ligne 0x81  →  idx16=0x4045  rég=0x28  (taille 4)
- TRIG  ligne 0x82  →  idx16=0x4046  rég=0x28  (taille 4)
- TRIG  ligne 0x83  →  idx16=0x4047  rég=0x28  (taille 4)
- TRIG  ligne 0x84  →  idx16=0x4048  rég=0x28  (taille 4)
- TRIG  ligne 0x85  →  idx16=0x4049  rég=0x28  (taille 4)
- TRIG  ligne 0x86  →  idx16=0x404A  rég=0x28  (taille 4)
- TRIG  ligne 0x87  →  idx16=0x404B  rég=0x28  (taille 4)
- TRIG  ligne 0x88  →  idx16=0x8201  rég=0x28  (taille 4)
- TRIG  ligne 0x89  →  idx16=0x8400  rég=0x28  (taille 4)
- TRIG  ligne 0xA7  →  idx16=0x8401  rég=0x28  (taille 4)
- READ  ligne 0x3C  →  idx16=0x3010  rég=0x28  (taille 8)
- TRIG  ligne 0x8D  →  idx16=0x3010  rég=0x28  (taille 4)
- TRIG  ligne 0x8E  →  idx16=0x3012  rég=0x28  (taille 4)
- TRIG  ligne 0x8F  →  idx16=0x6210  rég=0x28  (taille 4)
- TRIG  ligne 0x90  →  idx16=0x6211  rég=0x28  (taille 4)
- TRIG  ligne 0x91  →  idx16=0x6212  rég=0x28  (taille 4)
- TRIG  ligne 0x92  →  idx16=0x6213  rég=0x28  (taille 4)

### sub_09064  — _COM: %d/%d/%d, NAV: %d/%d/%d\r\n_
- TRIG  ligne 0xBC  →  idx16=0x6104  rég=0x20  (taille 4)
- TRIG  ligne 0xB9  →  idx16=0x6101  rég=0x20  (taille 4)
- TRIG  ligne 0xBA  →  idx16=0x6102  rég=0x20  (taille 4)
- TRIG  ligne 0xBE  →  idx16=0x6106  rég=0x20  (taille 4)
- TRIG  ligne 0xB8  →  idx16=0x6100  rég=0x20  (taille 4)
- TRIG  ligne 0xBB  →  idx16=0x6103  rég=0x20  (taille 4)
- TRIG  ligne 0xBD  →  idx16=0x6105  rég=0x20  (taille 4)
- READ  ligne 0x14  →  idx16=0x0198  rég=0x20  (taille 8)

### sub_0a070
- TRIG  ligne 0xA2  →  idx16=0x6221  rég=0x28  (taille 4)
- TRIG  ligne 0xA3  →  idx16=0x6220  rég=0x28  (taille 4)
- TRIG  ligne 0xA4  →  idx16=0x6223  rég=0x28  (taille 4)
- TRIG  ligne 0xA5  →  idx16=0x6225  rég=0x28  (taille 4)
- TRIG  ligne 0xA6  →  idx16=0x6222  rég=0x28  (taille 4)

### sub_09d64  — _atistic: %d/%d, COM: %d/%d/%d, NAV: %d/%d/%d\r\n_
- READ  ligne 0x03  →  idx16=0xF801  rég=0x20  (taille 8)
- WRITE ligne 0xC4  →  idx16=0x0001  rég=0x51  (taille 8)
- TRIG  ligne 0xC4  →  idx16=0x0001  rég=0x51  (taille 4)

### sub_0a920
- TRIG  ligne 0x8A  →  idx16=0x4010  rég=0x28  (taille 4)
- TRIG  ligne 0x8B  →  idx16=0x4011  rég=0x28  (taille 4)
- TRIG  ligne 0x8C  →  idx16=0x4012  rég=0x28  (taille 4)

### sub_09d28  — _[Evt_GoHome]\r\n_
- TRIG  ligne 0xC5  →  idx16=0x0002  rég=0x51  (taille 4)
- TRIG  ligne 0xC6  →  idx16=0x0003  rég=0x51  (taille 4)

### sub_09f58  — _atistic recording in %ds\r\n_
- TRIG  ligne 0x78  →  idx16=0x4008  rég=0x28  (taille 4)

### sub_0acf4
- TRIG  ligne 0xA1  →  idx16=0x4018  rég=0x28  (taille 4)
- TRIG  ligne 0xA0  →  idx16=0x4019  rég=0x28  (taille 4)

### sub_15688
- WRITE ligne 0xC0  →  idx16=0x6031  rég=0x20  (taille 8)
- TRIG  ligne 0xC0  →  idx16=0x6031  rég=0x20  (taille 4)

### sub_156b8  — _Init_TimerEvents_
- WRITE ligne 0xC0  →  idx16=0x6031  rég=0x20  (taille 8)
- TRIG  ligne 0xC0  →  idx16=0x6031  rég=0x20  (taille 4)

### sub_15ee0  — _RLFM_Finished_
- TRIG2 ligne 0xCC  →  idx16=0x0000  rég=0x38  (taille 4)
- TRIG2 ligne 0xCB  →  idx16=0x0007  rég=0x30  (taille 4)

### sub_0a164  — _[Evt_AutoDisableGoHome] %d\r\n_
- TRIG  ligne 0x7C  →  idx16=0x6021  rég=0x20  (taille 4)

### sub_0a2a8
- TRIG  ligne 0x7D  →  idx16=0x6400  rég=0x20  (taille 4)

### sub_0a638
- TRIG  ligne 0x93  →  idx16=0x3201  rég=0x28  (taille 4)

### sub_0a66c
- TRIG  ligne 0x94  →  idx16=0x0830  rég=0x20  (taille 4)

### sub_0a6a0
- TRIG  ligne 0x95  →  idx16=0x5001  rég=0x28  (taille 4)

### sub_0a6d4
- TRIG  ligne 0x96  →  idx16=0x3100  rég=0x28  (taille 4)

### sub_0a708
- TRIG  ligne 0x97  →  idx16=0x2020  rég=0x28  (taille 4)

### sub_0a73c
- TRIG  ligne 0x98  →  idx16=0x2005  rég=0x28  (taille 4)

### sub_0a780
- TRIG  ligne 0x99  →  idx16=0x0280  rég=0x28  (taille 4)

### sub_0a7b4
- TRIG  ligne 0x9A  →  idx16=0x3240  rég=0x28  (taille 4)

### sub_0a7e8
- READ  ligne 0x1A  →  idx16=0x3001  rég=0x28  (taille 8)
- TRIG  ligne 0x9B  →  idx16=0x3001  rég=0x28  (taille 4)

### sub_0a884
- TRIG  ligne 0x9C  →  idx16=0x5000  rég=0x28  (taille 4)

### sub_0a8b8
- TRIG  ligne 0x9D  →  idx16=0x6200  rég=0x28  (taille 4)

### sub_0a8ec
- TRIG  ligne 0x9E  →  idx16=0x6023  rég=0x20  (taille 4)

### sub_0acc0
- TRIG  ligne 0x9F  →  idx16=0x3000  rég=0x28  (taille 4)

### sub_0ad7c
- TRIG  ligne 0xA8  →  idx16=0x400B  rég=0x28  (taille 4)

### sub_0adb0
- TRIG  ligne 0xA9  →  idx16=0x4100  rég=0x28  (taille 4)

### sub_0ade4
- TRIG  ligne 0xAA  →  idx16=0x4102  rég=0x28  (taille 4)

### sub_1697c
- TRIG2 ligne 0xCE  →  idx16=0x000D  rég=0x40  (taille 4)

### sub_16a8c
- TRIG2 ligne 0xCD  →  idx16=0x0000  rég=0x42  (taille 4)

### sub_16b8c
- TRIG2 ligne 0xCF  →  idx16=0x000D  rég=0x41  (taille 4)

### sub_011dc  — _[DFLT] NSR Version=%d.%03d, 0x%04X\r\n_
- READ  ligne 0x55  →  idx16=0xFF80  rég=0x20  (taille 8)

### sub_031d0
- READ  ligne 0x00  →  idx16=0x6020  rég=0x20  (taille 8)

### sub_06a4c  — _[CFG 4] ReqWeekTime changed from %d to %d\r\n_
- READ  ligne 0x5B  →  idx16=0x0811  rég=0x20  (taille 8)

### sub_07180  — _g in %ds\r\n_
- READ8 ligne 0x86  →  idx16=0x404A  rég=0x28  (taille 8)
- READ8 ligne 0x87  →  idx16=0x404B  rég=0x28  (taille 8)
- READ8 ligne 0x88  →  idx16=0x8201  rég=0x28  (taille 8)
- READ8 ligne 0x89  →  idx16=0x8400  rég=0x28  (taille 8)
- READ8 ligne 0x8A  →  idx16=0x4010  rég=0x28  (taille 8)
- READ8 ligne 0x8B  →  idx16=0x4011  rég=0x28  (taille 8)

### sub_088c0
- READ  ligne 0x01  →  idx16=0xF800  rég=0x20  (taille 8)

### sub_08934  — _[CHG] NSR Version Changed %d > %d\r\n_
- READ  ligne 0x55  →  idx16=0xFF80  rég=0x20  (taille 8)

### sub_08afc  — _BorderState Change -> GSM off\r\n_
- READ  ligne 0x02  →  idx16=0x032D  rég=0x20  (taille 8)

### sub_08c9c  — _[CON] EVENT Tx Disconnected %d\r\n_
- READ  ligne 0x03  →  idx16=0xF801  rég=0x20  (taille 8)

### sub_08f04  — _COM: %d/%d/%d, NAV: %d/%d/%d\r\n_
- READ  ligne 0x4A  →  idx16=0x0020  rég=0x28  (taille 8)
- READ  ligne 0x7A  →  idx16=0x0000  rég=0x58  (taille 8)

### sub_0ac40
- READ  ligne 0x04  →  idx16=0x0810  rég=0x20  (taille 8)
- READ  ligne 0x5B  →  idx16=0x0811  rég=0x20  (taille 8)
- READ  ligne 0x19  →  idx16=0x0812  rég=0x20  (taille 8)

### sub_0b530  — _tic: %d/%d, COM: %d/%d/%d, NAV: %d/%d/%d\r\n_
- READ  ligne 0xD0  →  idx16=0x6012  rég=0x28  (taille 8)

### sub_0b61c  — _tic: %d/%d, COM: %d/%d/%d, NAV: %d/%d/%d\r\n_
- READ  ligne 0x00  →  idx16=0x6020  rég=0x20  (taille 8)
- READ  ligne 0x17  →  idx16=0x010B  rég=0x20  (taille 8)
- READ  ligne 0x03  →  idx16=0xF801  rég=0x20  (taille 8)
- READ  ligne 0x5B  →  idx16=0x0811  rég=0x20  (taille 8)
- READ  ligne 0x04  →  idx16=0x0810  rég=0x20  (taille 8)
- READ  ligne 0x05  →  idx16=0x0804  rég=0x20  (taille 8)
- READ  ligne 0x06  →  idx16=0x0408  rég=0x20  (taille 8)
- READ  ligne 0x07  →  idx16=0x040A  rég=0x20  (taille 8)
- READ  ligne 0x08  →  idx16=0x040B  rég=0x20  (taille 8)
- READ  ligne 0x09  →  idx16=0x040C  rég=0x20  (taille 8)
- READ  ligne 0x0A  →  idx16=0x071A  rég=0x20  (taille 8)
- READ  ligne 0x0B  →  idx16=0x073A  rég=0x20  (taille 8)
- READ  ligne 0x0C  →  idx16=0x075A  rég=0x20  (taille 8)
- READ  ligne 0x0D  →  idx16=0x077A  rég=0x20  (taille 8)
- READ  ligne 0x0E  →  idx16=0x079A  rég=0x20  (taille 8)
- READ  ligne 0x0F  →  idx16=0x0719  rég=0x20  (taille 8)
- READ  ligne 0x10  →  idx16=0x0739  rég=0x20  (taille 8)
- READ  ligne 0x11  →  idx16=0x0759  rég=0x20  (taille 8)
- READ  ligne 0x12  →  idx16=0x0779  rég=0x20  (taille 8)
- READ  ligne 0x13  →  idx16=0x0799  rég=0x20  (taille 8)
- READ  ligne 0x14  →  idx16=0x0198  rég=0x20  (taille 8)
- READ  ligne 0x16  →  idx16=0x0424  rég=0x20  (taille 8)
- READ  ligne 0x18  →  idx16=0x042D  rég=0x20  (taille 8)
- READ  ligne 0x19  →  idx16=0x0812  rég=0x20  (taille 8)

### sub_0bc20  — _[DBG] COM Statistic: %d/%d, COM: %d/%d/%d, NAV: _
- READ  ligne 0x1A  →  idx16=0x3001  rég=0x28  (taille 8)
- READ  ligne 0x1B  →  idx16=0x5000  rég=0x28  (taille 8)
- READ  ligne 0x1C  →  idx16=0x6210  rég=0x28  (taille 8)
- READ  ligne 0x1D  →  idx16=0x6211  rég=0x28  (taille 8)
- READ  ligne 0x1E  →  idx16=0x6212  rég=0x28  (taille 8)
- READ  ligne 0x1F  →  idx16=0x6213  rég=0x28  (taille 8)
- READ  ligne 0x20  →  idx16=0x6214  rég=0x28  (taille 8)
- READ  ligne 0x21  →  idx16=0x6215  rég=0x28  (taille 8)
- READ  ligne 0x22  →  idx16=0x6216  rég=0x28  (taille 8)
- READ  ligne 0x23  →  idx16=0x6217  rég=0x28  (taille 8)
- READ  ligne 0x78  →  idx16=0x4008  rég=0x28  (taille 8)
- READ  ligne 0x24  →  idx16=0x3200  rég=0x28  (taille 8)
- READ  ligne 0x25  →  idx16=0x6021  rég=0x20  (taille 8)
- READ  ligne 0x26  →  idx16=0x5100  rég=0x28  (taille 8)
- READ  ligne 0x29  →  idx16=0x6223  rég=0x28  (taille 8)
- READ  ligne 0x2A  →  idx16=0x6225  rég=0x28  (taille 8)
- READ  ligne 0x2B  →  idx16=0x6222  rég=0x28  (taille 8)
- READ  ligne 0x2C  →  idx16=0x6400  rég=0x20  (taille 8)
- READ  ligne 0x2D  →  idx16=0x8200  rég=0x28  (taille 8)
- READ  ligne 0x2E  →  idx16=0x4043  rég=0x28  (taille 8)
- READ  ligne 0x2F  →  idx16=0x4044  rég=0x28  (taille 8)
- READ  ligne 0x30  →  idx16=0x4045  rég=0x28  (taille 8)
- READ  ligne 0x31  →  idx16=0x4046  rég=0x28  (taille 8)
- READ  ligne 0x32  →  idx16=0x4047  rég=0x28  (taille 8)
- READ  ligne 0x33  →  idx16=0x4048  rég=0x28  (taille 8)
- READ  ligne 0x34  →  idx16=0x4049  rég=0x28  (taille 8)
- READ  ligne 0x35  →  idx16=0x404A  rég=0x28  (taille 8)
- READ  ligne 0x36  →  idx16=0x404B  rég=0x28  (taille 8)
- READ  ligne 0x37  →  idx16=0x8201  rég=0x28  (taille 8)
- READ  ligne 0x38  →  idx16=0x8400  rég=0x28  (taille 8)
- READ  ligne 0x4D  →  idx16=0x8401  rég=0x28  (taille 8)
- READ  ligne 0x3C  →  idx16=0x3010  rég=0x28  (taille 8)
- READ  ligne 0x3D  →  idx16=0x3012  rég=0x28  (taille 8)
- READ  ligne 0x3E  →  idx16=0x3201  rég=0x28  (taille 8)
- READ  ligne 0x3F  →  idx16=0x0830  rég=0x20  (taille 8)
- READ  ligne 0x40  →  idx16=0x5001  rég=0x28  (taille 8)
- READ  ligne 0x41  →  idx16=0x3100  rég=0x28  (taille 8)
- READ  ligne 0x42  →  idx16=0x2020  rég=0x28  (taille 8)
- READ  ligne 0x43  →  idx16=0x2005  rég=0x28  (taille 8)
- READ  ligne 0x44  →  idx16=0x0280  rég=0x28  (taille 8)
- READ  ligne 0x45  →  idx16=0x3240  rég=0x28  (taille 8)
- READ  ligne 0x46  →  idx16=0x3230  rég=0x28  (taille 8)
- READ  ligne 0x47  →  idx16=0x6200  rég=0x28  (taille 8)
- READ  ligne 0x48  →  idx16=0x6023  rég=0x20  (taille 8)
- READ  ligne 0x49  →  idx16=0x3000  rég=0x28  (taille 8)
- READ  ligne 0x4A  →  idx16=0x0020  rég=0x28  (taille 8)
- READ  ligne 0x4C  →  idx16=0x4018  rég=0x28  (taille 8)
- READ  ligne 0x4E  →  idx16=0x400B  rég=0x28  (taille 8)
- READ  ligne 0x4F  →  idx16=0x4100  rég=0x28  (taille 8)
- READ  ligne 0x50  →  idx16=0x4102  rég=0x28  (taille 8)
- READ  ligne 0x51  →  idx16=0x6014  rég=0x28  (taille 8)
- READ  ligne 0x52  →  idx16=0x6017  rég=0x28  (taille 8)

### sub_0c8d4  — _M Statistic recording in %ds\r\n_
- READ  ligne 0x54  →  idx16=0xFFF0  rég=0x28  (taille 8)
- READ  ligne 0x55  →  idx16=0xFF80  rég=0x20  (taille 8)
- READ  ligne 0x56  →  idx16=0xFF11  rég=0x20  (taille 8)
- READ  ligne 0x57  →  idx16=0xFF90  rég=0x20  (taille 8)
- READ  ligne 0x58  →  idx16=0x01C5  rég=0x20  (taille 8)
- READ  ligne 0xC9  →  idx16=0xFF02  rég=0x20  (taille 8)

### sub_0cc3c  — _[Changed] from %d to %d\r\n_
- READ  ligne 0x5A  →  idx16=0x6200  rég=0x28  (taille 8)
- READ  ligne 0x5B  →  idx16=0x0811  rég=0x20  (taille 8)

### sub_0dabc  — _[COMP] EvTimeout() Resend Data\r\n_
- READ  ligne 0x4A  →  idx16=0x0020  rég=0x28  (taille 8)

### sub_158cc
- READ  ligne 0xC8  →  idx16=0xFF01  rég=0x20  (taille 8)
- READ  ligne 0xC9  →  idx16=0xFF02  rég=0x20  (taille 8)
- READ  ligne 0xCA  →  idx16=0x6030  rég=0x20  (taille 8)

### sub_16478
- READ  ligne 0x51  →  idx16=0x6014  rég=0x28  (taille 8)

