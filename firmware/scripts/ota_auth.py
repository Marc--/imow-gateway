# Environnement « ota » : reprend le mot de passe OTA_PASSWORD de include/config.h
# pour le passer à l'outil d'envoi (espota), afin de ne l'écrire qu'à un seul endroit
# et jamais dans platformio.ini (fichier versionné).
import os
import re

Import("env")  # noqa: F821  (fourni par PlatformIO)

if env.subst("$UPLOAD_PROTOCOL") == "espota":  # noqa: F821
    path = os.path.join(env.subst("$PROJECT_DIR"), "include", "config.h")  # noqa: F821
    with open(path, encoding="utf-8") as fh:
        m = re.search(r'^\s*#define\s+OTA_PASSWORD\s+"([^"]+)"', fh.read(), re.M)
    if not m:
        print("ERREUR : OTA_PASSWORD absent de include/config.h")
        env.Exit(1)  # noqa: F821
    env.Append(UPLOAD_FLAGS=["--auth=" + m.group(1)])  # noqa: F821
