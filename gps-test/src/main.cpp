// ============================================================================
//  Banc de test GPS (+ boussole optionnelle) — ESP32-S3
//  Testable SANS la tondeuse. Lit le GPS (NMEA), sert une page web avec
//  fond OpenStreetMap, position live, cap, satellites, vitesse.
//  Rappel : la trame RMC donne le CAP quand on bouge → le GPS seul suffit
//  pour position + cap. La boussole (USE_COMPASS=1) n'aide qu'à l'arrêt.
// ============================================================================
#include <Arduino.h>
#include <WiFi.h>
#include <WebServer.h>
#if USE_COMPASS
  #include <Wire.h>
#endif
#include "config.h"

static HardwareSerial GpsSerial(GPS_UART_NUM);
static uint32_t gpsBaud = GPS_BAUD;   // débit réellement utilisé (fixé après autobaud)
static WebServer server(80);

// ---- état GPS ----
struct Gps {
  bool   valid=false;
  double lat=0, lon=0;
  float  altitude=0, hdop=0, speed_kmh=0, course=0;
  int    sats=0, fixq=0;
  uint32_t lastFix=0;
} gps;

// ---- boussole ----
#if USE_COMPASS
float gHeading=0; bool gCal=false;
int16_t cxMin=32767,cxMax=-32768,cyMin=32767,cyMax=-32768,cxOff=0,cyOff=0;
#endif

// ---------------------------------------------------------------------------
//  Parseur NMEA (RMC + GGA) avec contrôle de checksum
// ---------------------------------------------------------------------------
static bool nmeaChecksum(const char* s){ // s commence après '$', finit avant '*'
  const char* star = strchr(s,'*'); if(!star) return false;
  uint8_t c=0; for(const char* p=s; p<star; p++) c^=(uint8_t)*p;
  uint8_t ref=(uint8_t)strtol(star+1,nullptr,16);
  return c==ref;
}
static double nmeaCoord(const String& v,const String& hemi){
  if(v.length()<4) return 0;
  int dot=v.indexOf('.'); int degLen=(dot>4)?3:2;   // lon dddmm. (dot=5) / lat ddmm. (dot=4)
  double deg=v.substring(0,degLen).toDouble();
  double min=v.substring(degLen).toDouble();
  double d=deg+min/60.0;
  if(hemi=="S"||hemi=="W") d=-d;
  return d;
}
static int split(const String& line,String out[],int maxN){
  int n=0,start=0;
  for(int i=0;i<=line.length() && n<maxN;i++){
    if(i==line.length()||line[i]==','||line[i]=='*'){ out[n++]=line.substring(start,i); start=i+1; }
  }
  return n;
}
static void parseLine(const String& raw){
  if(raw.length()<7 || raw[0]!='$') return;
  if(!nmeaChecksum(raw.c_str()+1)) return;
  String f[25]; int n=split(raw,f,25);
  const String& t=f[0];
  if(t.endsWith("RMC") && n>=10){
    bool ok=(f[2]=="A");
    gps.valid=ok;
    if(ok){
      gps.lat=nmeaCoord(f[3],f[4]);
      gps.lon=nmeaCoord(f[5],f[6]);
      gps.speed_kmh=f[7].toFloat()*1.852f;      // noeuds -> km/h
      gps.course=f[8].toFloat();                 // cap sol
      gps.lastFix=millis();
    }
  } else if(t.endsWith("GGA") && n>=10){
    gps.fixq=f[6].toInt();
    gps.sats=f[7].toInt();
    gps.hdop=f[8].toFloat();
    gps.altitude=f[9].toFloat();
  }
}

// ---------------------------------------------------------------------------
//  Boussole QMC5883L (optionnelle)
// ---------------------------------------------------------------------------
#if USE_COMPASS
static void qmcWrite(uint8_t reg,uint8_t val){
  Wire.beginTransmission(QMC5883_ADDR); Wire.write(reg); Wire.write(val); Wire.endTransmission();
}
static void compassInit(){
  Wire.begin(I2C_SDA_PIN,I2C_SCL_PIN);
  qmcWrite(0x0B,0x01);        // SET/RESET period
  qmcWrite(0x09,0x1D);        // continu, 200Hz, 8G, OSR512
}
static void compassRead(){
  Wire.beginTransmission(QMC5883_ADDR); Wire.write(0x00); Wire.endTransmission(false);
  if(Wire.requestFrom(QMC5883_ADDR,6)!=6) return;
  // Lire octet par octet : l'ordre d'évaluation de a|b<<8 n'est pas garanti en C++.
  uint8_t xl=Wire.read(),xh=Wire.read(),yl=Wire.read(),yh=Wire.read(); Wire.read();Wire.read();
  int16_t x=(int16_t)(xl|(xh<<8));
  int16_t y=(int16_t)(yl|(yh<<8));
  if(gCal){
    cxMin=min(cxMin,x);cxMax=max(cxMax,x);cyMin=min(cyMin,y);cyMax=max(cyMax,y);
    cxOff=(cxMin+cxMax)/2; cyOff=(cyMin+cyMax)/2;
  }
  float h=atan2f((float)(y-cyOff),(float)(x-cxOff))*180.0f/PI + MAG_DECLINATION;
  while(h<0)h+=360; while(h>=360)h-=360;
  gHeading=h;
}
#endif

// ---------------------------------------------------------------------------
//  Init u-blox (UBX) : réduit le NMEA à GGA+RMC, passe à GPS_RATE_HZ, active SBAS
//  Messages de config en RAM -> ré-appliqués à chaque démarrage. Compatible M8N/M9N.
// ---------------------------------------------------------------------------
#if UBX_CONFIG
static void sendUBX(uint8_t cls,uint8_t id,const uint8_t* p,uint16_t len){
  uint8_t h[6]={0xB5,0x62,cls,id,(uint8_t)(len&0xff),(uint8_t)(len>>8)};
  uint8_t a=0,b=0;
  for(int i=2;i<6;i++){a+=h[i];b+=a;}
  for(uint16_t i=0;i<len;i++){a+=p[i];b+=a;}
  GpsSerial.write(h,6); if(len) GpsSerial.write(p,len);
  uint8_t ck[2]={a,b}; GpsSerial.write(ck,2);
}
static void setNmeaRate(uint8_t nmeaId,uint8_t rate){ uint8_t p[3]={0xF0,nmeaId,rate}; sendUBX(0x06,0x01,p,3); }
// CFG-PRT : sur le port UART, sortie NMEA uniquement (coupe le flot UBX du mode drone).
//  Entrée UBX+NMEA conservée pour pouvoir continuer à configurer le module.
static void setPortNmeaOut(){
  uint32_t br=gpsBaud;
  uint8_t p[20]={
    0x01, 0x00, 0x00,0x00,                 // portID=UART1, reserved, txReady
    0xD0,0x08,0x00,0x00,                   // mode = 8N1
    (uint8_t)(br),(uint8_t)(br>>8),(uint8_t)(br>>16),(uint8_t)(br>>24), // baudRate (inchangé)
    0x03,0x00,                             // inProtoMask = UBX + NMEA
    0x02,0x00,                             // outProtoMask = NMEA seul
    0x00,0x00, 0x00,0x00                   // flags, reserved
  };
  sendUBX(0x06,0x00,p,20);
}
static void applyUbxConfig(){
  delay(600);                                // laisse le GPS démarrer
  setPortNmeaOut(); delay(100);              // coupe l'UBX, ne garde que le NMEA
  setNmeaRate(0x01,0); setNmeaRate(0x02,0);  // GLL, GSA off
  setNmeaRate(0x03,0); setNmeaRate(0x05,0);  // GSV, VTG off
  setNmeaRate(0x00,1); setNmeaRate(0x04,1);  // GGA, RMC on  (tiennent dans 9600 à 5 Hz)
  uint16_t ms=1000/GPS_RATE_HZ;              // CFG-RATE
  uint8_t rate[6]={(uint8_t)(ms&0xff),(uint8_t)(ms>>8),1,0,1,0}; sendUBX(0x06,0x08,rate,6);
  uint8_t sbas[8]={0x01,0x03,3,0,0,0,0,0};   // CFG-SBAS : activé, usage range+diff
  sendUBX(0x06,0x16,sbas,8);
}
#endif

// ---------------------------------------------------------------------------
//  Détection automatique du débit GPS.
//  Un M80/u-blox qui sort d'un drone n'est pas forcément à 9600 : on teste
//  chaque vitesse, on compte les sync UBX (0xB5 0x62) et les '$' NMEA, et on
//  garde celle qui donne de vraies trames. Évite de reflasher pour chaque essai.
// ---------------------------------------------------------------------------
#if GPS_AUTOBAUD
static const uint32_t BAUDS[] = {9600, 38400, 57600, 115200, 230400};
static uint32_t autoBaud(){
  uint32_t best=0; int bestScore=0;
  for(uint8_t i=0;i<sizeof(BAUDS)/sizeof(BAUDS[0]);i++){
    uint32_t b=BAUDS[i];
    GpsSerial.begin(b, SERIAL_8N1, GPS_RX_PIN, GPS_TX_PIN);
    delay(120); while(GpsSerial.available()) GpsSerial.read();   // purge
    uint32_t t0=millis(); int ubx=0,nmea=0,prev=-1,n=0;
    while(millis()-t0<350){
      while(GpsSerial.available()){
        int c=GpsSerial.read(); n++;
        if(prev==0xB5 && c==0x62) ubx++;
        if(c=='$') nmea++;
        prev=c;
      }
    }
    int score=ubx*4 + nmea*4;
    Serial.printf("  %6lu bauds : %4d octets, %2d UBX, %2d NMEA\n",(unsigned long)b,n,ubx,nmea);
    if(score>bestScore){bestScore=score;best=b;}
  }
  return bestScore>0 ? best : 0;
}
#endif

// ---------------------------------------------------------------------------
//  Page web
// ---------------------------------------------------------------------------
static const char PAGE[] PROGMEM = R"HTML(<!doctype html><html lang="fr"><head>
<meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1,viewport-fit=cover">
<title>Test GPS iMOW</title>
<link rel="stylesheet" href="https://cdnjs.cloudflare.com/ajax/libs/leaflet/1.9.4/leaflet.min.css">
<script src="https://cdnjs.cloudflare.com/ajax/libs/leaflet/1.9.4/leaflet.min.js"></script>
<style>
:root{--card:#191d25;--edge:#2a303b;--ink:#eef1f6;--ink2:#9aa4b2;--ink3:#6b7482;--accent:#338ced;--good:#0aac23;--warn:#fbb315;--crit:#dc3c3d}
*{box-sizing:border-box}body{margin:0;font:15px system-ui,sans-serif;color:var(--ink);background:#0e1014;
 padding:max(12px,env(safe-area-inset-top)) 12px calc(14px + env(safe-area-inset-bottom))}
.wrap{max-width:480px;margin:0 auto}
h1{font-size:18px;margin:4px 2px 12px;display:flex;align-items:center;gap:8px}
.fix{font-size:12px;padding:3px 9px;border-radius:999px;border:1px solid var(--edge);color:var(--ink3)}
.fix.ok{color:var(--good);border-color:#1d5a2a}.fix.no{color:var(--warn)}
#map{height:300px;border-radius:16px;overflow:hidden;background:#0e1a12;border:1px solid #1d3a24}
.leaflet-container{background:#0e1a12}
.grid{display:grid;grid-template-columns:1fr 1fr 1fr;gap:9px;margin:12px 0}
.tile{background:var(--card);border:1px solid var(--edge);border-radius:14px;padding:11px 12px}
.tile .k{font-size:11px;color:var(--ink2)}
.tile .v{font-size:19px;font-weight:700;margin-top:5px}
.tile .v small{font-size:11px;color:var(--ink3);font-weight:500}
button{background:#232936;color:var(--ink);border:1px solid var(--edge);border-radius:10px;padding:9px 14px;font-weight:600}
button.on{background:var(--accent);border-color:var(--accent);color:#fff}
.note{font-size:12px;color:var(--ink3);margin:10px 2px;line-height:1.5}
.arrow{transition:transform .4s}
</style></head><body><div class="wrap">
<h1>Test GPS <span id="fix" class="fix no">pas de fix</span></h1>
<div id="map"></div>
<div id="mapNote" class="note" style="display:none">Fond OSM indisponible (pas d'accès Internet sur le téléphone).</div>
<div class="grid">
 <div class="tile"><div class="k">Satellites</div><div class="v" id="sats">—</div></div>
 <div class="tile"><div class="k">Précision</div><div class="v" id="hdop">—<small> HDOP</small></div></div>
 <div class="tile"><div class="k">Cap</div><div class="v" id="course">—<small>°</small></div></div>
 <div class="tile"><div class="k">Vitesse</div><div class="v" id="spd">—<small> km/h</small></div></div>
 <div class="tile"><div class="k">Altitude</div><div class="v" id="alt">—<small> m</small></div></div>
 <div class="tile"><div class="k">Source cap</div><div class="v" id="hsrc" style="font-size:14px">—</div></div>
</div>
<div style="display:flex;gap:9px;align-items:center" id="calbox"></div>
<div class="note" id="latlon">En attente de position…</div>
<div class="note">Astuce : la position peut mettre 30 s à 2 min à se fixer en extérieur, ciel dégagé. Le cap vient du GPS dès que tu bouges (&gt; 2 km/h).</div>
</div>
<script>
let map,marker,track,trackPts=[],fitDone=false,tilesOk=false,hasCompass=false;
function mkArrow(deg){return L.divIcon({className:'',iconSize:[30,30],iconAnchor:[15,15],
 html:`<svg class="arrow" width="30" height="30" viewBox="0 0 30 30" style="transform:rotate(${deg}deg)">
  <circle cx="15" cy="15" r="13" fill="#338ced" opacity="0.25"/>
  <path d="M15 3 L21 20 L15 16 L9 20 Z" fill="#55a2ff" stroke="#0e1a12" stroke-width="1"/></svg>`});}
function initMap(){ if(map||typeof L==='undefined'){if(typeof L==='undefined')document.getElementById('mapNote').style.display='block';return;}
 map=L.map('map').setView([46.6,2.4],5);
 const t=L.tileLayer('https://{s}.tile.openstreetmap.org/{z}/{x}/{y}.png',{maxZoom:19,attribution:'© OpenStreetMap'});
 t.on('load',()=>{tilesOk=true;document.getElementById('mapNote').style.display='none';});
 t.on('tileerror',()=>{if(!tilesOk)document.getElementById('mapNote').style.display='block';});
 t.addTo(map);
 track=L.polyline([],{color:'#338ced',weight:3,opacity:.8}).addTo(map);
 marker=L.marker([0,0],{icon:mkArrow(0)}).addTo(map);
}
function fmt(x,d){return (x==null||isNaN(x))?'—':(+x).toFixed(d);}
async function tick(){
 let s; try{s=await (await fetch('/api/gps',{cache:'no-store'})).json();}catch(e){return;}
 hasCompass=s.compass;
 const fx=document.getElementById('fix');
 fx.textContent=s.valid?('fix · '+s.sats+' sat'):'pas de fix';
 fx.className='fix '+(s.valid?'ok':'no');
 document.getElementById('sats').textContent=s.sats??'—';
 document.getElementById('hdop').innerHTML=fmt(s.hdop,1)+'<small> HDOP</small>';
 document.getElementById('spd').innerHTML=fmt(s.speed_kmh,1)+'<small> km/h</small>';
 document.getElementById('alt').innerHTML=fmt(s.altitude,0)+'<small> m</small>';
 // cap : GPS si on bouge, sinon boussole
 let useGps=s.speed_kmh>2, hdg=useGps?s.course:(s.heading??s.course);
 document.getElementById('course').innerHTML=fmt(hdg,0)+'<small>°</small>';
 document.getElementById('hsrc').textContent=useGps?'GPS (mouvement)':(hasCompass?'Boussole':'— (immobile)');
 if(s.valid){
   initMap();
   if(map){
     const ll=[s.lat,s.lon];
     marker.setLatLng(ll); marker.setIcon(mkArrow(hdg||0));
     trackPts.push(ll); if(trackPts.length>500)trackPts.shift(); track.setLatLngs(trackPts);
     if(!fitDone){map.setView(ll,18);fitDone=true;}
   }
   document.getElementById('latlon').textContent='Lat '+s.lat.toFixed(6)+'  ·  Lon '+s.lon.toFixed(6);
 }
 // calibration boussole
 const cb=document.getElementById('calbox');
 if(hasCompass && !cb.dataset.init){cb.dataset.init=1;
   cb.innerHTML='<button id="calb" onclick="cal()">Calibrer la boussole</button><span class="note" style="margin:0">Tourne le capteur lentement sur 360° pendant la calibration.</span>';}
}
let calOn=false;
async function cal(){calOn=!calOn;await fetch('/cal?on='+(calOn?1:0));
 document.getElementById('calb').classList.toggle('on',calOn);
 document.getElementById('calb').textContent=calOn?'Terminer la calibration':'Calibrer la boussole';}
setInterval(tick,1000);tick();
</script></body></html>)HTML";

// ---------------------------------------------------------------------------
static void handleRoot(){ server.send_P(200,"text/html",PAGE); }
static void handleGps(){
  bool fresh = gps.valid && (millis()-gps.lastFix < 5000);
  String j="{";
  j+="\"valid\":"; j+= fresh?"true":"false";
  j+=",\"sats\":"; j+=gps.sats;
  j+=",\"hdop\":"; j+=String(gps.hdop,1);
  j+=",\"altitude\":"; j+=String(gps.altitude,0);
  j+=",\"speed_kmh\":"; j+=String(gps.speed_kmh,1);
  j+=",\"course\":"; j+=String(gps.course,0);
  if(fresh){ j+=",\"lat\":"; j+=String(gps.lat,6); j+=",\"lon\":"; j+=String(gps.lon,6); }
#if USE_COMPASS
  j+=",\"compass\":true,\"heading\":"; j+=String(gHeading,0);
#else
  j+=",\"compass\":false";
#endif
  j+="}";
  server.send(200,"application/json",j);
}
#if USE_COMPASS
static void handleCal(){ gCal = server.hasArg("on") && server.arg("on")=="1";
  if(gCal){cxMin=cyMin=32767;cxMax=cyMax=-32768;} server.send(200,"text/plain","ok"); }
#endif

void setup(){
  Serial.begin(115200); delay(300);
  Serial.println("\n=== Banc de test GPS iMOW ===");
  uint32_t baud = GPS_BAUD;
#if GPS_AUTOBAUD
  Serial.println("Detection du debit GPS...");
  uint32_t d = autoBaud();
  if(d){ baud=d; Serial.printf("-> GPS detecte a %lu bauds\n",(unsigned long)baud); }
  else   Serial.printf("-> aucun signal clair, repli sur %lu bauds\n",(unsigned long)baud);
#endif
  gpsBaud = baud;
  GpsSerial.begin(baud, SERIAL_8N1, GPS_RX_PIN, GPS_TX_PIN);
#if UBX_CONFIG
  applyUbxConfig();   // coupe l'UBX + demande au M80 d'emettre du NMEA (GGA + RMC)
#endif
#if USE_COMPASS
  compassInit();
#endif
  WiFi.mode(WIFI_STA); WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
  Serial.print("WiFi"); uint32_t t0=millis();
  while(WiFi.status()!=WL_CONNECTED && millis()-t0<20000){delay(300);Serial.print(".");}
  Serial.println();
  if(WiFi.status()==WL_CONNECTED) Serial.printf("Ouvre http://%s/\n", WiFi.localIP().toString().c_str());
  else Serial.println("WiFi KO — vérifie config.h");
  server.on("/",handleRoot);
  server.on("/api/gps",handleGps);
#if USE_COMPASS
  server.on("/cal",handleCal);
#endif
  server.begin();
}

static String line;
void loop(){
  server.handleClient();
  while(GpsSerial.available()){
    char c=(char)GpsSerial.read();
    if(c=='\n'){
#if GPS_ECHO
      Serial.println(line);
#endif
      parseLine(line); line="";
    }
    else if(c!='\r' && line.length()<120){ line+=c; }
  }
#if USE_COMPASS
  static uint32_t tc=0; if(millis()-tc>100){ tc=millis(); compassRead(); }
#endif
}
