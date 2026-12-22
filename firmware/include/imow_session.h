#pragma once
#include <stdint.h>
#include <stddef.h>
#include "imow_proto.h"
#include "imow_decode.h"
#include "gps_nmea.h"
#include "imow_settings.h"

// ============================================================================
//  imow_session — session COM, cycle de lecture, actions (logique pure)
//
//  Aucune dépendance Arduino : l'heure est passée en paramètre (millisecondes)
//  et l'émission passe par SessionPort. Le même code tourne donc sur l'ESP32 et
//  dans le simulateur de tondeuse de firmware/test/.
//
//  Déroulé, calqué sur le module d'origine (../../re/ANALYSE-SEEDKEY.md) :
//    StartSession 01 -> RequestSeed -> SendKey -> StartSession 02
//    -> bloc d'identité -> cycle (lectures, état du modem, bloc GPS)
//  Sur demande seulement : écriture d'un réglage (lecture, écriture, relecture).
//  Une seule requête à la fois ; la suivante ne part qu'après la réponse.
//  Sans réponse pendant lostMs (≈ 1 s), la session est rouverte depuis
//  StartSession 01. Pas de TesterPresent.
// ============================================================================

namespace imow {

static constexpr size_t MAX_GROUP = 40;        // index par lecture groupée (40 vus sur le bus)

struct IdentField { uint16_t index; const uint8_t* data; uint8_t len; };

struct SessionConfig {
  uint32_t lostMs      = 1000;   // silence de la tondeuse au-delà duquel on rouvre la session
  uint32_t pollMs      = 1000;   // période du cycle (surveillance + télémétrie)
  uint32_t gapMs       = 15;     // pause entre une réponse et la requête suivante
  uint32_t settingsMs  = 30000;  // période de relecture des réglages
  uint32_t planMs      = 60000;  // période de relecture du plan de tonte
  uint32_t gpsWriteMs  = 1000;   // période d'écriture du bloc GPS
  bool     gpsEnabled      = false;
  bool     actionsEnabled  = false;  // service 0x51 (retour base)
  bool     startMowEnabled = false;  // en plus : démarrage de tonte (lames !)
  bool     settingsWrite   = false;  // écriture des réglages de la liste blanche (imow_settings.h)
  bool     rtcEnabled      = false;  // mise à l'heure de la tondeuse (service 0x22)
  uint8_t  frameLog    = 1;      // 0 = événements seuls, 1 = ouverture + 1er cycle + anomalies, 2 = toutes les trames
};

// Fourni par la plateforme (ESP32) ou par le simulateur de test.
class SessionPort {
public:
  virtual ~SessionPort() {}
  virtual void sendFrame(uint8_t service, const uint8_t* payload, size_t len) = 0;
  virtual void logLine(const char* line) = 0;
};

enum SessState : uint8_t {
  SS_IDLE, SS_BACKOFF, SS_WAIT_ACK1, SS_WAIT_SEED, SS_WAIT_KEY, SS_WAIT_ACK2, SS_IDENT, SS_UP,
  SS_LISTEN,                     // mode écoute seule : la passerelle n'émet rien
};
const char* sessStateKey(SessState s);     // clé stable pour l'API (« up », « wait_seed »…)
const char* sessStateLabel(SessState s);   // libellé français

enum CmdStatus : uint8_t { CMD_OK, CMD_DISABLED, CMD_NO_SESSION, CMD_BUSY, CMD_BAD_ARG,
                           CMD_NEED_CONFIRM,   // réglage sensible : « confirm » : true exigé
                           CMD_NO_READ };      // réglage pas encore lu sur la tondeuse : rien à modifier
const char* cmdStatusLabel(CmdStatus c);

enum ActionOutcome : uint8_t { ACT_NONE, ACT_QUEUED, ACT_SENT, ACT_ACCEPTED, ACT_REFUSED, ACT_TIMEOUT };
const char* actionOutcomeLabel(ActionOutcome o);

// --- écriture d'un réglage : résultat rapporté à l'interface -----------------
enum SetOutcome : uint8_t {
  SET_NONE,        // jamais demandé
  SET_PENDING,     // en file ou en cours
  SET_VERIFIED,    // acquittée et relue identique
  SET_MISMATCH,    // acquittée mais valeur relue différente
  SET_UNVERIFIED,  // acquittée, mais la relecture a échoué (refus ou silence)
  SET_REFUSED,     // refusée par la tondeuse (7F <service> <code>)
  SET_TIMEOUT,     // écriture restée sans réponse
  SET_ABORTED,     // abandonnée AVANT toute écriture (voir SetAbort)
};
enum SetAbort : uint8_t {
  AB_NONE,
  AB_SESSION,      // la session s'est fermée avant l'émission
  AB_PREREAD,      // la lecture préalable a été refusée, est restée sans réponse ou a une longueur inattendue
  AB_CHANGED,      // plan de tonte : le bloc lu n'est plus celui que la page a affiché
  AB_FORMAT,       // plan de tonte : le bloc lu ne se laisse pas reconstruire (forme inattendue)
  AB_GUARD,        // bloquée par le garde-fou (ne devrait jamais arriver)
};
const char* setOutcomeKey(SetOutcome o);       // clé stable pour l'API : pending | verified | mismatch | …
const char* setOutcomeLabel(SetOutcome o);     // libellé français
const char* setAbortLabel(SetAbort a);

struct SettingResult {
  SetOutcome outcome = SET_NONE;
  SetAbort   abort = AB_NONE;
  uint8_t    service = 0;      // service de la trame en cause (0x21 / 0x29, ou 0x20 / 0x28 pour une lecture)
  uint8_t    code = 0;         // code du refus (7F xx <code>)
  uint16_t   index = 0;        // index en cause
  uint32_t   ms = 0;           // horodatage du résultat
};
struct SettingsState {
  bool          enabled = false;                 // IMOW_ENABLE_SETTINGS_WRITE
  bool          busy = false;                    // une écriture est en cours
  SettingResult result[setting::COUNT];
};

struct SessionDiag {
  SessState state = SS_IDLE;
  uint32_t txFrames = 0;         // trames émises
  uint32_t rxFrames = 0;         // trames valides reçues de la tondeuse
  uint32_t checksumErrors = 0;
  uint32_t timeouts = 0;         // requêtes restées sans réponse
  uint32_t nacks = 0;            // refus 7F reçus
  uint32_t unexpected = 0;       // trames reçues sans requête en attente, ou qui ne lui correspondent pas
  uint32_t opens = 0;            // ouvertures de session tentées (StartSession 01 émis)
  uint32_t sessions = 0;         // sessions menées jusqu'au cycle
  uint32_t cycles = 0;           // cycles de lecture terminés
  uint32_t upSinceMs = 0;        // horodatage de l'entrée en cycle
  uint32_t lastRxMs = 0;
  bool     everRx = false;
  uint8_t  lastNackService = 0, lastNackCode = 0;
  uint8_t  splitGroups = 0;      // bit g : la lecture groupée g a été refusée, ses index sont lus un par un
  uint8_t  badIndexCount = 0;    // index refusés individuellement (ne sont plus demandés)
  uint8_t  refusedWrites = 0;    // écritures bloquées par le garde-fou (fichier d'identité fautif)
  // dernière action 0x51
  uint8_t       actionIndex = 0;       // 1 = StartMow, 2/3 = GoHome
  ActionOutcome actionOutcome = ACT_NONE;
  uint8_t       actionCode = 0;        // code du refus (7F 51 xx)
  uint32_t      actionMs = 0;
  // mode écoute seule
  uint32_t moduleFrames = 0;     // trames du module d'origine entendues (ligne B)
  uint32_t keysChecked = 0, keysOk = 0;   // couples seed/clé observés et conformes à l'algorithme
};

// Met en forme une trame pour le journal : « TX 02 05 10 60 00 01 87  note ».
// maskOff/maskLen : plage du payload à remplacer par « ** » (code PIN) ; le
// checksum est alors masqué aussi. Renvoie la longueur écrite.
size_t formatFrame(char* out, size_t cap, const char* tag, uint8_t dest, uint8_t src,
                   uint8_t service, const uint8_t* payload, size_t len,
                   int maskOff, size_t maskLen, const char* note);

// Plage à masquer dans une REQUÊTE qui écrit le code PIN (jamais émise par la
// passerelle, mais le module d'origine peut le faire). false si rien à masquer.
bool pinMaskRequest(uint8_t service, const uint8_t* payload, size_t len, int& off, size_t& mlen);
// Plage à masquer dans la RÉPONSE à une lecture 0x28. reqIdx = nullptr si la
// requête est inconnue (tout le payload est alors masqué, par prudence).
bool pinMaskResponse(uint8_t reqService, const uint16_t* reqIdx, size_t n,
                     size_t respLen, int& off, size_t& mlen);

class Session {
public:
  Session(SessionPort& port, const SessionConfig& cfg) : _port(port), _cfg(cfg) {
    _settings.enabled = cfg.settingsWrite;
  }

  // Le bloc d'identité (pointeurs conservés : les données doivent rester valides).
  void setIdentity(const IdentField* fields, size_t count) { _ident = fields; _identCount = count; }
  // Dernier bloc GPS à écrire dans la tondeuse (recopié).
  void setGpsBlock(const GpsBlock& b) { _gps = b; }

  void tick(uint32_t nowMs);                         // à appeler en boucle
  void onFrame(const Frame& f, uint32_t nowMs);      // trame valide reçue
  void onChecksumError(uint32_t nowMs);              // trame reçue avec un checksum faux

  // Actions 0x51. Refusées tant que la configuration ne les autorise pas.
  CmdStatus cmdGoHome();
  CmdStatus cmdStartMow(uint16_t minutes, uint8_t startPoint);
  // Mise à l'heure (Evt_SetRtc du module d'origine) : heure LOCALE, année sur deux chiffres.
  // Trame 22 01 AA MM JJ hh mm ss. Émise une seule fois, jamais réémise.
  CmdStatus cmdSetRtc(uint8_t yy, uint8_t mo, uint8_t dd, uint8_t hh, uint8_t mi, uint8_t ss);
  // Écriture d'un réglage de la liste blanche. Une seule à la fois. Déroulé :
  // lecture préalable de l'index (valeur de départ des champs de bits et du
  // plan), écriture, relecture et comparaison. Jamais de réémission. Le résultat
  // se lit dans settings(). Si CMD_BAD_ARG, lastSettingError() donne le motif.
  CmdStatus cmdSetting(const setting::Request& r, uint32_t nowMs);
  const char* lastSettingError() const { return _setError; }
  const SettingsState& settings() const { return _settings; }
  // Force la réouverture de la session (diagnostic).
  void reopen(uint32_t nowMs, const char* why);

  void setFrameLog(uint8_t level) { _cfg.frameLog = level > 2 ? 2 : level; }
  uint8_t frameLog() const { return _cfg.frameLog; }
  const SessionConfig& config() const { return _cfg; }

  const MowerData&   data() const { return _data; }
  const SessionDiag& diag() const { return _diag; }
  bool up() const { return _diag.state == SS_UP; }

private:
  enum ReqKind : uint8_t { RK_NONE, RK_START1, RK_SEED, RK_KEY, RK_START2, RK_IDENT,
                           RK_READ, RK_WRITE, RK_ACTION,
                           RK_SET_READ,     // réglage : lecture préalable ou relecture
                           RK_SET_WRITE,    // réglage : écriture (jamais réémise)
                           RK_SLEEP,        // lecture de SleepCtrl (service 0x58, index 00)
                           RK_RTC };        // mise à l'heure (service 0x22)
  struct Request {
    ReqKind  kind = RK_NONE;
    uint8_t  service = 0;
    uint8_t  n = 0;                   // lectures : nombre d'index
    uint16_t idx[MAX_GROUP];          // lectures : index ; écritures : idx[0]
    int8_t   group = -1;              // lecture groupée : n° du groupe, sinon -1
    bool     known = false;           // requête « connue pour marcher » (cycle du module d'origine)
    bool     logged = false;          // la trame émise a été journalisée
    uint8_t  payload[MAX_PAYLOAD];
    size_t   plen = 0;
  };
  enum StepType : uint8_t { ST_READ_ONE, ST_READ_GROUP, ST_WRITE_MODEM, ST_WRITE_GPS, ST_SLEEPCTRL };
  int16_t _sleepCtrl = -1;            // dernière valeur de SleepCtrl lue (-1 = inconnue)
  struct Step { uint8_t type; uint8_t service; uint16_t index; int8_t group; };
  struct BadIndex { uint8_t region; uint16_t index; };
  struct PendingAction { uint8_t index8; uint8_t data[4]; uint8_t len; };
  enum JobPhase : uint8_t { JP_PREREAD, JP_WRITE, JP_VERIFY };
  struct SetJob {
    bool             active = false;
    setting::Request req;
    const setting::Def* def = nullptr;
    uint8_t          step = 0;        // trame d'écriture en cours (points de départ : 0..2)
    JobPhase         phase = JP_PREREAD;
    uint8_t          data[112];       // valeur à écrire pour l'étape en cours
    uint8_t          len = 0;
    bool             ackUnreadable = false;   // réponse à l'écriture reçue avec un checksum faux
  };

  void enter(SessState s, uint32_t now);
  void logf(const char* fmt, ...)
#if defined(__GNUC__)
      __attribute__((format(printf, 2, 3)))
#endif
      ;
  bool wantFrameLog(ReqKind k) const;
  void send(uint32_t now, const char* note);          // émet _req
  void sendSimple(ReqKind k, uint8_t service, const uint8_t* pl, size_t len, uint32_t now, const char* note);
  bool sendWrite(ReqKind k, uint16_t index, const uint8_t* data, size_t len, bool known, uint32_t now);
  void sendRead(uint8_t service, const uint16_t* idx, size_t n, int8_t group, bool known, uint32_t now);
  void sendAction(const PendingAction& a, uint32_t now);
  bool runJob(uint32_t now);                          // émet la trame suivante du réglage en cours
  void jobRead(const Frame& f, bool nack, uint32_t now);
  void jobWritten(bool nack, uint32_t now);
  void jobFinish(SetOutcome o, SetAbort why, uint8_t service, uint16_t index, uint8_t code, uint32_t now);
  void buildCycle(uint32_t now);
  void addGroup(int g);
  void addStep(uint8_t type, uint8_t service, uint16_t index, int8_t group);
  bool runStep(uint32_t now);                         // true si une trame est partie
  bool isBad(uint8_t region, uint16_t index) const;
  void markBad(uint8_t region, uint16_t index);
  const uint8_t* identValue(uint16_t index, uint8_t wantLen) const;
  void handleRead(const Frame& f, bool nack, uint32_t now);
  void fail(uint32_t now, const char* why);           // échec d'ouverture -> temporisation puis nouvel essai

  SessionPort&  _port;
  SessionConfig _cfg;
  MowerData     _data;
  SessionDiag   _diag;
  GpsBlock      _gps;

  const IdentField* _ident = nullptr;
  size_t   _identCount = 0;
  size_t   _identPos = 0;

  Request  _req;
  bool     _pending = false;
  uint32_t _reqT = 0;                 // émission de la requête en attente
  uint32_t _gapT = 0;                 // dernière réponse reçue
  uint32_t _stT = 0;                  // entrée dans l'état courant
  uint8_t  _retries = 0;              // réémissions après checksum faux
  uint32_t _silentOpens = 0;          // StartSession 01 consécutifs restés sans réponse
  uint8_t  _knownNacks = 0;           // refus consécutifs de requêtes « connues pour marcher »

  static constexpr size_t MAX_STEPS = 64;
  Step     _steps[MAX_STEPS];
  size_t   _stepCount = 0, _stepPos = 0;
  uint32_t _cycleStart = 0;
  bool     _cycleRunning = false;
  uint32_t _cyclesThisSession = 0;

  static constexpr int GROUPS = 3;
  bool     _groupDue[GROUPS] = {true, true, true};
  uint32_t _groupT[GROUPS] = {0, 0, 0};
  bool     _gpsDue = true;
  uint32_t _gpsT = 0;

  static constexpr size_t MAX_BAD = 24;
  BadIndex _bad[MAX_BAD];

  static constexpr size_t MAX_ACTIONS = 2;
  PendingAction _actions[MAX_ACTIONS];
  size_t   _actionCount = 0;
  bool     _rtcPending = false;       // une mise à l'heure attend d'être émise
  uint8_t  _rtcData[6] = {0};

  SetJob        _job;
  SettingsState _settings;
  const char*   _setError = "";
};

// ----------------------------------------------------------------------------
//  Mode écoute seule : la passerelle n'émet rien. Elle journalise ce qu'elle
//  entend et, si elle entend aussi le module d'origine (ligne B), apparie
//  requêtes et réponses pour décoder les valeurs et vérifier le seed-key.
// ----------------------------------------------------------------------------
class PassiveTracker {
public:
  PassiveTracker(SessionPort& port, uint8_t frameLog) : _port(port), _level(frameLog) { _diag.state = SS_LISTEN; }

  void onModuleFrame(const Frame& f, uint32_t nowMs);   // trame entendue sur la ligne du module (10 60 …)
  void onMowerFrame(const Frame& f, uint32_t nowMs);    // trame entendue sur la ligne de la tondeuse (60 10 …)
  void onChecksumError(bool moduleLine);

  void setFrameLog(uint8_t level) { _level = level > 2 ? 2 : level; }
  uint8_t frameLog() const { return _level; }
  const MowerData&   data() const { return _data; }
  const SessionDiag& diag() const { return _diag; }

private:
  struct Heard { uint8_t service; uint8_t payload[MAX_PAYLOAD]; size_t len; };
  void logFrame(const char* tag, const Frame& f, int maskOff, size_t maskLen, const char* note, bool important);

  SessionPort& _port;
  uint8_t      _level;
  MowerData    _data;
  SessionDiag  _diag;
  static constexpr size_t QUEUE = 4;
  Heard    _q[QUEUE];
  size_t   _qHead = 0, _qCount = 0;
  bool     _haveSeed = false;
  uint32_t _seed = 0;
  uint32_t _verbose = 0;            // trames restant à journaliser au niveau 1 après une ouverture
};

} // namespace imow
