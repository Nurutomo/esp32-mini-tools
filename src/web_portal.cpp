#include "web_portal.h"

#if defined(USE_WIFI)

#include <Arduino.h>
#include <LittleFS.h>
#include <WebServer.h>
#include "app_manager.h"
#include "bluetooth_manager.h"
#include "display_hal.h"
#include "input_manager.h"
#include "kernel_cli.h"
#include "system_config.h"
#include "wifi_manager.h"

namespace {

WebServer gWebServer(80);
bool gStarted = false;
File gUploadFile;

String jsonEscape(const char* s) {
  if (s == nullptr) return "";
  String out;
  out.reserve(strlen(s) + 8);
  for (const char* p = s; *p != '\0'; ++p) {
    switch (*p) {
      case '\\': out += "\\\\"; break;
      case '"':  out += "\\\""; break;
      case '\n': out += "\\n"; break;
      case '\r': out += "\\r"; break;
      case '\t': out += "\\t"; break;
      default:   out += *p; break;
    }
  }
  return out;
}

const char INDEX_HTML[] PROGMEM = R"rawliteral(
<!DOCTYPE html>
<html lang="en">
<head>
<meta charset="UTF-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>FlipperESP32 OS Control Center</title>
<style>
  :root { --bg:#121212; --card:#1e1e1e; --accent:#ff8200; --text:#f2f2f2; --muted:#999; }
  body { font-family:system-ui,sans-serif; background:var(--bg); color:var(--text); margin:0; padding:16px; }
  h1,h2,h3 { color:var(--accent); margin-top:0; }
  .grid { display:grid; grid-template-columns:repeat(auto-fit,minmax(300px,1fr)); gap:16px; max-width:1100px; margin:auto; }
  .card { background:var(--card); border:1px solid #333; border-radius:10px; padding:16px; }
  .screen { background:#000; border:2px solid var(--accent); color:var(--accent); font-family:monospace; padding:12px; min-height:110px; white-space:pre; border-radius:6px; font-size:13px; overflow:auto; }
  .dpad { display:grid; grid-template-columns:repeat(3,64px); gap:6px; justify-content:center; margin-top:12px; }
  button { background:var(--accent); color:#000; border:none; padding:8px 12px; border-radius:6px; font-weight:bold; cursor:pointer; }
  button.sec { background:#333; color:#fff; }
  button.del { background:#c62828; color:#fff; }
  input,select,textarea { width:100%; box-sizing:border-box; background:#2a2a2a; color:#fff; border:1px solid #444; padding:8px; border-radius:6px; margin-bottom:8px; font-family:monospace; }
  .row { display:flex; gap:8px; align-items:center; justify-content:space-between; padding:6px 0; border-bottom:1px solid #2c2c2c; }
  .badge { background:#333; padding:2px 6px; border-radius:4px; font-size:11px; }
  .hwgrid { display:grid; grid-template-columns:1fr 1fr; gap:8px; }
</style>
</head>
<body>
<div style="max-width:1100px;margin:auto;">
  <h1>FlipperESP32 Modular OS</h1>
  <p style="color:var(--muted)">Dynamic App/Library Manager (.fapp / .flib / .bin), HAL Pin Configurator &amp; Radio Control</p>
</div>
<div class="grid">
  <div class="card">
    <h3>Live Virtual Screen &amp; Remote D-Pad</h3>
    <div id="statusBadge" style="font-size:12px;color:var(--muted);margin-bottom:8px;">Driver: -</div>
    <div id="screen" class="screen">Loading screen...</div>
    <div class="dpad">
      <div></div><button onclick="sendKey(1)">UP</button><div></div>
      <button onclick="sendKey(3)">LEFT</button><button onclick="sendKey(5)">OK</button><button onclick="sendKey(4)">RIGHT</button>
      <button class="sec" onclick="sendKey(6)">BACK</button><button onclick="sendKey(2)">DOWN</button><div></div>
    </div>
    <hr style="border-color:#333;margin:14px 0;">
    <h3>Radio &amp; Connectivity</h3>
    <div class="row">
      <span>WiFi AP/STA</span>
      <div>
        <button onclick="cmd('wifi on')">ON</button>
        <button class="del" onclick="cmd('wifi off')">OFF</button>
      </div>
    </div>
    <div class="row">
      <span>Bluetooth LE</span>
      <div>
        <button onclick="cmd('ble on')">BLE ON</button>
        <button class="sec" onclick="cmd('ble off')">BLE OFF</button>
      </div>
    </div>
  </div>

  <div class="card">
    <h3>Installed Apps (.fapp) &amp; Dynamic Libs (.flib)</h3>
    <div id="pkgList">Loading packages...</div>
    <hr style="border-color:#333;margin:14px 0;">
    <h3>Import File (.fapp / .flib / .bin)</h3>
    <form action="/upload" method="POST" enctype="multipart/form-data">
      <input type="file" name="file" required>
      <button type="submit">Upload &amp; Install Without Reboot</button>
    </form>
  </div>

  <div class="card">
    <h3>Quick App / Library Builder (Live Install)</h3>
    <input id="newFileName" placeholder="File name (e.g. blink_demo.fapp or mylib.flib)">
    <textarea id="newFileCode" rows="9">NAME Custom Demo
AUTHOR User
VERSION 1.0
ON_START
  CLS
  TEXT 0 0 "[CUSTOM APP]" 1
  TEXT 0 20 "Imported Live!"
  TEXT 0 54 "BACK: Exit"
  FLUSH
END</textarea>
    <button onclick="installInline()">Install Now</button>
  </div>

  <div class="card">
    <h3>Hardware Abstraction Layer (HAL) &amp; Pin Config</h3>
    <label>Display Driver</label>
    <select id="dispType">
      <option value="0">0 - Headless (Serial / Web)</option>
      <option value="1">1 - I2C OLED SSD1306 (128x64)</option>
      <option value="2">2 - I2C LCD Character (PCF8574)</option>
      <option value="3">3 - SPI TFT ILI9341 (320x240)</option>
    </select>
    <div class="hwgrid">
      <div><label>I2C SDA</label><input id="i2cSda" type="number"></div>
      <div><label>I2C SCL</label><input id="i2cScl" type="number"></div>
      <div><label>I2C Addr (60=0x3C, 39=0x27)</label><input id="i2cAddr" type="number"></div>
      <div><label>LCD Cols / Rows</label><div style="display:flex;gap:4px;"><input id="lcdCols" type="number"><input id="lcdRows" type="number"></div></div>
      <div><label>SPI MOSI</label><input id="spiMosi" type="number"></div>
      <div><label>SPI MISO</label><input id="spiMiso" type="number"></div>
      <div><label>SPI SCLK</label><input id="spiSclk" type="number"></div>
      <div><label>TFT CS</label><input id="tftCs" type="number"></div>
      <div><label>TFT DC</label><input id="tftDc" type="number"></div>
      <div><label>TFT RST</label><input id="tftRst" type="number"></div>
      <div><label>TFT BL</label><input id="tftBl" type="number"></div>
      <div><label>Btn UP/DN</label><div style="display:flex;gap:4px;"><input id="btnUp" type="number"><input id="btnDown" type="number"></div></div>
      <div><label>Btn L/R</label><div style="display:flex;gap:4px;"><input id="btnLeft" type="number"><input id="btnRight" type="number"></div></div>
      <div><label>Btn OK/BK</label><div style="display:flex;gap:4px;"><input id="btnOk" type="number"><input id="btnBack" type="number"></div></div>
    </div>
    <button onclick="saveHwConfig()">Save &amp; Apply HAL Pin Config</button>
  </div>
</div>

<script>
async function refreshState() {
  try {
    const r = await fetch('/api/state');
    const d = await r.json();
    document.getElementById('screen').textContent = d.screen || '(Empty)';
    document.getElementById('statusBadge').textContent =
      `Driver: ${d.driver} (HW: ${d.hwReady ? 'YES' : 'NO'}) | BT: ${d.ble ? 'ON' : 'OFF'} | IP: ${d.ip}`;
    let html = '';
    d.apps.forEach(a => {
      html += `<div class="row">
        <div><b>${a.title}</b> <span class="badge">APP</span><br><small style="color:#888">${a.path}</small></div>
        <div>
          <button onclick="cmd('run ${a.id}')">Run</button>
          <a href="/export?path=${encodeURIComponent(a.path)}"><button class="sec">Export</button></a>
          <button class="del" onclick="delPkg('${a.path}')">X</button>
        </div>
      </div>`;
    });
    d.libs.forEach(l => {
      html += `<div class="row">
        <div><b>${l.title}</b> <span class="badge" style="background:#00695c">LIB</span><br><small style="color:#888">${l.path}</small></div>
        <div>
          <a href="/export?path=${encodeURIComponent(l.path)}"><button class="sec">Export</button></a>
          <button class="del" onclick="delPkg('${l.path}')">X</button>
        </div>
      </div>`;
    });
    document.getElementById('pkgList').innerHTML = html || 'No packages installed.';
  } catch(e) {}
}

async function loadHw() {
  const r = await fetch('/api/hw');
  const h = await r.json();
  for (const k in h) {
    if (document.getElementById(k)) document.getElementById(k).value = h[k];
  }
}

async function saveHwConfig() {
  const fields = ['dispType','i2cSda','i2cScl','i2cAddr','lcdCols','lcdRows',
    'spiMosi','spiMiso','spiSclk','tftCs','tftDc','tftRst','tftBl',
    'btnUp','btnDown','btnLeft','btnRight','btnOk','btnBack'];
  const p = new URLSearchParams();
  fields.forEach(f => p.append(f, document.getElementById(f).value));
  await fetch('/api/hw?' + p.toString(), {method:'POST'});
  alert('HAL & Pin configuration saved and applied!');
}

async function sendKey(k) { await fetch('/api/key?k=' + k); setTimeout(refreshState, 120); }
async function cmd(c) { await fetch('/api/cmd?c=' + encodeURIComponent(c)); setTimeout(refreshState, 150); }
async function delPkg(p) { await fetch('/api/delete?path=' + encodeURIComponent(p), {method:'POST'}); refreshState(); }
async function installInline() {
  const name = document.getElementById('newFileName').value.trim();
  const code = document.getElementById('newFileCode').value;
  if (!name) return;
  const form = new URLSearchParams();
  form.append('name', name);
  form.append('code', code);
  await fetch('/api/install', {method:'POST', body:form});
  refreshState();
}
loadHw();
refreshState();
setInterval(refreshState, 1500);
</script>
</body>
</html>
)rawliteral";

void registerRoutes() {
  gWebServer.on("/", HTTP_GET, []() {
    gWebServer.send_P(200, "text/html", INDEX_HTML);
  });

  gWebServer.on("/api/state", HTTP_GET, []() {
    char ipBuf[32];
    wifiGetIpAddress(ipBuf, sizeof(ipBuf));
    String scr = displayHal.getMirrorString();

    String json = "{";
    json += "\"screen\":\"" + jsonEscape(scr.c_str()) + "\",";
    json += "\"driver\":\"" + jsonEscape(displayHal.getActiveName()) + "\",";
    json += "\"hwReady\":" + String(displayHal.isHardwareReady() ? "true" : "false") + ",";
    json += "\"wifi\":" + String(isWifiActive() ? "true" : "false") + ",";
    json += "\"ble\":" + String(isBluetoothEnabled() ? "true" : "false") + ",";
    json += "\"ip\":\"" + jsonEscape(ipBuf) + "\",";
    json += "\"apps\":[";
    for (size_t i = 0; i < appMgr.apps.size(); ++i) {
      if (i > 0) json += ",";
      json += "{\"id\":\"" + jsonEscape(appMgr.apps[i].id.c_str()) +
              "\",\"title\":\"" + jsonEscape(appMgr.apps[i].title.c_str()) +
              "\",\"path\":\"" + jsonEscape(appMgr.apps[i].filename.c_str()) + "\"}";
    }
    json += "],\"libs\":[";
    for (size_t i = 0; i < appMgr.libs.size(); ++i) {
      if (i > 0) json += ",";
      json += "{\"id\":\"" + jsonEscape(appMgr.libs[i].id.c_str()) +
              "\",\"title\":\"" + jsonEscape(appMgr.libs[i].title.c_str()) +
              "\",\"path\":\"" + jsonEscape(appMgr.libs[i].filename.c_str()) + "\"}";
    }
    json += "]}";
    gWebServer.send(200, "application/json", json);
  });

  gWebServer.on("/api/hw", HTTP_GET, []() {
    const SystemConfig& c = sysConfig.cfg;
    String json = "{";
    json += "\"dispType\":" + String(c.displayType) + ",";
    json += "\"i2cSda\":" + String(c.i2cSda) + ",\"i2cScl\":" + String(c.i2cScl) +
            ",\"i2cAddr\":" + String(c.i2cAddr) + ",";
    json += "\"lcdCols\":" + String(c.lcdCols) + ",\"lcdRows\":" + String(c.lcdRows) + ",";
    json += "\"spiMosi\":" + String(c.spiMosi) + ",\"spiMiso\":" + String(c.spiMiso) +
            ",\"spiSclk\":" + String(c.spiSclk) + ",";
    json += "\"tftCs\":" + String(c.tftCs) + ",\"tftDc\":" + String(c.tftDc) +
            ",\"tftRst\":" + String(c.tftRst) + ",\"tftBl\":" + String(c.tftBl) + ",";
    json += "\"btnUp\":" + String(c.btnUp) + ",\"btnDown\":" + String(c.btnDown) +
            ",\"btnLeft\":" + String(c.btnLeft) + ",\"btnRight\":" + String(c.btnRight) +
            ",\"btnOk\":" + String(c.btnOk) + ",\"btnBack\":" + String(c.btnBack);
    json += "}";
    gWebServer.send(200, "application/json", json);
  });

  gWebServer.on("/api/hw", HTTP_POST, []() {
    SystemConfig& c = sysConfig.cfg;
    if (gWebServer.hasArg("dispType")) c.displayType = static_cast<uint8_t>(gWebServer.arg("dispType").toInt());
    if (gWebServer.hasArg("i2cSda"))   c.i2cSda      = static_cast<int8_t>(gWebServer.arg("i2cSda").toInt());
    if (gWebServer.hasArg("i2cScl"))   c.i2cScl      = static_cast<int8_t>(gWebServer.arg("i2cScl").toInt());
    if (gWebServer.hasArg("i2cAddr"))  c.i2cAddr     = static_cast<uint8_t>(gWebServer.arg("i2cAddr").toInt());
    if (gWebServer.hasArg("lcdCols"))  c.lcdCols     = static_cast<uint8_t>(gWebServer.arg("lcdCols").toInt());
    if (gWebServer.hasArg("lcdRows"))  c.lcdRows     = static_cast<uint8_t>(gWebServer.arg("lcdRows").toInt());
    if (gWebServer.hasArg("spiMosi"))  c.spiMosi     = static_cast<int8_t>(gWebServer.arg("spiMosi").toInt());
    if (gWebServer.hasArg("spiMiso"))  c.spiMiso     = static_cast<int8_t>(gWebServer.arg("spiMiso").toInt());
    if (gWebServer.hasArg("spiSclk"))  c.spiSclk     = static_cast<int8_t>(gWebServer.arg("spiSclk").toInt());
    if (gWebServer.hasArg("tftCs"))    c.tftCs       = static_cast<int8_t>(gWebServer.arg("tftCs").toInt());
    if (gWebServer.hasArg("tftDc"))    c.tftDc       = static_cast<int8_t>(gWebServer.arg("tftDc").toInt());
    if (gWebServer.hasArg("tftRst"))   c.tftRst      = static_cast<int8_t>(gWebServer.arg("tftRst").toInt());
    if (gWebServer.hasArg("tftBl"))    c.tftBl       = static_cast<int8_t>(gWebServer.arg("tftBl").toInt());
    if (gWebServer.hasArg("btnUp"))    c.btnUp       = static_cast<int8_t>(gWebServer.arg("btnUp").toInt());
    if (gWebServer.hasArg("btnDown"))  c.btnDown     = static_cast<int8_t>(gWebServer.arg("btnDown").toInt());
    if (gWebServer.hasArg("btnLeft"))  c.btnLeft     = static_cast<int8_t>(gWebServer.arg("btnLeft").toInt());
    if (gWebServer.hasArg("btnRight")) c.btnRight    = static_cast<int8_t>(gWebServer.arg("btnRight").toInt());
    if (gWebServer.hasArg("btnOk"))    c.btnOk       = static_cast<int8_t>(gWebServer.arg("btnOk").toInt());
    if (gWebServer.hasArg("btnBack"))  c.btnBack     = static_cast<int8_t>(gWebServer.arg("btnBack").toInt());

    sysConfig.save();
    displayHal.applyConfig(c);
    inputMgr.applyConfig(c);
    gWebServer.send(200, "text/plain", "OK");
  });

  gWebServer.on("/api/key", HTTP_GET, []() {
    if (gWebServer.hasArg("k")) {
      const int k = gWebServer.arg("k").toInt();
      if (k >= KEY_UP && k <= KEY_BACK) {
        inputMgr.inject(static_cast<InputEvent>(k));
      }
    }
    gWebServer.send(200, "text/plain", "OK");
  });

  gWebServer.on("/api/cmd", HTTP_GET, []() {
    char resp[512] = "";
    if (gWebServer.hasArg("c")) {
      executeKernelCommand(gWebServer.arg("c").c_str(), resp, sizeof(resp));
    }
    gWebServer.send(200, "text/plain", resp);
  });

  gWebServer.on("/api/install", HTTP_POST, []() {
    if (gWebServer.hasArg("name") && gWebServer.hasArg("code")) {
      const bool ok = appMgr.importPackage(gWebServer.arg("name").c_str(),
                                           gWebServer.arg("code").c_str());
      gWebServer.send(ok ? 200 : 400, "text/plain", ok ? "Installed" : "Invalid filename");
    } else {
      gWebServer.send(400, "text/plain", "Bad Request");
    }
  });

  gWebServer.on("/api/delete", HTTP_POST, []() {
    if (gWebServer.hasArg("path")) {
      const bool ok = appMgr.deletePackage(gWebServer.arg("path").c_str());
      gWebServer.send(ok ? 200 : 404, "text/plain", ok ? "Deleted" : "Not Found");
    } else {
      gWebServer.send(400, "text/plain", "Bad Request");
    }
  });

  gWebServer.on("/export", HTTP_GET, []() {
    if (!gWebServer.hasArg("path")) {
      gWebServer.send(400, "text/plain", "Missing path");
      return;
    }
    const std::string path = gWebServer.arg("path").c_str();
    if (!app_pkg::isAllowedPackagePath(path) || !LittleFS.exists(path.c_str())) {
      gWebServer.send(404, "text/plain", "Not Found");
      return;
    }
    File f = LittleFS.open(path.c_str(), "r");
    const size_t slash = path.find_last_of('/');
    const String fname = (slash == std::string::npos) ? String(path.c_str())
                                                      : String(path.substr(slash + 1).c_str());
    gWebServer.sendHeader("Content-Disposition", "attachment; filename=" + fname);
    gWebServer.streamFile(f, "application/octet-stream");
    f.close();
  });

  gWebServer.on("/upload", HTTP_POST,
    []() {
      gWebServer.sendHeader("Location", "/");
      gWebServer.send(303);
    },
    []() {
      HTTPUpload& upload = gWebServer.upload();
      if (upload.status == UPLOAD_FILE_START) {
        std::string target;
        if (app_pkg::sanitizePackagePath(upload.filename.c_str(), target)) {
          gUploadFile = LittleFS.open(target.c_str(), "w");
        }
      } else if (upload.status == UPLOAD_FILE_WRITE) {
        if (gUploadFile) gUploadFile.write(upload.buf, upload.currentSize);
      } else if (upload.status == UPLOAD_FILE_END) {
        if (gUploadFile) gUploadFile.close();
        appMgr.scanPackages();
      }
    }
  );
}

}  // namespace

void startWebPortal() {
  if (gStarted) return;
  registerRoutes();
  gWebServer.begin();
  gStarted = true;
}

void stopWebPortal() {
  if (!gStarted) return;
  gWebServer.stop();
  gStarted = false;
}

void updateWebPortal() {
  if (gStarted && isWifiActive()) {
    gWebServer.handleClient();
  }
}

bool isWebPortalRunning() {
  return gStarted;
}

#endif  // USE_WIFI
