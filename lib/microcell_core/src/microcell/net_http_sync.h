#pragma once
#include <Arduino.h>
#include <Update.h>
#include <WebServer.h>
#include "log.h"
#include "net_shell.h"
#include "params.h"

namespace mc {

// Minimal built-in fallback Web UI so any microcell device gets Wi-Fi, Params, Logs, and OTA out of the box.
static const char DEFAULT_SHELL_HTML[] PROGMEM = R"HTML(<!DOCTYPE html>
<html lang="en"><head><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1">
<title>microcell Control</title>
<style>body{margin:0;padding:14px;font:14px/1.45 system-ui,sans-serif;background:#0f1217;color:#e5ebf4;max-width:760px;margin:0 auto}
.card{background:#181d25;border:1px solid #2a3240;border-radius:10px;padding:12px;margin-bottom:12px}
h2{margin:0 0 8px;font-size:1rem;color:#38bdf8}pre{background:#090b10;padding:8px;height:180px;overflow:auto;font:12px monospace;color:#b8f3c6}
button{background:#38bdf8;color:#06121c;font-weight:700;border:0;border-radius:6px;padding:6px 11px;cursor:pointer}
input,select{background:#0d1016;color:#e5ebf4;border:1px solid #2a3240;border-radius:6px;padding:5px 7px}</style></head>
<body><div class="card"><h2>microcell Device Console</h2><div id="params"></div></div>
<div class="card"><h2>Logs (UDP :5555)</h2><pre id="logs"></pre></div>
<div class="card"><h2>OTA Update</h2><input id="fw" type="file" accept=".bin"> <button onclick="up()">Flash</button> <span id="m"></span></div>
<script>
async function loadP(){const r=await fetch('/api/params');const ps=await r.json();const el=document.getElementById('params');el.innerHTML='';
ps.forEach(p=>{const d=document.createElement('div');d.style='margin:6px 0';d.innerHTML=`<b>${p.lbl}</b>: <input type="number" min="${p.min}" max="${p.max}" value="${p.val}" onchange="fetch('/api/params',{method:'POST',body:new URLSearchParams({id:'${p.id}',val:this.value})})">`;el.appendChild(d);});}
async function loadL(){const r=await fetch('/api/logs');if(r.ok)document.getElementById('logs').textContent=await r.text();}
function up(){const f=document.getElementById('fw').files[0];if(!f)return;const x=new XMLHttpRequest();x.open('POST','/update',true);
x.onload=()=>document.getElementById('m').textContent=x.status===200?'OK Rebooting':'Err';const fd=new FormData();fd.append('update',f,f.name);x.send(fd);}
loadP();loadL();setInterval(loadL,1500);
</script></body></html>)HTML";

// Opt-in synchronous Arduino WebServer adapter for mc::NetShell.
// Apps using ESPAsyncWebServer simply never include this header, avoiding both
// HTTP_GET/HTTP_POST macro collisions and unnecessary libWebServer compilation.
class NetHttpSync : public NetHttpAdapter {
public:
  using MountRoutesFn = void (*)(WebServer& server, NetShell& shell, void* ctx);

  explicit NetHttpSync(uint16_t port = 80) : server(port) {}

  void attachTo(NetShell& shell) {
    shell.setHttpAdapter(this);
  }

  void setCustomIndexHtml(const char* progmemHtml) { customHtml = progmemHtml; }

  void setRouteMounter(MountRoutesFn fn, void* ctx) {
    mountFn = fn;
    mountCtx = ctx;
  }

  void onStart(NetShell& shell) override {
    if (!routesRegistered) {
      routesRegistered = true;
      const char* hdrs[] = {"Content-Length"};
      server.collectHeaders(hdrs, 1);

      server.on("/", HTTP_GET, [this]() {
        server.send_P(200, "text/html", customHtml ? customHtml : DEFAULT_SHELL_HTML);
      });

      server.on("/api/params", HTTP_GET, [this, &shell]() {
        String j;
        j.reserve(512);
        if (ParamRegistry* p = shell.paramRegistry()) p->appendJsonArray(j);
        else j = "[]";
        server.send(200, "application/json", j);
      });

      server.on("/api/params", HTTP_POST, [this, &shell]() {
        ParamRegistry* p = shell.paramRegistry();
        if (!p) {
          server.send(404, "text/plain", "No params");
          return;
        }
        String id = server.arg("id");
        int32_t val = server.arg("val").toInt();
        if (p->setById(id.c_str(), val)) {
          shell.notifyConfigChanged();
          server.send(200, "text/plain", "OK");
        } else {
          server.send(404, "text/plain", "Unknown param");
        }
      });

      server.on("/api/wifi", HTTP_POST, [this, &shell]() {
        shell.saveWifiCredentials(server.arg("ssid"), server.arg("pass"), server.arg("host"));
        server.send(200, "text/plain", "Reconnecting");
      });

      server.on("/api/wifi/off", HTTP_POST, [this, &shell]() {
        server.send(200, "text/plain", "Disabling Wi-Fi");
        shell.requestStop(300);
      });

      server.on("/api/logs", HTTP_GET, [this]() {
        String out;
        log.dumpTo(out);
        server.send(200, "text/plain", out);
      });

      server.on("/api/logs/clear", HTTP_POST, [this]() {
        log.clear();
        server.send(200, "text/plain", "OK");
      });

#if !defined(MC_OTA_WIFI) || MC_OTA_WIFI
      // Unsigned, for development; release builds turn it off (MC_OTA_WIFI=0, docs/releases.md).
      server.on(
        "/update", HTTP_POST,
        [this, &shell]() {
          bool ok = !Update.hasError();
          server.send(ok ? 200 : 500, "text/plain", ok ? "OK" : Update.errorString());
          if (ok) {
            shell.setOtaProgress(true, 100);
            logPrintf("Web OTA success, rebooting");
            shell.requestReboot(500);
          } else {
            shell.setOtaProgress(false, 0);
            logPrintf("Web OTA error: %s", Update.errorString());
          }
        },
        [this, &shell]() {
          HTTPUpload& up = server.upload();
          if (up.status == UPLOAD_FILE_START) {
            shell.setOtaProgress(true, 0);
            otaExpectedBytes = static_cast<size_t>(server.header("Content-Length").toInt());
            logPrintf("Web OTA start: %s", up.filename.c_str());
            if (!Update.begin(UPDATE_SIZE_UNKNOWN)) {
              logPrintf("Update.begin failed: %s", Update.errorString());
            }
          } else if (up.status == UPLOAD_FILE_WRITE) {
            if (Update.write(up.buf, up.currentSize) != up.currentSize) {
              logPrintf("Update.write failed: %s", Update.errorString());
            }
            if (otaExpectedBytes > 0) {
              uint8_t pct = static_cast<uint8_t>(min<size_t>(99, (up.totalSize * 100ULL) / otaExpectedBytes));
              if (pct != shell.otaProgress()) {
                shell.setOtaProgress(true, pct);
              }
            }
          } else if (up.status == UPLOAD_FILE_END) {
            if (!Update.end(true)) {
              logPrintf("Update.end failed: %s", Update.errorString());
            }
          } else if (up.status == UPLOAD_FILE_ABORTED) {
            Update.abort();
            shell.setOtaProgress(false, 0);
            logPrintf("Web OTA aborted");
          }
        });
#else
      server.on("/update", HTTP_POST, [this]() {
        server.send(403, "text/plain", "updates over Wi-Fi are off in this build (MC_OTA_WIFI=0): update over USB with cell-universe or a full flash");
      });
#endif

      if (mountFn) {
        mountFn(server, shell, mountCtx);
      }
    }

    server.begin();
  }

  void onLoop(NetShell&) override {
    server.handleClient();
  }

  void onStop(NetShell&) override {
    server.stop();
  }

private:
  WebServer server;
  const char* customHtml = nullptr;
  MountRoutesFn mountFn = nullptr;
  void* mountCtx = nullptr;
  bool routesRegistered = false;
  size_t otaExpectedBytes = 0;
};

} // namespace mc
