// ============================================================================
//  Espion UART iMOW — ESP32-S3  (analyseur logique logiciel, via navigateur)
//
//  - écoute les deux fils du bus COM (RX seulement)
//  - décode les trames en direct (resynchronisation sur STX + checksum)
//  - page web : table live, sélecteur de débit, compteurs CK OK/KO, marqueurs
//  - (option) mode sonde active : balayage ReadParam en lecture, non destructif
//
//  Trame : STX(02) | LEN(n+4) | DEST | SRC | SVC | PAYLOAD[n] | CKS
//          (tondeuse = 0x10, module = 0x60 ; ligne A = tondeuse, ligne B = module)
//          CKS = ~(somme des octets précédents) & 0xFF
// ============================================================================
#include <Arduino.h>
#include <WiFi.h>
#include <WebServer.h>
#include "config.h"

// ----------------------------------------------------------------------------
static HardwareSerial UartA(1);
static HardwareSerial UartB(2);
static WebServer      server(80);
static uint32_t       g_baud = START_BAUD;

// ---- compteurs (remis à zéro à chaque changement de débit) ----
static uint32_t g_okA = 0, g_koA = 0, g_okB = 0, g_koB = 0;

// ---- octets bruts reçus (indépendant du framing : sert au test du lien NAV,
//      dont le format de trame est inconnu) ----
static const int RAW_SIZE = 32;
struct Raw {
  uint32_t total = 0;
  uint8_t  last[RAW_SIZE];
  int      head = 0;
  void add(uint8_t b) { last[head] = b; head = (head + 1) % RAW_SIZE; total++; }
  void reset() { total = 0; head = 0; }
};
static Raw g_rawA, g_rawB;

// ---- journal circulaire de trames décodées ----
struct Entry {
  uint32_t ms;
  uint8_t  dir;        // 0 = ligne A, 1 = ligne B, 2 = marqueur
  uint8_t  addr, seq, service, len;
  uint8_t  payload[48];
  bool     ck;
  char     note[32];   // pour les marqueurs
};
static const int LOG_SIZE = 120;
static Entry  g_log[LOG_SIZE];
static int    g_head = 0;      // prochain index à écrire
static uint32_t g_count = 0;   // total inséré

static void pushEntry(const Entry& e) {
  g_log[g_head] = e;
  g_head = (g_head + 1) % LOG_SIZE;
  g_count++;
}

static void addMarker(const char* txt) {
  Entry e = {};
  e.ms = millis();
  e.dir = 2;
  strncpy(e.note, txt, sizeof(e.note) - 1);
  for (char* c = e.note; *c; c++)           // JSON-safe : pas de " ni \ ni ctrl
    if (*c == '"' || *c == '\\' || *c < 0x20) *c = ' ';
  pushEntry(e);
  Serial.printf("%lu M %s\n", (unsigned long)e.ms, e.note);
}

static uint8_t checksum(const uint8_t* b, size_t n) {
  uint8_t s = 0;
  for (size_t i = 0; i < n; i++) s += b[i];
  return (uint8_t)(~s);
}

// ----------------------------------------------------------------------------
//  Décodeur resynchronisant, par direction
// ----------------------------------------------------------------------------
struct Decoder {
  uint8_t buf[512];
  size_t  n = 0;
  uint8_t dir;
  uint32_t* ok;
  uint32_t* ko;

  void feed(uint8_t b) {
    if (n < sizeof(buf)) buf[n++] = b;
    else { memmove(buf, buf + 1, --n); buf[n++] = b; }  // glisse si plein
    extract();
  }

  void extract() {
    // Resync tolérant : un faux STX (ou un STX suivi d'un LEN élevé incomplet)
    // ne doit jamais masquer une trame valide située plus loin dans le tampon.
    size_t i = 0, consumedTo = 0;
    long   firstIncomplete = -1;             // plus ancien candidat encore possible
    while (i < n) {
      if (buf[i] != 0x02) { i++; continue; }          // cherche un STX
      if (n - i < 2) { if (firstIncomplete < 0) firstIncomplete = (long)i; break; }
      uint8_t len = buf[i + 1];              // LEN = n_payload + 4
      if (len < 4 || len > 254) { i++; continue; }
      size_t frameLen = 2 + len;             // STX + LEN + len octets
      if (n - i < frameLen) {                // incomplet : on retient mais on
        if (firstIncomplete < 0) firstIncomplete = (long)i;  // CONTINUE à chercher
        i++; continue;                       // une trame complète plus loin
      }
      uint8_t rxck = buf[i + frameLen - 1];
      uint8_t cack = checksum(buf + i, frameLen - 1);
      if (rxck == cack) {
        emit(buf + i, frameLen);
        (*ok)++;
        i += frameLen; consumedTo = i;       // consomme la trame
        firstIncomplete = -1;                // oublie les faux candidats antérieurs
      } else {
        (*ko)++;
        i++;                                 // faux STX : on avance d'un octet
      }
    }
    // conserve à partir du plus ancien candidat encore possible, sinon jette
    size_t keep = firstIncomplete >= 0 ? (size_t)firstIncomplete
                                       : (consumedTo ? consumedTo : i);
    if (keep > n) keep = n;
    if (keep > 0) { memmove(buf, buf + keep, n - keep); n -= keep; }
  }

  void emit(const uint8_t* f, size_t flen) {
    Entry e = {};
    e.ms = millis();
    e.dir = dir;
    e.addr = f[2];
    e.seq = f[3];
    e.service = f[4];
    size_t pl = flen - 6;
    e.len = pl;
    size_t cp = pl > sizeof(e.payload) ? sizeof(e.payload) : pl;
    memcpy(e.payload, f + 5, cp);
    e.ck = true;
    pushEntry(e);
    // journal complet sur le port USB (la page web ne garde que les 120 dernières)
    Serial.printf("%lu %c", (unsigned long)e.ms, dir == 0 ? 'A' : 'B');
    for (size_t k = 0; k < flen; k++) Serial.printf(" %02x", f[k]);
    Serial.print("\n");
  }
};
static Decoder decA, decB;

// ----------------------------------------------------------------------------
//  Débit (re-init des deux UART)
// ----------------------------------------------------------------------------
static void applyBaud(uint32_t baud) {
  g_baud = baud;
  UartA.begin(baud, SERIAL_8N1, LINE_A_RX_PIN, -1);
  if (LINE_B_RX_PIN >= 0) UartB.begin(baud, SERIAL_8N1, LINE_B_RX_PIN, -1);
  g_okA = g_koA = g_okB = g_koB = 0;
  g_rawA.reset(); g_rawB.reset();
  decA.n = decB.n = 0;
  char m[32]; snprintf(m, sizeof(m), "baud -> %lu", (unsigned long)baud);
  addMarker(m);
}

// ----------------------------------------------------------------------------
//  Page web
// ----------------------------------------------------------------------------
static const char PAGE[] PROGMEM = R"HTML(<!doctype html><html lang="fr"><head>
<meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1">
<title>Espion iMOW</title><style>
body{font:14px system-ui,sans-serif;margin:0;background:#0f1115;color:#e6e6e6}
header{padding:10px 14px;background:#161a22;position:sticky;top:0;border-bottom:1px solid #2a2f3a}
h1{font-size:16px;margin:0 0 6px}
button{background:#232936;color:#e6e6e6;border:1px solid #39414f;border-radius:6px;padding:6px 10px;margin:2px;cursor:pointer}
button.on{background:#2d6cdf;border-color:#2d6cdf}
input{background:#232936;color:#e6e6e6;border:1px solid #39414f;border-radius:6px;padding:6px}
table{width:100%;border-collapse:collapse;font-family:ui-monospace,monospace;font-size:13px}
th,td{padding:4px 8px;border-bottom:1px solid #222733;text-align:left;white-space:nowrap}
tr.a{background:#0f141c}tr.b{background:#141017}tr.m{background:#1b2410;color:#9ad17a}
.ck{color:#6ee77a}.svc{color:#7fb2ff}.idx{color:#ffcf6e}.pl{color:#bdbdbd}
.counts span{margin-right:14px}
</style></head><body>
<header>
<h1>Espion UART iMOW — analyseur logiciel</h1>
<div>Débit :
<span id="bauds"></span>
<span style="margin-left:14px">Marqueur : <input id="mk" placeholder="ex: j'ai cliqué Retour base"><button onclick="mark()">Insérer</button></span>
<button onclick="clr()">Vider</button>
</div>
<div class="counts" style="margin-top:6px">
 Débit actuel : <b id="cb"></b> &nbsp;|&nbsp;
 Ligne A <span class="ck" id="okA">0</span>/<span id="koA">0</span> &nbsp;
 Ligne B <span class="ck" id="okB">0</span>/<span id="koB">0</span>
 <span style="color:#889">(CK valides / invalides — le bon débit maximise les valides)</span>
</div>
<div class="counts" style="margin-top:4px;font-family:ui-monospace,monospace;font-size:12px">
 Octets bruts A : <b id="rA">0</b> <span class="pl" id="hA"></span><br>
 Octets bruts B : <b id="rB">0</b> <span class="pl" id="hB"></span>
 <span style="color:#889">(activité quel que soit le format : test du lien NAV à 230400)</span>
</div>
</header>
<table><thead><tr><th>t(ms)</th><th>sens</th><th>adr</th><th>service</th><th>index</th><th>payload</th><th>ck</th></tr></thead>
<tbody id="tb"></tbody></table>
<script>
const BAUDS=[9600,19200,38400,57600,115200,230400];let lastBaud=-1;
const SVC={0:"StartSession",1:"StopSession",2:"TesterPresent",3:"SecurityAccess",
0x20:"ReadParam",0x21:"WriteParam",0x22:"ReadParam2",0x28:"ReadBlock",0x29:"WriteBlock",
0x30:"Stat",0x38:"StatM",0x7f:"NACK",
0xa0:"↳ rép. ReadParam",0xa1:"↳ rép. WriteParam",0xa8:"↳ rép. ReadBlock",0xa9:"↳ rép. WriteBlock"};
function hx(a){return a.map(x=>x.toString(16).padStart(2,'0')).join(' ')}
function render(d){
 if(d.baud!=lastBaud){lastBaud=d.baud;paintB(d.baud);}
 document.getElementById('cb').textContent=d.baud;
 document.getElementById('okA').textContent=d.okA;document.getElementById('koA').textContent=d.koA;
 document.getElementById('okB').textContent=d.okB;document.getElementById('koB').textContent=d.koB;
 document.getElementById('rA').textContent=d.rA;document.getElementById('hA').textContent=hx(d.hA);
 document.getElementById('rB').textContent=d.rB;document.getElementById('hB').textContent=hx(d.hB);
 let tb=document.getElementById('tb');tb.innerHTML='';
 d.f.slice().reverse().forEach(e=>{
  let tr=document.createElement('tr');tr.className=e.d==0?'a':e.d==1?'b':'m';
  if(e.d==2){tr.innerHTML=`<td>${e.t}</td><td colspan=6>▶ ${e.n}</td>`;tb.appendChild(tr);return;}
  let sens=e.d==0?'A ←':'B →';
  let svc=SVC[e.s]!==undefined?SVC[e.s]:('0x'+e.s.toString(16));
  let idx='';
  if((e.s==0x20||e.s==0x21)&&e.p.length>=2){idx='0x'+((e.p[0]<<8)|e.p[1]).toString(16).padStart(4,'0');}
  tr.innerHTML=`<td>${e.t}</td><td>${sens}</td><td>${e.a.toString(16).padStart(2,'0')} ${e.q.toString(16).padStart(2,'0')}</td>`+
   `<td class=svc>${svc}</td><td class=idx>${idx}</td><td class=pl>${hx(e.p)}</td>`+
   `<td class=ck>${e.c?'OK':'--'}</td>`;
  tb.appendChild(tr);
 });
}
function tick(){fetch('/frames.json').then(r=>r.json()).then(render).catch(()=>{});}
function setBaud(b){fetch('/baud?v='+b).then(()=>{paintB(b);tick();})}
function paintB(cur){let c=document.getElementById('bauds');c.innerHTML='';
 BAUDS.forEach(b=>{let x=document.createElement('button');x.textContent=b;
  if(b==cur)x.className='on';x.onclick=()=>setBaud(b);c.appendChild(x);});}
function mark(){let t=document.getElementById('mk').value||'marqueur';
 fetch('/mark?t='+encodeURIComponent(t)).then(()=>{document.getElementById('mk').value='';tick();})}
function clr(){fetch('/clear').then(tick)}
paintB(0);setInterval(tick,700);tick();
</script></body></html>)HTML";

// ----------------------------------------------------------------------------
//  Endpoints
// ----------------------------------------------------------------------------
static void handleRoot() { server.send_P(200, "text/html", PAGE); }

static void handleFrames() {
  // construit un JSON des entrées du journal (ordre d'insertion)
  String j; j.reserve(8192);
  j += "{\"baud\":"; j += g_baud;
  j += ",\"okA\":"; j += g_okA; j += ",\"koA\":"; j += g_koA;
  j += ",\"okB\":"; j += g_okB; j += ",\"koB\":"; j += g_koB;
  // octets bruts : total + derniers octets reçus (du plus ancien au plus récent)
  const Raw* rs[2] = { &g_rawA, &g_rawB };
  const char* names[2] = { "A", "B" };
  for (int r = 0; r < 2; r++) {
    const Raw& w = *rs[r];
    j += ",\"r"; j += names[r]; j += "\":"; j += w.total;
    j += ",\"h"; j += names[r]; j += "\":[";
    int n = w.total < (uint32_t)RAW_SIZE ? (int)w.total : RAW_SIZE;
    int st = (w.head - n + RAW_SIZE) % RAW_SIZE;
    for (int k = 0; k < n; k++) { if (k) j += ','; j += w.last[(st + k) % RAW_SIZE]; }
    j += "]";
  }
  j += ",\"f\":[";
  int cnt = g_count < LOG_SIZE ? g_count : LOG_SIZE;
  int start = (g_head - cnt + LOG_SIZE) % LOG_SIZE;
  for (int k = 0; k < cnt; k++) {
    const Entry& e = g_log[(start + k) % LOG_SIZE];
    if (k) j += ',';
    j += "{\"t\":"; j += e.ms; j += ",\"d\":"; j += e.dir;
    if (e.dir == 2) {
      j += ",\"n\":\""; j += e.note; j += "\"}";
      continue;
    }
    j += ",\"a\":"; j += e.addr; j += ",\"q\":"; j += e.seq; j += ",\"s\":"; j += e.service; j += ",\"c\":"; j += (e.ck ? 1 : 0);
    j += ",\"p\":[";
    for (int p = 0; p < e.len && p < 48; p++) { if (p) j += ','; j += e.payload[p]; }
    j += "]}";
  }
  j += "]}";
  server.send(200, "application/json", j);
}

static void handleBaud() {
  if (server.hasArg("v")) applyBaud(server.arg("v").toInt());
  server.send(200, "text/plain", "ok");
}
static void handleMark() {
  String t = server.hasArg("t") ? server.arg("t") : "marqueur";
  addMarker(t.c_str());
  server.send(200, "text/plain", "ok");
}
static void handleClear() {
  g_head = 0; g_count = 0;
  server.send(200, "text/plain", "ok");
}

#if PROBE_ENABLED
// Mode sonde : ESP maître, balaie ReadParam (service 0x20) en lecture seule.
static void sendRead(uint16_t idx) {
  uint8_t f[8]; size_t p = 0;
  // octets [2][3] = 10 60, comme le module d'origine (capture 2026-12-18)
  f[p++] = 0x02; f[p++] = 2 + 4; f[p++] = 0x10; f[p++] = 0x60;
  f[p++] = 0x20; f[p++] = idx >> 8; f[p++] = idx & 0xFF;
  f[p] = checksum(f, p); p++;
  UartA.write(f, p);           // nécessite PROBE_TX_PIN câblé vers la tondeuse
}
static void handleScan() {
  uint16_t from = server.hasArg("from") ? server.arg("from").toInt() : 0;
  uint16_t to   = server.hasArg("to")   ? server.arg("to").toInt()   : 0x100;
  char m[32]; snprintf(m, sizeof(m), "scan %u..%u", from, to); addMarker(m);
  for (uint16_t i = from; i < to; i++) { sendRead(i); delay(40); server.handleClient(); }
  server.send(200, "text/plain", "scan done");
}
#endif

// ----------------------------------------------------------------------------
void setup() {
  Serial.begin(921600);   // rapide : le journal USB doit suivre les deux sens du bus
  delay(300);
  Serial.println("\n=== Espion UART iMOW ===");

  decA.dir = 0; decA.ok = &g_okA; decA.ko = &g_koA;
  decB.dir = 1; decB.ok = &g_okB; decB.ko = &g_koB;

  // tampons RX agrandis : à 230400 bauds, 256 octets (défaut) = 11 ms seulement,
  // or la page web peut bloquer la boucle plus longtemps
  UartA.setRxBufferSize(4096);
  UartB.setRxBufferSize(4096);

  // mode sonde : UART A avec TX activé ; sinon RX seul
#if PROBE_ENABLED
  UartA.begin(g_baud, SERIAL_8N1, LINE_A_RX_PIN, PROBE_TX_PIN);
#else
  UartA.begin(g_baud, SERIAL_8N1, LINE_A_RX_PIN, -1);
#endif
  if (LINE_B_RX_PIN >= 0) UartB.begin(g_baud, SERIAL_8N1, LINE_B_RX_PIN, -1);

  WiFi.mode(WIFI_STA);
  WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
  Serial.print("WiFi");
  uint32_t t0 = millis();
  while (WiFi.status() != WL_CONNECTED && millis() - t0 < 20000) { delay(300); Serial.print("."); }
  Serial.println();
  if (WiFi.status() == WL_CONNECTED)
    Serial.printf("Ouvre http://%s/\n", WiFi.localIP().toString().c_str());
  else
    Serial.println("WiFi KO — vérifie config.h");

  server.on("/", handleRoot);
  server.on("/frames.json", handleFrames);
  server.on("/baud", handleBaud);
  server.on("/mark", handleMark);
  server.on("/clear", handleClear);
#if PROBE_ENABLED
  server.on("/scan", handleScan);
#endif
  server.begin();

  addMarker("demarrage");
}

void loop() {
  server.handleClient();
  while (UartA.available()) { uint8_t b = UartA.read(); g_rawA.add(b); decA.feed(b); }
  if (LINE_B_RX_PIN >= 0)
    while (UartB.available()) { uint8_t b = UartB.read(); g_rawB.add(b); decB.feed(b); }
}
