#include "web_ui.h"

#include <DNSServer.h>
#include <FS.h>
#include <SD.h>
#include <WebServer.h>
#include <WiFi.h>
#include <algorithm>
#include <vector>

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
.meter{height:10px;background:#010409;border:1px solid var(--bd);border-radius:6px;overflow:hidden;margin:4px 0 8px}
.fill{height:100%;width:0%;background:var(--ok);transition:width .15s}
.fitem{display:flex;align-items:center;justify-content:space-between;gap:6px;padding:8px 0;border-bottom:1px solid var(--bd);font-size:.82rem}
.fitem:last-child{border-bottom:none}
.fbtn{min-height:36px;min-width:38px;padding:4px 8px;font-size:.85rem}
</style>
</head>
<body>
<div class="card">
  <h1>Tischkicker Tor-Analysator</h1>
  <div class="badges">
    <span id="bState" class="badge ok">READY</span>
    <span id="bSd" class="badge">SD: ...</span>
    <span id="bWm" class="badge">WM8960: ...</span>
    <span id="bVol" class="badge">Speaker: -- dB</span>
  </div>
  <div class="grid2" style="margin-top:10px">
    <button id="m_match" onclick="act('set_mode&val=match')">MATCH (KI)</button>
    <button id="m_rec" onclick="act('set_mode&val=recorder')">RECORDER</button>
  </div>
</div>

<div class="card">
  <h2>M5 · Scoreboard</h2>
  <div class="score" id="scoreVal">T1 0 : 0 T2</div>
  <div class="sub" id="eventLine" style="text-align:center;margin-bottom:10px">Bereit.</div>
  <div class="grid2" style="margin-bottom:8px">
    <button onclick="act('goal_t1')">+1 Tor T1</button>
    <button onclick="act('goal_t2')">+1 Tor T2</button>
  </div>
  <div class="grid3">
    <button onclick="act('undo')">UNDO</button>
    <button onclick="act('jubel')">Jubel</button>
    <button class="danger" onclick="act('reset')">RESET</button>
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
  <div style="margin-top:10px">
    <div class="sub">T1 (PDM) RMS: <span id="vT1">0.000</span> · Gain: <span id="gT1">0</span> dB</div>
    <div class="meter"><div id="mT1" class="fill"></div></div>
    <div class="grid2" style="margin-bottom:8px">
      <button onclick="act('t1_down')">T1 -3 dB</button>
      <button onclick="act('t1_up')">T1 +3 dB</button>
    </div>
    <div class="sub">T2 (Ext) RMS: <span id="vT2">0.000</span> · Gain: <span id="vGain">0</span> dB</div>
    <div class="meter"><div id="mT2" class="fill" style="background:var(--acc)"></div></div>
    <div class="grid2">
      <button onclick="act('mic_down')">T2 -3 dB</button>
      <button onclick="act('mic_up')">T2 +3 dB</button>
    </div>
  </div>
  <div class="row">
    <span>Auto-Trigger bei Schuss</span>
    <button id="btnAuto" style="min-width:110px" onclick="act('toggle_auto')">AUS</button>
  </div>
</div>

<div class="card">
  <h2>Aufnahmen auf SD (<span id="fCls">goal</span>)</h2>
  <audio id="player" controls style="width:100%;margin-bottom:8px"></audio>
  <button style="width:100%;margin-bottom:8px" onclick="loadFiles()">Liste aktualisieren</button>
  <div id="fileList" class="sub">Lade Dateien...</div>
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
  const bSt=document.getElementById('bState');
  bSt.textContent=s.matchState||'READY';
  bSt.className='badge '+(s.matchState==='READY'?'ok':'');
  document.getElementById('m_match').className=(s.appMode==='match')?'active':'';
  document.getElementById('m_rec').className=(s.appMode==='recorder')?'active':'';
  document.getElementById('eventLine').textContent=(s.lastEvent||'Bereit.')+' ('+(s.lastInferMs||0)+' ms)';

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
  document.getElementById('vT1').textContent=s.rmsT1.toFixed(3);
  document.getElementById('gT1').textContent=Math.round(s.t1GainDb);
  document.getElementById('vT2').textContent=s.rmsT2.toFixed(3);
  document.getElementById('vGain').textContent=Math.round(s.micGainDb);
  document.getElementById('mT1').style.width=Math.min(100,Math.round(s.rmsT1*500))+'%';
  document.getElementById('mT2').style.width=Math.min(100,Math.round(s.rmsT2*500))+'%';
  document.getElementById('fCls').textContent=s.selectedClass;
  if(window._lastCls!==s.selectedClass){window._lastCls=s.selectedClass;loadFiles();}
  document.getElementById('logBox').textContent=s.lastMessage||'Bereit.';
  document.getElementById('memInfo').textContent=
    'Heap: '+Math.round(s.heapFree/1024)+' KB · PSRAM: '+Math.round(s.psramSize/1048576)+' MB';
}
async function loadFiles(){
  const box=document.getElementById('fileList');
  try{
    const r=await fetch('/api/files');
    if(!r.ok)return;
    const arr=await r.json();
    if(!arr.length){box.textContent='Keine .wav-Dateien in dieser Klasse.';return;}
    box.innerHTML=arr.map(f=>`<div class="fitem"><span>${f.name} (${Math.round(f.size/1024)} KB)</span><span style="display:flex;gap:4px"><button class="fbtn" onclick="playWav('${f.path}')">▶</button><a href="/api/wav?path=${encodeURIComponent(f.path)}&dl=1"><button class="fbtn">⬇</button></a><button class="fbtn danger" onclick="delWav('${f.path}')">✕</button></span></div>`).join('');
  }catch(e){box.textContent='Fehler beim Laden.';}
}
function playWav(p){
  const pl=document.getElementById('player');
  pl.src='/api/wav?path='+encodeURIComponent(p)+'&t='+Date.now();
  pl.play().catch(()=>{});
}
async function delWav(p){
  await act('del_file&val='+encodeURIComponent(p));
  loadFiles();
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
    if(r.ok){
      apply(await r.json());
      if(q==='record'||q.startsWith('set_class')||q==='sd_test')loadFiles();
    }
  }catch(e){
    document.getElementById('logBox').textContent='Verbindungsfehler zum ESP32.';
  }
}
refresh();
loadFiles();
setInterval(refresh,1000);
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
    json += "\"t1GainDb\":" + String(gState.t1GainDb, 1) + ",";
    json += "\"micGainDb\":" + String(gState.micGainDb, 1) + ",";
    json += "\"rmsT1\":" + String(gState.rmsT1, 4) + ",";
    json += "\"rmsT2\":" + String(gState.rmsT2, 4) + ",";
    json += "\"isRecording\":" + String(gState.isRecording ? "true" : "false") + ",";
    json += "\"clips\":{";
    json += "\"goal\":" + String(gState.clipsGoal) + ",";
    json += "\"post_hit\":" + String(gState.clipsPostHit) + ",";
    json += "\"play_noise\":" + String(gState.clipsPlayNoise) + ",";
    json += "\"silence\":" + String(gState.clipsSilence) + "},";
    json += "\"selectedClass\":\"" + jsonEscape(gState.selectedClass) + "\",";
    json += "\"selectedChannel\":\"" + jsonEscape(gState.selectedChannel) + "\",";
    json += "\"appMode\":\"" + jsonEscape(gState.appMode) + "\",";
    json += "\"matchState\":\"" + jsonEscape(gState.matchState) + "\",";
    json += "\"lastEvent\":\"" + jsonEscape(gState.lastEvent) + "\",";
    json += "\"lastInferMs\":" + String(gState.lastInferMs) + ",";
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
    } else if (cmd == "t1_up" && gCallbacks.onAdjustT1Gain) {
        gState.lastMessage = gCallbacks.onAdjustT1Gain(3.0f);
    } else if (cmd == "t1_down" && gCallbacks.onAdjustT1Gain) {
        gState.lastMessage = gCallbacks.onAdjustT1Gain(-3.0f);
    } else if (cmd == "mic_up" && gCallbacks.onAdjustMicGain) {
        gState.lastMessage = gCallbacks.onAdjustMicGain(3.0f);
    } else if (cmd == "mic_down" && gCallbacks.onAdjustMicGain) {
        gState.lastMessage = gCallbacks.onAdjustMicGain(-3.0f);
    } else if (cmd == "del_file" && gCallbacks.onDeleteFile) {
        gState.lastMessage = gCallbacks.onDeleteFile(val);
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
        if (gCallbacks.onAutoTriggerChanged) {
            gCallbacks.onAutoTriggerChanged(gState.autoTrigger);
        }
        gState.lastMessage = gState.autoTrigger
                                 ? "Auto-Trigger EIN (schiessen zum Aufnehmen)."
                                 : "Auto-Trigger AUS.";
    } else if (cmd == "record" && gCallbacks.onRecordClip) {
        gState.lastMessage = gCallbacks.onRecordClip(gState.selectedClass, gState.selectedChannel);
    } else if (cmd == "set_mode") {
        if ((val == "match" || val == "recorder") && gCallbacks.onSetMode) {
            gState.appMode = val;
            gState.lastMessage = gCallbacks.onSetMode(val);
        }
    } else if (cmd == "goal_t1" && gCallbacks.onManualGoal) {
        gState.lastMessage = gCallbacks.onManualGoal(1);
    } else if (cmd == "goal_t2" && gCallbacks.onManualGoal) {
        gState.lastMessage = gCallbacks.onManualGoal(2);
    } else if (cmd == "jubel" && gCallbacks.onPlayJubel) {
        gState.lastMessage = gCallbacks.onPlayJubel();
    } else if (cmd == "undo" && gCallbacks.onScoreUndo) {
        gState.lastMessage = gCallbacks.onScoreUndo();
    } else if (cmd == "reset" && gCallbacks.onScoreReset) {
        gState.lastMessage = gCallbacks.onScoreReset();
    } else {
        gState.lastMessage = "Unbekannter Befehl: " + cmd;
    }

    sendStatusJson();
}

void handleFiles() {
    String cls = server.arg("class");
    if (cls != "goal" && cls != "post_hit" && cls != "play_noise" && cls != "silence") {
        cls = gState.selectedClass;
    }

    struct Entry {
        String name;
        String path;
        size_t size;
    };
    std::vector<Entry> entries;

    const String dirPath = String(SD_DATASET_ROOT) + "/" + cls;
    File dir = SD.open(dirPath);
    if (dir && dir.isDirectory()) {
        while (true) {
            File f = dir.openNextFile();
            if (!f) break;
            if (!f.isDirectory()) {
                String n = f.name();
                const int slash = n.lastIndexOf('/');
                const String base = (slash >= 0) ? n.substring(slash + 1) : n;
                String lower = base;
                lower.toLowerCase();
                if (lower.endsWith(".wav")) {
                    entries.push_back({base, dirPath + "/" + base, f.size()});
                }
            }
            f.close();
        }
    }
    if (dir) dir.close();

    std::sort(entries.begin(), entries.end(), [](const Entry& a, const Entry& b) {
        return a.name > b.name;
    });

    String json = "[";
    for (size_t i = 0; i < entries.size(); ++i) {
        if (i > 0) json += ",";
        json += "{\"name\":\"" + jsonEscape(entries[i].name) + "\",";
        json += "\"path\":\"" + jsonEscape(entries[i].path) + "\",";
        json += "\"size\":" + String(entries[i].size) + "}";
    }
    json += "]";
    server.send(200, "application/json", json);
}

void handleWav() {
    const String path = server.arg("path");
    String lower = path;
    lower.toLowerCase();
    if (!path.startsWith(String(SD_DATASET_ROOT) + "/") || path.indexOf("..") >= 0 || !lower.endsWith(".wav")) {
        server.send(400, "text/plain", "Invalid WAV path");
        return;
    }
    File f = SD.open(path, FILE_READ);
    if (!f || f.isDirectory()) {
        if (f) f.close();
        server.send(404, "text/plain", "File not found");
        return;
    }
    if (server.arg("dl") == "1") {
        const int slash = path.lastIndexOf('/');
        const String base = (slash >= 0) ? path.substring(slash + 1) : path;
        server.sendHeader("Content-Disposition", "attachment; filename=\"" + base + "\"");
    }
    server.streamFile(f, "audio/wav");
    f.close();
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
    server.on("/api/files", HTTP_GET, handleFiles);
    server.on("/api/wav", HTTP_GET, handleWav);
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
