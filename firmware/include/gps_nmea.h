#pragma once
#include <stdint.h>
#include <stddef.h>

// ============================================================================
//  gps_nmea — décodage NMEA et encodage du bloc GPS 0x6100–0x6106
//  (logique pure, sans Arduino ; arithmétique entière, pas de flottants)
//
//  Format du bloc : ../../re/ANALYSE-STATIQUE.md §6, validé avec un vrai fix.
// ============================================================================

namespace imow {

// Dernier état connu du récepteur.
struct GpsData {
  uint32_t sentences = 0;      // phrases NMEA valides reçues
  uint32_t badChecksum = 0;    // phrases rejetées (checksum faux)
  bool     ggaSeen = false;    // au moins une GGA reçue
  uint32_t lastGgaMs = 0;      // horodatage (millis) de la dernière GGA
  uint8_t  fixQuality = 0;     // GGA champ 6 : 0 = pas de fix
  uint8_t  sats = 0;           // GGA champ 7
  int32_t  latE7 = 0;          // 1e-7 °, négative au sud
  int32_t  lonE7 = 0;          // 1e-7 °, négative à l'ouest
  int32_t  altCm = 0;          // altitude en centimètres (GGA champ 9)
  uint16_t hdop100 = 0;        // HDOP × 100 (information, non transmis à la tondeuse)
  bool     motionSeen = false; // au moins une RMC ou VTG reçue
  uint32_t lastMotionMs = 0;
  uint32_t speedMmS = 0;       // vitesse sol en mm/s
  uint16_t course10 = 0;       // cap vrai × 10 (0 si le récepteur ne le donne pas, à l'arrêt)
};

// Convertit un champ « ddmm.mmmm » / « dddmm.mmmm » en 1e-7 °. hemi : N, S, E ou W.
bool nmeaCoordE7(const char* field, char hemi, int32_t& out);

// Décode une phrase complète (« $..GGA,…*hh », sans fin de ligne). Met à jour `g`.
// Renvoie false si le checksum est faux ou la phrase mal formée.
bool nmeaParseLine(const char* line, GpsData& g, uint32_t nowMs);

// Assemble les phrases octet par octet.
class NmeaAssembler {
public:
  // Renvoie true quand une phrase valide vient d'être décodée dans `g`.
  bool feed(char c, GpsData& g, uint32_t nowMs);
private:
  char   _line[128];
  size_t _len = 0;
};

// Valeurs à écrire dans la tondeuse.
struct GpsBlock {
  bool    fix = false;     // information : true si la position est valide
  uint8_t sats = 0;        // 0x6100
  int32_t latE7 = 0;       // 0x6101
  int32_t lonE7 = 0;       // 0x6102
  int16_t course10 = 0;    // 0x6103
  int16_t speedQ12 = 0;    // 0x6104 : m/s × 4096
  uint8_t ok = 0;          // 0x6105
  int16_t altM = 0;        // 0x6106
};

// Construit le bloc. Sans fix (ou GGA plus vieille que staleMs) : tout à 0, comme
// le module d'origine sans fix ; `ok` vaut 1 tant que le récepteur envoie des GGA.
GpsBlock makeGpsBlock(const GpsData& g, uint32_t nowMs, uint32_t staleMs);

// Sérialise (big-endian) la valeur de l'index `index` (0x6100..0x6106) dans out.
// Renvoie sa taille (1, 2 ou 4), ou 0 si l'index n'appartient pas au bloc.
size_t gpsBlockValue(const GpsBlock& b, uint16_t index, uint8_t out[4]);

// Vitesse en mm/s -> m/s en virgule fixe Q12, saturée à 32767.
int16_t speedToQ12(uint32_t mmPerS);

} // namespace imow
