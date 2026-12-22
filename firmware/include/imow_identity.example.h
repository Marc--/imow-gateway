#pragma once
#include "imow_com.h"

// ============================================================================
//  Bloc d'identité / statut du module radio  (région 0x60xx)
//
//  Problème résolu : sans module 2G fonctionnel, la tondeuse affiche
//  « erreur module radio ». La tondeuse se base sur ce que le module lui ÉCRIT
//  (WriteParam 0x21) au démarrage. On REJOUE donc l'état d'un module sain,
//  capturé sur votre propre tondeuse (module d'origine encore en place).
//
//  → du point de vue de la tondeuse, un module SIM800C enregistré est présent.
//
//  ⚠ MODÈLE : les identifiants ci-dessous sont des valeurs FICTIVES (zéros).
//    Copier ce fichier en imow_identity.h et y reporter les valeurs relevées sur
//    VOTRE module (trames WriteParam 0x60xx vues avec l'espion au démarrage).
//    imow_identity.h est ignoré par Git : ne publiez pas vos identifiants.
//  ⚠ Le champ qui déclenche précisément l'erreur n'est pas encore isolé : on
//    rejoue tout le bloc, le banc (sniffer C3) dira lequel est indispensable.
//    Candidats forts : 0x6000 (type module) et 0x6013 (statut/signal).
//  ⚠ Jamais essayé sur la tondeuse : rien ne prouve encore que ce rejeu suffit.
// ============================================================================

namespace imow {
namespace identity {

struct Field { uint16_t index; const uint8_t* data; uint8_t len; };

// --- valeurs capturées (hex = octets exacts vus sur le bus) ---
static const uint8_t ID_6000[] = { 0x31,0x34,0x31,0x38,0x42,0x30,0x34,0x53,0x49,0x4d,
                                   0x38,0x30,0x30,0x43,0x32,0x34,0x00,0x00,0x00,0x00 }; // "1418B04SIM800C24"
static const uint8_t ID_6001[] = { 0x30,0x31,0x2e,0x30,0x32,0x32 };                     // "01.022"
static const uint8_t ID_6002[] = { 0x33,0x2e,0x32,0x2e,0x30,0x34,0x37,0x00,0x00 };      // "3.2.047"
static const uint8_t ID_6003[] = { 0x36,0x33,0x30,0x39,0x2d,0x34,0x33,0x30,0x2d,0x35,0x32,0x31,0x31 }; // "6309-430-5211"
static const uint8_t ID_6004[] = { 0x30,0x30,0x30,0x30,0x30,0x30,0x30,0x30,0x30 }; // PSN du module (9 chiffres ASCII) : à remplacer
static const uint8_t ID_6005[] = { 0x00,0x00 };   // 0x6005..0x6007 : état modem/GSM, à 0 sans réseau
static const uint8_t ID_6006[] = { 0x00,0x00 };
static const uint8_t ID_6007[] = { 0x00,0x00 };
static const uint8_t ID_600B[] = { 0x04 };        // valeur vue au démarrage et dans le cycle
static const uint8_t ID_6105[] = { 0x01 };        // « GPS sain » (bloc GPS, voir imow_params.h)
static const uint8_t ID_600A[] = { 0x30,0x30,0x30,0x30,0x30,0x30,0x30,0x30,0x30,0x30,0x30,0x30,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00 }; // MSISDN, ex. "+336xxxxxxxx" : à remplacer
static const uint8_t ID_600D[] = { 0x30,0x30,0x30,0x30,0x30,0x30,0x30,0x30,0x30,0x30,0x30,0x30,0x30,0x30,0x30 }; // IMEI (15 chiffres ASCII) : à remplacer
static const uint8_t ID_600E[] = { 0x30,0x30,0x30,0x30,0x30,0x30,0x30,0x30,0x30,0x30,0x30,0x30,0x30,0x30,0x30 }; // IMSI (15 chiffres ASCII) : à remplacer
static const uint8_t ID_600F[] = { 0x30,0x30,0x30,0x30,0x30,0x30,0x30,0x30,0x30,0x30,0x30,0x30,0x30,0x30,0x30,0x30 }; // identifiant de puce (16 caractères hexadécimaux ASCII) : à remplacer
static const uint8_t ID_6013[] = { 0x07 };   // statut/force signal (candidat "radio OK")
static const uint8_t ID_6031[] = { 0x02 };   // état module (00 au boot -> 02 une fois prêt)

// Ordre d'émission.
//  1) Les 11 premières écritures reproduisent l'ordre observé juste après
//     « StartSession 02 » sur 6 démarrages de la capture :
//     6002 6001 6003 6004 6005 6006 6007 600B 600E 600F 6105.
//  2) Les suivantes sont émises plus tard par le module d'origine, mêlées à
//     d'autres écritures (0x65xx, 0x6400…, que la tondeuse refuse par 7F 21 04
//     sur l'établi) : leur ordre ici est arbitraire.
static const Field BLOCK[] = {
  { 0x6002, ID_6002, sizeof(ID_6002) },
  { 0x6001, ID_6001, sizeof(ID_6001) },
  { 0x6003, ID_6003, sizeof(ID_6003) },
  { 0x6004, ID_6004, sizeof(ID_6004) },
  { 0x6005, ID_6005, sizeof(ID_6005) },
  { 0x6006, ID_6006, sizeof(ID_6006) },
  { 0x6007, ID_6007, sizeof(ID_6007) },
  { 0x600B, ID_600B, sizeof(ID_600B) },
  { 0x600E, ID_600E, sizeof(ID_600E) },
  { 0x600F, ID_600F, sizeof(ID_600F) },
  { 0x6105, ID_6105, sizeof(ID_6105) },
  { 0x6000, ID_6000, sizeof(ID_6000) },
  { 0x600A, ID_600A, sizeof(ID_600A) },
  { 0x600D, ID_600D, sizeof(ID_600D) },
  { 0x6013, ID_6013, sizeof(ID_6013) },
  { 0x6031, ID_6031, sizeof(ID_6031) },
};
static constexpr size_t BLOCK_COUNT = sizeof(BLOCK) / sizeof(BLOCK[0]);

// La session (src/imow_session.cpp) émet ces champs un par un, en attendant
// l'acquittement (0xA1) de la tondeuse entre deux écritures, comme le fait le
// module d'origine. Un garde-fou (param::writeAllowed) n'accepte ici que les
// index 0x6000-0x6013, 0x6031 et 0x6100-0x6106 : toute autre ligne ajoutée à
// BLOCK est ignorée et signalée dans le journal. 0x6105 est écrit ici tel quel
// à l'ouverture ; avec IMOW_ENABLE_GPS 1, le cycle le réécrit ensuite avec le
// reste du bloc GPS.

} // namespace identity
} // namespace imow
