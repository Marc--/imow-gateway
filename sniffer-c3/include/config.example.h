#pragma once
// ============================================================================
//  Sniffer COM iMOW — ESP32-C3-Zero — configuration
// ============================================================================

// ---- Débit du bus COM (connu : 38400 8N1, cf. ANALYSE-STATIQUE.md §1) ----
#define COM_BAUD         38400

// ---- Broches d'écoute (RX SEULEMENT — jamais de TX vers le bus) ----
//  Convention A/B de la capture d'origine :
//   - LINE_A = TX de la TONDEUSE (NSR)  -> envoie la SEED (83 00)
//   - LINE_B = TX du MODULE (C-Modul)   -> envoie la KEY  (03 01)
//  Broches C3-Zero sûres (évitent straps 2/8/9 et USB 18/19).
//  Moyen mnémotechnique : broche 3 de la nappe -> GPIO3, broche 4 -> GPIO4.
//  (Sur la carte pcb/ : broche 3 -> GP0, broche 4 -> GP1, donc mettre 0 et 1.)
#define LINE_A_RX_PIN    3       // UART1 RX  <- TX tondeuse = broche 3 de la nappe
#define LINE_B_RX_PIN    4       // UART0 RX  <- TX module   = broche 4   (mettre -1 si 1 seul fil)

// ---- Bouton marqueur (BOOT de la C3-Zero = GPIO9, actif bas) ----
#define MARKER_BTN_PIN   9
#define MARKER_BTN_ACTIVE_LOW 1

// ---- Tampon RX UART (à 38400, 4096 o = ~1 s de marge) ----
#define RX_BUFFER_SIZE   4096

// ============================================================================
//  Mode "field logger" : capture en roulant, flux poussé en WiFi -> TCP
// ============================================================================
//  Mettre STREAM_WIFI à 0 pour une capture au banc par USB uniquement.
#define STREAM_WIFI      1

#define WIFI_SSID        "TON_SSID"
#define WIFI_PASSWORD    "TON_MOT_DE_PASSE"

// Écouteur TCP sur ton PC/NAS (reçoit le flux) :
//   nc -l 9000 > captures/capture-tonte-$(date +%F-%H%M).txt
#define LOG_HOST         "192.168.1.10"    // <-- IP de ton PC/NAS
#define LOG_PORT         9000

// Tampon circulaire RAM : encaisse les décrochages WiFi (le C3 a ~400 Ko libres).
//   64 Ko ≈ ~9 s de bus à pleine charge (~7 Ko/s). Augmente si décrochages longs.
#define RING_SIZE        65536

// L'USB-CDC reçoit aussi le log (1 = oui) : pratique au banc, inutile en champ.
#define ECHO_USB         1
