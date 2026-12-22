# Test du décodeur (hôte)

Vérifie, hors ESP32, la convention de checksum (issue du reverse) et la
robustesse du resynchroniseur de trames utilisé par l'espion.

```bash
g++ -std=c++17 -O1 -Wall -o test_decode test_decode.cpp && ./test_decode
```

Le `extract()` testé ici est identique à celui de `../src/main.cpp` : toute
modification de l'un doit être répercutée sur l'autre.
