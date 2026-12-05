#include "web_ui.h"

#include <DNSServer.h>
#include <WebServer.h>
#include <WiFi.h>

#include "config.h"

namespace {

DNSServer dnsServer;
WebServer server(WEB_SERVER_PORT);
WebUiCallbacks gCallbacks;
WebUiState gState;
bool gWebUiReady = false;

const char INDEX_HTML[] PROGMEM = R"rawliteral(<!DOCTYPE html>
<html lang="de">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1,maximum-scale=1,user-scalable=no">
<title>Tischkicker Tor-Analysator</title>
<style>
:root{--bg:#0d1117;--card:#161b22;--bd:#30363d;--tx:#e6edf3;--mut:#8b949e;--acc:#2f81f7;--ok:#238636;--warn:#d29922;--err:#da3633}
*{box-sizing:border-box;font-family:-apple-system,BlinkMacSystemFont,"Segoe UI",Roboto,sans-serif;-webkit-tap-highlight-color:transparent}
body{margin:0;padding:12px;background:var(--bg);color:var(--tx)}
h1{font-size:1.15rem;margin:0 0 8px}
h2{font-size:.9rem;margin:0 0 10px;color:var(--mut);text-transform:uppercase;letter-spacing:.04em}
.card{background:var(--card);border:1px solid var(--bd);border-radius:12px;padding:12px;margin-bottom:12px}
.badges{display:flex;flex-wrap:wrap;gap:6px}
.badge{font-size:.78rem;padding:4px 8px;border-radius:999px;background:#21262d;border:1px solid var(--bd)}
.badge.ok{border-color:var(--ok);color:#7ee787}
.badge.bad{border-color:var(--err);color:#ffa198}
.grid2{display:grid;grid-template-columns:1fr 1fr;gap:8px}
.grid3{display:grid;grid-template-columns:1fr 1fr 1fr;gap:8px}
button{min-height:48px;border:1px solid var(--bd);border-radius:10px;background:#21262d;color:var(--tx);font-size:.95rem;font-weight:600;padding:10px 8px;cursor:pointer;touch-action:manipulation}
button:active{transform:scale(.98);opacity:.85}
button.active{background:var(--acc);border-color:var(--acc);color:#fff}
button.primary{background:var(--ok);border-color:var(--ok);color:#fff;width:100%;font-size:1.05rem;min-height:54px;margin-top:10px}
button.danger{border-color:#6e2b2b;color:#ffa198}
.score{font-size:2rem;font-weight:800;text-align:center;letter-spacing:.08em;margin:4px 0 10px}
.row{display:flex;align-items:center;justify-content:space-between;gap:8px;margin-top:10px}
.log{font-family:ui-monospace,monospace;font-size:.82rem;background:#010409;border:1px solid var(--bd);border-radius:8px;padding:10px;min-height:44px;word-break:break-word}
.sub{font-size:.78rem;color:var(--mut);margin-top:6px}
</style>
</head>
<body>
<div class="card">
  <h1>Tischkicker Tor-Analysator</h1>
  <div class="badges">
    <span id="bSd" class="badge">SD: ...</span>
    <span id="bWm" class="badge">WM8960: ...</span>
    <span id="bVol" class="badge">Speaker: -- dB</span>
  </div>
</div>

<div class="card">
  <h2>M1 · Hardware-Test</h2>
  <div class="grid2">
    <button onclick="act('sd_test')">SD-Test</button>
    <button onclick="act('i2c_scan')">I2C-Scan</button>
    <button onclick="act('display')">Display-Refresh</button>
    <button onclick="act('tone')">440 Hz Testton</button>
    <button onclick="act('vol_down')">Leiser (-3 dB)</button>
    <button onclick="act('vol_up')">Lauter (+3 dB)</button>
  </div>
</div>

<div class="card">
  <h2>M2/M3 · Trainingsaufnahmen</h2>
  <div class="grid2" id="clsGrid">
    <button id="c_goal" onclick="act('set_class&val=goal')">goal (<span id="n_goal">0</span>)</button>
    <button id="c_post_hit" onclick="act('set_class&val=post_hit')">post_hit (<span id="n_post_hit">0</span>)</button>
    <button id="c_play_noise" onclick="act('set_class&val=play_noise')">play_noise (<span id="n_play_noise">0</span>)</button>
    <button id="c_silence" onclick="act('set_class&val=silence')">silence (<span id="n_silence">0</span>)</button>
  </div>
  <div class="grid3" style="margin-top:8px">
    <button id="ch_both" onclick="act('set_channel&val=both')">T1 + T2</button>
    <button id="ch_t1" onclick="act('set_channel&val=t1')">Nur T1</button>
    <button id="ch_t2" onclick="act('set_channel&val=t2')">Nur T2</button>
  </div>
  <button class="primary" onclick="act('record')">Aufnahme starten (1,5 s)</button>
  <div class="row">
    <span>Auto-Trigger bei Schuss</span>
    <button id="btnAuto" style="min-width:110px" onclick="act('toggle_auto')">AUS</button>
  </div>
</div>

<div class="card">
  <h2>M5 · Scoreboard</h2>
  <div class="score" id="scoreVal">T1 0 : 0 T2</div>
  <div class="grid2">
    <button onclick="act('undo')">UNDO</button>
    <button class="danger" onclick="act('reset')">RESET</button>
  </div>
</div>

<div class="card">
  <h2>Status</h2>
  <div class="log" id="logBox">Verbinde...</div>
  <div class="sub" id="memInfo">WLAN: Tischkicker-AI · 192.168.4.1</div>
</div>

<script>
function apply(s){
  const bSd=document.getElementById('bSd');
  bSd.textContent=s.sdOk?('SD: OK ('+s.sdSizeMb+' MB)'):'SD: FEHLER';
  bSd.className='badge '+(s.sdOk?'ok':'bad');

  const bWm=document.getElementById('bWm');
  bWm.textContent=s.wm8960Found?'WM8960: OK (0x1A)':'WM8960: FEHLT';
  bWm.className='badge '+(s.wm8960Found?'ok':'bad');

  document.getElementById('bVol').textContent='Speaker: '+Math.round(s.speakerDb)+' dB';

  document.getElementById('n_goal').textContent=s.clips.goal;
  document.getElementById('n_post_hit').textContent=s.clips.post_hit;
  document.getElementById('n_play_noise').textContent=s.clips.play_noise;
  document.getElementById('n_silence').textContent=s.clips.silence;

  ['goal','post_hit','play_noise','silence'].forEach(c=>{
    document.getElementById('c_'+c).className=(s.selectedClass===c)?'active':'';
  });
  ['both','t1','t2'].forEach(ch=>{
    document.getElementById('ch_'+ch).className=(s.selectedChannel===ch)?'active':'';
  });

  const ba=document.getElementById('btnAuto');
  ba.textContent=s.autoTrigger?'EIN':'AUS';
  ba.className=s.autoTrigger?'active':'';

  document.getElementById('scoreVal').textContent='T1 '+s.scoreT1+' : '+s.scoreT2+' T2';
  document.getElementById('logBox').textContent=s.lastMessage||'Bereit.';
  document.getElementById('memInfo').textContent=
    'Heap: '+Math.round(s.heapFree/1024)+' KB · PSRAM: '+Math.round(s.psramSize/1048576)+' MB';
}
async function refresh(){
  try{
    const r=await fetch('/api/status');
    if(r.ok) apply(await r.json());
  }catch(e){}
}
async function act(q){
  try{
    const r=await fetch('/api/action?cmd='+q,{method:'POST'});
    if(r.ok) apply(await r.json());
  }catch(e){
    document.getElementById('logBox').textContent='Verbindungsfehler zum ESP32.';
  }
}
refresh();
setInterval(refresh,2500);
</script>
</body>
</html>)rawliteral";

String jsonEscape(const String& in) {
    String out;
    out.reserve(in.length() + 8);
    for (size_t i = 0; i < in.length(); ++i) {
        const char c = in[i];
        switch (c) {
            case '\"': out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            default: out += c; break;
        }
    }
    return out;
}

String buildStatusJson() {
    if (gCallbacks.onRefreshState) {
        gCallbacks.onRefreshState(&gState);
    }

    String json;
    json.reserve(512);
    json += "{";
    json += "\"sdOk\":" + String(gState.sdOk ? "true" : "false") + ",";
    json += "\"sdSizeMb\":" + String(static_cast<unsigned long long>(gState.sdSizeMb)) + ",";
    json += "\"wm8960Found\":" + String(gState.wm8960Found ? "true" : "false") + ",";
    json += "\"audioReady\":" + String(gState.audioReady ? "true" : "false") + ",";
    json += "\"speakerDb\":" + String(gState.speakerDb, 1) + ",";
    json += "\"clips\":{";
    json += "\"goal\":" + String(gState.clipsGoal) + ",";
    json += "\"post_hit\":" + String(gState.clipsPostHit) + ",";
    json += "\"play_noise\":" + String(gState.clipsPlayNoise) + ",";
    json += "\"silence\":" + String(gState.clipsSilence) + "},";
    json += "\"selectedClass\":\"" + jsonEscape(gState.selectedClass) + "\",";
    json += "\"selectedChannel\":\"" + jsonEscape(gState.selectedChannel) + "\",";
    json += "\"autoTrigger\":" + String(gState.autoTrigger ? "true" : "false") + ",";
    json += "\"scoreT1\":" + String(gState.scoreT1) + ",";
    json += "\"scoreT2\":" + String(gState.scoreT2) + ",";
    json += "\"heapFree\":" + String(ESP.getFreeHeap()) + ",";
    json += "\"psramSize\":" + String(ESP.getPsramSize()) + ",";
    json += "\"lastMessage\":\"" + jsonEscape(gState.lastMessage) + "\"";
    json += "}";
    return json;
}

void sendStatusJson() {
    server.send(200, "application/json", buildStatusJson());
}

void handleRoot() {
    server.send_P(200, "text/html", INDEX_HTML);
}

void handleStatus() {
    sendStatusJson();
}

void handleAction() {
    const String cmd = server.arg("cmd");
    const String val = server.arg("val");

    if (cmd == "sd_test" && gCallbacks.onSdTest) {
        gState.lastMessage = gCallbacks.onSdTest();
    } else if (cmd == "i2c_scan" && gCallbacks.onI2cScan) {
        gState.lastMessage = gCallbacks.onI2cScan();
    } else if (cmd == "display" && gCallbacks.onDisplayRefresh) {
        gState.lastMessage = gCallbacks.onDisplayRefresh();
    } else if (cmd == "tone" && gCallbacks.onPlayTone) {
        gState.lastMessage = gCallbacks.onPlayTone();
    } else if (cmd == "vol_up" && gCallbacks.onAdjustVolume) {
        gState.lastMessage = gCallbacks.onAdjustVolume(3.0f);
    } else if (cmd == "vol_down" && gCallbacks.onAdjustVolume) {
        gState.lastMessage = gCallbacks.onAdjustVolume(-3.0f);
    } else if (cmd == "set_class") {
        if (val == "goal" || val == "post_hit" || val == "play_noise" || val == "silence") {
            gState.selectedClass = val;
            gState.lastMessage = "Klasse gewaehlt: " + val;
        }
    } else if (cmd == "set_channel") {
        if (val == "both" || val == "t1" || val == "t2") {
            gState.selectedChannel = val;
            gState.lastMessage = "Kanal gewaehlt: " + val;
        }
    } else if (cmd == "toggle_auto") {
        gState.autoTrigger = !gState.autoTrigger;
        gState.lastMessage = gState.autoTrigger
                                 ? "Auto-Trigger EIN (ab M2 aktiv)."
                                 : "Auto-Trigger AUS.";
    } else if (cmd == "record" && gCallbacks.onRecordClip) {
        gState.lastMessage = gCallbacks.onRecordClip(gState.selectedClass, gState.selectedChannel);
    } else if (cmd == "undo" && gCallbacks.onScoreUndo) {
        gState.lastMessage = gCallbacks.onScoreUndo();
    } else if (cmd == "reset" && gCallbacks.onScoreReset) {
        gState.lastMessage = gCallbacks.onScoreReset();
    } else {
        gState.lastMessage = "Unbekannter Befehl: " + cmd;
    }

    sendStatusJson();
}

void handleNotFound() {
    server.sendHeader("Location", String("http://") + WiFi.softAPIP().toString() + "/", true);
    server.send(302, "text/plain", "");
}

}  // namespace

bool webUiInit(const WebUiCallbacks& callbacks) {
    gCallbacks = callbacks;

    WiFi.mode(WIFI_AP);
    const bool apOk = WiFi.softAP(WIFI_AP_SSID, WIFI_AP_PASSWORD);
    WiFi.setTxPower(WIFI_POWER_15dBm);

    if (!apOk) {
        Serial.println("[WebUI] ERROR: WiFi.softAP() fehlgeschlagen.");
        return false;
    }

    const IPAddress ip = WiFi.softAPIP();
    dnsServer.start(DNS_SERVER_PORT, "*", ip);

    server.on("/", HTTP_GET, handleRoot);
    server.on("/api/status", HTTP_GET, handleStatus);
    server.on("/api/action", HTTP_POST, handleAction);
    server.onNotFound(handleNotFound);
    server.begin();

    gWebUiReady = true;
    Serial.printf("[WebUI] Aktiv! WLAN SSID=%s | PW=%s | URL=http://%s/\n",
                  WIFI_AP_SSID,
                  WIFI_AP_PASSWORD,
                  ip.toString().c_str());
    return true;
}

void webUiLoop() {
    if (!gWebUiReady) {
        return;
    }
    dnsServer.processNextRequest();
    server.handleClient();
}

String webUiGetIp() {
    return WiFi.softAPIP().toString();
}
