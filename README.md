# iMOW gateway — replacing the 2G C-Modul with an ESP32

🇫🇷 [Documentation complète en français](README.fr.md) — all detailed documents are in French.

The C-Modul (communication module "CM19" of STIHL iMOW robotic mowers, board
`UBF2642 LPI-IMOW C-MODUL M6`) relies on a **2G** modem. As 2G networks are shut down, the mower
loses its app and reports a radio module error. This project documents the serial protocol between
the mower and that module, and replaces it with an **ESP32 gateway** exposing the mower locally
(**Home Assistant over MQTT**, web UI), with no cloud.

> ⚠️ **At your own risk.** A robotic mower is a machine with blades. This project is experimental,
> incomplete, and not affiliated with STIHL or Microtronics. Opening the mower voids the warranty.
> Nothing here bypasses the mower's safety features. Test with the blades removed.

## Status

| Item | Status |
|---|---|
| COM bus protocol (framing, checksum, addresses, services) | ✅ decoded and **validated on the real bus** |
| Session access control (seed/key) | ✅ reversed, verified against 6 captured pairs |
| 20-pin ribbon pinout, levels, baud rate (38400 8N1, 3.3 V) | ✅ measured |
| Table of 211 parameters | ✅ extracted from firmware; sizes validated on the bus for 129 indexes |
| Bus sniffers (ESP32 / ESP32-C3) | ✅ the ESP32 one produced the reference capture |
| Gateway firmware (session, seed/key, MQTT, HA Discovery) | 🚧 written, **not yet validated on the mower** |
| StartMow / GoHome commands | 🚧 statically decoded, never seen on the bus, disabled by default |
| Replacement PCB (`pcb/`) | 🚧 v0.1, **not manufactured, not tested** |

## Where to look

| Path | What |
|---|---|
| [`PROTOCOLE-UART-IMOW.md`](PROTOCOLE-UART-IMOW.md) | The protocol: frame format, checksum, sessions, services |
| [`HARDWARE.md`](HARDWARE.md) | Chips on the C-Modul and mower boards, **ribbon pinout** |
| [`re/`](re/) | Firmware analyses, parameter table, seed/key, Pawn/AMX disassembler |
| [`captures/`](captures/) | Capture format and precautions; the captures themselves are not published |
| [`sniffer/`](sniffer/), [`sniffer-c3/`](sniffer-c3/) | Passive UART sniffers |
| [`firmware/`](firmware/) | Gateway firmware (PlatformIO) and web UI |
| [`gps-test/`](gps-test/) | Stand-alone GPS test bench |
| [`pcb/`](pcb/) | Drop-in replacement board (KiCad, Gerbers) |
| [`photos/`](photos/) | Board photos (serial numbers masked) |

## Protocol in 30 seconds

```
02 | LEN | DEST | SRC | SERVICE | PAYLOAD... | CHECKSUM
           mower = 0x10, module = 0x60        ~(sum of all previous bytes) & 0xFF
```

- 38400 8N1, 3.3 V logic. Module → mower frames start `02 LEN 10 60`, replies `02 LEN 60 10`.
- Services: `0x00` StartSession, `0x03` seed/key, `0x20` ReadParam, `0x21` WriteParam,
  `0x28`/`0x29` block read/write. A reply carries `service | 0x80`; `0x7F` is a negative reply.
- Parameters are addressed by a 16-bit big-endian index; a read reply carries the value only.
- The module leads: it opens the session and the mower requires a seed/key exchange every time:
  `key = ROR32(ROL32(seed ^ 0xDEADBEAF, 11) - 0x13483, 7)`.

The original firmware (flash dump, AMX blob, disassembly) is **not** published: it is proprietary
code. [`re/README.md`](re/README.md) explains how to reproduce it from your own module.

## Contributing

Feedback is welcome: captures from other models or firmware versions, command validation, board
tests. **Anonymise captures before sharing**: they contain the SIM phone number, IMEI, IMSI and the
GPS coordinates of your garden (see [`captures/README.md`](captures/README.md)).

## Licences

- Code: **MIT** ([`LICENSE`](LICENSE)).
- Documentation and photos: **CC BY 4.0**.
- PCB (`pcb/`): **CERN-OHL-P v2**.

STIHL and iMOW are trademarks of their respective owners. This is an independent project, carried
out for interoperability with hardware whose original service is being discontinued.
