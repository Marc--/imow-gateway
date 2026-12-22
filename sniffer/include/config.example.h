#pragma once
// ============================================================================
//  Configuration de l'espion UART iMOW
// ============================================================================

// ---- Wi-Fi ----
#define WIFI_SSID        "TON_SSID"
#define WIFI_PASSWORD    "TON_MOT_DE_PASSE"

// ---- Débit de départ (modifiable en direct depuis la page web) ----
#define START_BAUD       38400

// ---- Broches d'écoute (RX seulement, liaison directe : bus en 3,3 V) ----
//  On tape les DEUX fils du bus pour voir les deux sens :
//   - LINE_A = fil "tondeuse -> module"  (TX de la tondeuse / NSR, broche 3 de la nappe)
//   - LINE_B = fil "module -> tondeuse"  (TX du module, broche 4 de la nappe)
//  (même convention A/B que la capture de référence et que l'espion C3)
//  Si tu ne peux tapoter qu'un seul fil, câble-le sur A et laisse B à -1.
#define LINE_A_RX_PIN    18     // UART1 RX
#define LINE_B_RX_PIN    16     // UART2 RX  (mettre -1 si un seul fil écouté)

// ---- Mode sonde active (optionnel, tondeuse branchée SANS le module) ----
//  Permet à l'ESP de devenir maître et de balayer les ReadParam en lecture
//  (non destructif). Nécessite aussi un fil TX vers la tondeuse.
#define PROBE_TX_PIN     17     // TX vers RX tondeuse = broche 4 (mode sonde, module débranché)
#define PROBE_ENABLED    0      // 1 pour activer les routes /scan (voir README)
