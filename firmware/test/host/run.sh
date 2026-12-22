#!/bin/sh
# Tests hors cible de la logique pure du firmware (trame, checksum, seed-key,
# table des tailles, décodage, GPS, JSON, session face à une tondeuse simulée).
# Aucun matériel requis : il suffit d'un g++ sur le PC.
#
#   sh firmware/test/host/run.sh
#
# Le binaire est construit hors du dépôt (dossier temporaire).
set -e
HERE="$(cd "$(dirname "$0")" && pwd)"
FW="$(cd "$HERE/../.." && pwd)"
OUT="${TMPDIR:-/tmp}/imow-host-test"
mkdir -p "$OUT"
g++ -std=c++17 -O1 -g -Wall -Wextra -Wshadow -Wformat=2 -fsanitize=address,undefined \
    -I"$FW/include" \
    "$HERE/test_logic.cpp" \
    "$FW/src/imow_proto.cpp" "$FW/src/imow_params.cpp" "$FW/src/imow_decode.cpp" "$FW/src/imow_settings.cpp" \
    "$FW/src/gps_nmea.cpp" "$FW/src/imow_session.cpp" "$FW/src/state_json.cpp" \
    -o "$OUT/test_logic"
"$OUT/test_logic" "$@"
