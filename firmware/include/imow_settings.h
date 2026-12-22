#pragma once
#include <stdint.h>
#include <stddef.h>
#include "imow_decode.h"

// ============================================================================
//  imow_settings — réglages MODIFIABLES de la tondeuse (logique pure, sans Arduino)
//
//  LISTE BLANCHE : seuls les réglages de la table DEFS peuvent être écrits, par
//  le service indiqué, avec la taille indiquée, et après validation de la
//  valeur. param::writeClass() (imow_params.h) s'appuie sur cette table.
//
//  Chemin d'écriture, établi dans le désassemblage du module d'origine
//  (re/imow.lst) :
//    - l'ordonnanceur d'écriture sub_0ffa0 émet UNE trame par ligne de table,
//      par le service choisi d'après la région de la ligne : région 0x20 ->
//      sub_0f5f8 (service 0x21), région 0x28 -> sub_0f410 (service 0x29) ;
//      charge = index (2 octets) + valeur, rien d'autre ;
//    - une ligne n'est écrite que si son drapeau 0x02 (« écriture ») est posé
//      dans la table : c'est le cas de tous les index ci-dessous ;
//    - après un acquittement (sub_0d580) ou un refus (sub_0d648,
//      « ProcessWriteError »), le drapeau « à envoyer » est effacé : ni
//      relecture imposée, ni réémission.
//  SUR LE BUS, seule l'écriture 0x29 de 0x6227 a été vue (le modem étant mort,
//  l'application n'a jamais pu envoyer de réglage) : l'écriture de CHAQUE
//  réglage ci-dessous reste à valider sur la tondeuse.
//
//  Jamais dans cette table : le code PIN (0x3000) et le blocage de l'appareil
//  (0x3201, valeurs non établies).
// ============================================================================

namespace imow {
namespace setting {

enum Id : uint8_t {
  AUTO_MODE,      // 0x6021 : commande automatique
  WEEK_MINUTES,   // 0x0811 : durée de tonte hebdomadaire
  ENERGY,         // 0x0020 : mode énergie
  RAIN,           // 0x3100 : capteur de pluie
  EDGE,           // 0x5001 : tonte du bord
  PLAN_TYPE,      // 0x400B : type de plan de tonte
  CORRIDOR,       // 0x2020 : corridor
  ANNEX_ZONE,     // 0x3010 bit 0x1000 : zone annexe
  GPS_PROTECT,    // 0x6200 : protection GPS
  SEC_LEVEL,      // 0x3001 bits 0x07F0 : niveau de sécurité
  KEYPAD_LOCK,    // 0x3001 bit 0x0800
  SIG_ALARM,      // 0x3001 bit 0x1000
  SIG_MENU,       // 0x3001 bit 0x2000
  SIG_START,      // 0x3001 bit 0x4000
  START_POINTS,   // 0x4010, 0x4011, 0x4012 : points de départ
  WEEK_PLAN,      // 0x4000 : plan de tonte
  COUNT
};

enum Kind : uint8_t {
  K_VALUE,        // valeur entière écrite telle quelle (après codage)
  K_BITS,         // champ de bits : seuls les bits de `mask` changent, le reste est relu puis conservé
  K_POINTS,       // trois tableaux 4 × u16 (0x4010, 0x4011, 0x4012), écrits l'un après l'autre
  K_PLAN,         // bloc de 112 octets reconstruit à partir du bloc lu
};

// Ce qui fonde le CODAGE de la valeur et le CHEMIN d'écriture.
enum Confidence : uint8_t {
  C_HANDLER,      // codage vu sur le bus + handler d'écriture identifié dans le désassemblage
  C_FLAG,         // codage vu sur le bus + ligne marquée « écriture » dans la table, handler non suivi
  C_GUESS,        // l'index est écrit par le module d'origine, mais pas CE bit ou CE champ : supposé
};

struct Def {
  Id          id;
  const char* key;          // clé de l'API (« rain », « security_level »…)
  const char* label;        // libellé français (journal)
  uint8_t     readService;  // 0x20 ou 0x28 : service de lecture (= région de la table)
  uint8_t     writeService; // 0x21 ou 0x29 : service d'écriture
  uint16_t    index;        // index 16 bits (premier index pour K_POINTS)
  uint8_t     size;         // octets de la valeur sur le fil
  Kind        kind;
  uint16_t    mask;         // K_BITS : bits modifiables
  long        minV, maxV;   // bornes de la valeur LOGIQUE (API)
  long        step;         // pas de la valeur logique (1 si quelconque)
  bool        confirm;      // exige « confirm » : true dans la demande
  Confidence  confidence;
  uint32_t    seenBits;     // bits de MowerData::seen qui prouvent que la valeur a été lue
};

const Def* find(Id id);
const Def* findByKey(const char* key);
// Nombre de trames d'écriture d'un réglage (3 pour les points de départ, sinon 1) et index de chacune.
uint8_t  stepCount(const Def& d);
uint16_t stepIndex(const Def& d, uint8_t step);
// Vrai si (service d'écriture, index) appartient à la liste blanche des réglages.
bool isWritable(uint8_t writeService, uint16_t index);
const char* confidenceLabel(Confidence c);

// --- valeurs logiques (celles de l'API) -----------------------------------
//  AUTO_MODE       1 = commande automatique activée (sur le fil : 0), 0 = désactivée (1)
//  SEC_LEVEL       0 Aucune, 1 Faible, 2 Moyenne, 3 Élevée  (0x0000 / 0x04D0 / 0x06E0 / 0x07F0)
//  bits isolés     0 ou 1
//  autres          la valeur du fil
// Valeur logique lue dans MowerData. false si pas encore lue ; -1 si le niveau
// de sécurité lu n'est pas un des quatre niveaux connus.
bool currentValue(const Def& d, const MowerData& m, long& out);
// Code la valeur logique. K_VALUE : `wire` = valeur à écrire. K_BITS : `wire` =
// bits à poser dans le masque. false si la valeur est hors liste.
bool encodeValue(const Def& d, long logical, uint16_t& wire);

// --- demande d'écriture -----------------------------------------------------
static constexpr int MAX_SLOTS = 3;              // temps actifs par jour (limite du menu de la tondeuse)
struct SlotReq {
  uint8_t s, e;        // début et fin en pas de 10 minutes depuis minuit
  bool    off;         // temps actif désactivé (drapeau 0x20)
  int8_t  from;        // emplacement d'origine 0..3 dans le jour LU (ses drapeaux sont conservés), -1 = nouveau
};
struct DayReq { uint8_t n; SlotReq slot[MAX_SLOTS]; };

struct Request {
  Id       id = COUNT;
  bool     confirm = false;
  long     value = 0;                 // K_VALUE, K_BITS
  uint16_t points[3][4] = {{0, 0, 0, 0}, {0, 0, 0, 0}, {0, 0, 0, 0}};   // K_POINTS : [0] distance m, [1] fréquence %, [2] rayon m
  DayReq   days[PLAN_DAYS] = {};      // K_PLAN, lundi en premier
  uint32_t planBase = 0;              // K_PLAN : empreinte du bloc sur lequel la demande a été construite
  bool     hasBase = false;
};

// Contrôle complet d'une demande. nullptr si elle est valide, sinon le motif (texte fixe, sans guillemet).
const char* validate(const Request& r);

// Empreinte (FNV-1a 32 bits) du bloc 0x4000 : sert à refuser une modification
// construite sur un plan qui a changé entre-temps.
uint32_t planHash(const uint8_t plan[112]);
// Reconstruit le bloc 0x4000 : part du bloc LU, remplace les temps actifs des
// 7 jours, conserve les octets 12 à 15 de chaque jour et, pour un créneau repris
// (`from`), ses drapeaux non compris (0x40, 0x10…) et son 4e octet. nullptr si
// tout va bien, sinon le motif du refus.
const char* buildPlan(const uint8_t oldPlan[112], const DayReq days[PLAN_DAYS], uint8_t out[112]);

// Lit le corps JSON de POST /api/settings. nullptr si la demande est bien
// formée (elle reste à passer par validate()), sinon le motif.
const char* parseRequest(const char* json, Request& out);
// Forme simple « clé + texte » (MQTT) : nombre, true/false, ON/OFF ou libellé
// (« ECO », « Dynamique », « Large »…). Réglages scalaires sans confirmation seulement.
const char* parseSimple(const char* key, const char* text, Request& out);

} // namespace setting
} // namespace imow
