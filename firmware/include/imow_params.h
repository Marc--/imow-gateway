#pragma once
#include <stdint.h>
#include <stddef.h>
// ============================================================================
//  Index de paramètres de la tondeuse (lien COM)  — logique pure, sans Arduino
//
//  Les index viennent de la TABLE DE DÉFINITION du firmware d'origine (211 lignes,
//  ../../re/PARAM-TABLE.md). Modèle : { région, index 16 bits, taille }.
//  La « région » est l'octet de SERVICE à employer pour lire l'index :
//  0x20 = ReadParam (écriture par 0x21), 0x28 = ReadBlock (écriture par 0x29),
//  0x51 = action.
//
//  Le SENS des index ci-dessous vient de la section « Signification observée sur
//  le bus » de PARAM-TABLE.md (captures du 2026-12-19). « sûr » / « déduit »
//  reprend le statut donné dans ce document.
// ============================================================================

namespace imow {
namespace param {

struct Def { uint8_t region; uint16_t index; uint8_t size; }; // size 0 = action sans charge

// --- actions (service 0x51, index sur UN octet) ---
//  ⚠️ JAMAIS vues sur le bus : elles viennent du désassemblage seul.
//  StartMow : 51 01 + 4 octets big-endian = (point de départ << 16) | minutes.
//  GoHome   : 51 02 puis 51 03, sans donnée.
static constexpr Def START_MOW   { 0x51, 0x0001, 4 }; // ligne 0xC4 (Evt_StartMow)
static constexpr Def GO_HOME     { 0x51, 0x0002, 0 }; // ligne 0xC5 (Evt_GoHome)
static constexpr Def GO_HOME_2   { 0x51, 0x0003, 0 }; // ligne 0xC6 (Evt_GoHome, 2e déclenchement)
//  Arrêt, réglage de l'heure, hibernation : aucun index établi. Non implémentés.

// --- surveillance : lectures que le module d'origine répète en boucle ---
static constexpr uint16_t SERIAL_NO     = 0xFF01; // 0x20, 4 : n° propre à l'exemplaire (constant)
static constexpr uint16_t SERIAL_CTRL   = 0xFF02; // 0x20, 2
static constexpr uint16_t NONSIG_CTRL   = 0x6030; // 0x20, 1
static constexpr uint16_t BLOCK_6012    = 0x6012; // 0x28, 1

// --- état du « modem » : écritures du module d'origine, toujours acquittées ---
static constexpr uint16_t MODEM_6005    = 0x6005; // 2
static constexpr uint16_t MODEM_6006    = 0x6006; // 2
static constexpr uint16_t MODEM_6007    = 0x6007; // 2
static constexpr uint16_t MODEM_600B    = 0x600B; // 1

// --- télémétrie (région 0x20) ---
static constexpr uint16_t STATE         = 0x6020; // 2 : 0 repos hors station, 1 arrêtée (STOP), 5 tonte/déplacement, 6 et 7 en station (déduit, incomplet)
static constexpr uint16_t BATTERY       = 0x010B; // 2 : niveau de charge en % (sûr)
static constexpr uint16_t UPTIME_MS     = 0xF800; // 4 : uptime de la tondeuse en ms (sûr)
static constexpr uint16_t RTC           = 0xF801; // 4 : secondes depuis le 2000-01-01 00:00:00, heure locale (sûr)
static constexpr uint16_t NEXT_START    = 0x0804; // 4 : prochain départ prévu, même base (sûr)
static constexpr uint16_t AUTO_OFF      = 0x6021; // 2 : commande automatique, 0 = activée, 1 = désactivée (sûr)
static constexpr uint16_t WEEK_MINUTES  = 0x0811; // 2 : durée de tonte hebdomadaire en minutes (sûr)
static constexpr uint16_t MOW_STARTS    = 0x040A; // 4 : compteur d'étapes de tonte lancées (déduit)
static constexpr uint16_t BLADE_SECONDS = 0x042D; // 4 : usure des lames, secondes de rotation (sûr)

// --- réglages (région 0x28) ---
static constexpr uint16_t AUTO_OFF_DUP  = 0x3200; // 2 : doublon de 0x6021 (sûr)
static constexpr uint16_t SECURITY      = 0x3001; // 2 : niveau de sécurité + signaux, champ de bits (sûr)
static constexpr uint16_t PIN_CODE      = 0x3000; // 2 : CODE PIN EN CLAIR — jamais lu, jamais publié, masqué dans les journaux
static constexpr uint16_t INSTALL_FLAGS = 0x3010; // 2 : bit 0x1000 = zone annexe active (partiel)
static constexpr uint16_t EDGE_PER_WEEK = 0x5001; // 2 : tonte du bord, fois par semaine (sûr)
static constexpr uint16_t RAIN_SENSOR   = 0x3100; // 2 : capteur de pluie 0..4 (sûr)
static constexpr uint16_t ENERGY_MODE   = 0x0020; // 1 : 0 = ECO, 1 = Standard (sûr)
static constexpr uint16_t PLAN_TYPE     = 0x400B; // 2 : 0 = Standard, 1 = Dynamique (sûr)
static constexpr uint16_t CORRIDOR      = 0x2020; // 2 : 0 = OFF, 1 = Étroit, 2 = Large (sûr)
static constexpr uint16_t GPS_PROTECT   = 0x6200; // 1 : protection GPS, 1 = activée (sûr)
static constexpr uint16_t SP_DISTANCE   = 0x4010; // 8 : points de départ, 4 × u16, mètres depuis la station (sûr)
static constexpr uint16_t SP_FREQUENCY  = 0x4011; // 8 : points de départ, 4 × u16, fréquence en % (sûr)
static constexpr uint16_t SP_RADIUS     = 0x4012; // 8 : points de départ, 4 × u16, rayon en mètres (déduit)
static constexpr uint16_t ZONE_LON_MAX  = 0x6210; // 4 : rectangle GPS, s32 en 1e-7 ° (déduit)
static constexpr uint16_t ZONE_LON_MIN  = 0x6211;
static constexpr uint16_t ZONE_LAT_MAX  = 0x6212;
static constexpr uint16_t ZONE_LAT_MIN  = 0x6213;
static constexpr uint16_t WEEK_PLAN     = 0x4000; // 112 : plan de tonte, 7 jours × 16 octets (partiel)

// --- bloc GPS : ÉCRIT PAR LE MODULE VERS LA TONDEUSE (../../re/ANALYSE-STATIQUE.md §6) ---
//  WriteParam (0x21), toujours acquitté. Sans ces données la tondeuse tond mais
//  perd les points de départ et le rayon d'action. Big-endian, tailles 1/4/4/2/2/1/2.
static constexpr uint16_t GPS_SATS      = 0x6100; // u8  : nombre de satellites si fix, sinon 0
static constexpr uint16_t GPS_LAT       = 0x6101; // s32 : latitude en 1e-7 ° (0 sans fix, observé)
static constexpr uint16_t GPS_LON       = 0x6102; // s32 : longitude en 1e-7 °, négative à l'ouest
static constexpr uint16_t GPS_COURSE    = 0x6103; // s16 : cap vrai × 10 (0..3599)
static constexpr uint16_t GPS_SPEED     = 0x6104; // s16 : vitesse en m/s, virgule fixe × 4096 (Q12)
static constexpr uint16_t GPS_OK        = 0x6105; // u8  : 1 = GPS sain (1 en permanence sur le bus)
static constexpr uint16_t GPS_ALT       = 0x6106; // s16 : altitude en mètres

// Taille en octets d'un index d'après la table du firmware d'origine.
// region = 0x20 ou 0x28 (les autres régions ne sont pas lues par la passerelle).
// Renvoie 0 si l'index n'est pas dans la table.
uint8_t sizeOf(uint8_t region, uint16_t index);

// Garde-fou central des écritures : LISTE BLANCHE. Tout couple (service, index)
// qui n'y figure pas est refusé, quel que soit l'appelant.
//   WC_MODULE  : ce que le module d'origine écrit de lui-même et que la tondeuse
//                acquitte : identité et état du modem (0x6000–0x6013, 0x6031),
//                bloc GPS (0x6100–0x6106), par WriteParam (0x21). Seule classe
//                admise pour le bloc d'identité et le cycle.
//   WC_SETTING : réglages de la table de imow_settings.h (0x21 pour la région
//                0x20, 0x29 pour la région 0x28). N'est émis que sur demande
//                explicite, si IMOW_ENABLE_SETTINGS_WRITE vaut 1.
// Le code PIN (0x3000) et le blocage de l'appareil (0x3201) ne sont dans aucune classe.
enum WriteClass : uint8_t { WC_NONE, WC_MODULE, WC_SETTING };
WriteClass writeClass(uint8_t service, uint16_t index);
inline bool writeAllowed(uint8_t service, uint16_t index) { return writeClass(service, index) != WC_NONE; }

} // namespace param
} // namespace imow
