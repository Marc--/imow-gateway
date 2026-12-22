# -*- coding: utf-8 -*-
"""Embarque webui/index.html dans le firmware.

Compresse la page (gzip) et écrit include/webui_page.h : un tableau d'octets
servi tel quel par l'ESP32 avec « Content-Encoding: gzip ».

Deux façons de l'exécuter :
  - automatiquement par PlatformIO avant chaque compilation
    (extra_scripts = pre:scripts/embed_webui.py dans platformio.ini) ;
  - à la main :  python3 scripts/embed_webui.py   (depuis le dossier firmware/)

Le fichier généré est versionné : la compilation marche même si ce script ne
tourne pas. Il n'est réécrit que si la page a changé.
"""
import gzip
import os
import sys


def generate(project_dir):
    src = os.path.join(project_dir, "webui", "index.html")
    dst = os.path.join(project_dir, "include", "webui_page.h")
    with open(src, "rb") as f:
        html = f.read()
    # mtime=0 : sortie identique d'une exécution à l'autre pour une même page
    gz = gzip.compress(html, compresslevel=9, mtime=0)

    lines = [
        "#pragma once",
        "// GÉNÉRÉ par scripts/embed_webui.py depuis webui/index.html : ne pas modifier à la main.",
        "// Page web compressée (gzip), servie avec « Content-Encoding: gzip ».",
        "#include <stdint.h>",
        "#include <stddef.h>",
        "",
        "static const size_t WEBUI_PAGE_RAW_LEN = %d;   // taille de la page décompressée" % len(html),
        "static const size_t WEBUI_PAGE_GZ_LEN = %d;" % len(gz),
        "static const uint8_t WEBUI_PAGE_GZ[] = {",
    ]
    for i in range(0, len(gz), 20):
        lines.append("  " + ",".join("0x%02x" % b for b in gz[i:i + 20]) + ",")
    lines.append("};")
    text = "\n".join(lines) + "\n"

    old = None
    if os.path.exists(dst):
        with open(dst, "r", encoding="utf-8") as f:
            old = f.read()
    if old != text:
        with open(dst, "w", encoding="utf-8") as f:
            f.write(text)
        print("embed_webui: include/webui_page.h régénéré (%d -> %d octets)" % (len(html), len(gz)))
    else:
        print("embed_webui: include/webui_page.h à jour")


try:
    Import("env")  # noqa: F821 — fourni par PlatformIO (SCons)
    _project_dir = env.subst("$PROJECT_DIR")  # noqa: F821
except NameError:
    _project_dir = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))

try:
    generate(_project_dir)
except Exception as exc:  # ne jamais casser la compilation : le fichier versionné sert de repli
    sys.stderr.write("embed_webui: échec (%s), le webui_page.h existant est conservé\n" % exc)
