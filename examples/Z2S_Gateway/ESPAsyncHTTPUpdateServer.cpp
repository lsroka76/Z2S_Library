#include <Arduino.h>
#include "StreamString.h"
#include "ESPAsyncHTTPUpdateServer.h"
#include <Ticker.h>

#ifdef ESP32
    #include <Update.h>
    #include <esp_partition.h>

    // Weak hooks fulfilled by GeminiProtocol.cpp on ESP32-S3 Host builds
    extern "C" bool z2s_ncp_ota_begin() __attribute__((weak));
    extern "C" bool z2s_ncp_ota_write(const uint8_t *data, size_t len) __attribute__((weak));
    extern "C" bool z2s_ncp_ota_end() __attribute__((weak));
    extern "C" bool z2s_ncp_ota_abort() __attribute__((weak));
    extern "C" bool z2s_zb_storage_begin() __attribute__((weak));
    extern "C" bool z2s_zb_storage_write(const uint8_t *data, size_t len) __attribute__((weak));
    extern "C" bool z2s_zb_storage_end() __attribute__((weak));
#elif defined(ESP8266)
    #include <flash_hal.h>
    #include <FS.h>
#else
    #error "This library only supports boards with an ESP8266 or ESP32 processor."
#endif

#ifndef ESPASYNCHTTPUPDATESERVER_SerialOutput
    #define ESPASYNCHTTPUPDATESERVER_SerialOutput Serial
#endif

#ifdef ESPASYNCHTTPUPDATESERVER_DEBUG
    #define Log(...) ESPASYNCHTTPUPDATESERVER_SerialOutput.printf(__VA_ARGS__)
#else
    #define Log(...)
#endif

static const char UPDATE_CENTER_HTML[] PROGMEM = R"rawliteral(<!DOCTYPE html>
<html lang="en">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>Z2S Update Center</title>
<style>
:root{--bg:#181b20;--card:#252a32;--text:#f1f5f9;--muted:#cbd5e1;--accent:#3b82f6;--emerald:#10b981;--alizarin:#e74c3c;--border:#374151}
*{box-sizing:border-box}
body{margin:0;font-family:-apple-system,BlinkMacSystemFont,"Segoe UI",Roboto,Helvetica,Arial,sans-serif;background:var(--bg);color:var(--text);font-size:13px;line-height:1.45}
header{background:#111317;border-bottom:1px solid var(--border);padding:12px 16px}
.hdr-inner{max-width:780px;margin:0 auto;display:flex;justify-content:space-between;align-items:center}
header h1{margin:0;font-size:16px;font-weight:700;letter-spacing:.5px;color:#fff}
main{max-width:780px;margin:18px auto;padding:0 16px;display:flex;flex-direction:column;gap:16px}
.panel{background:var(--card);border:1px solid var(--border);border-bottom:3px solid #111317;border-radius:6px;padding:16px;box-shadow:0 3px 6px rgba(0,0,0,.25)}
.panel.highlight{border-color:var(--accent)}
.panel-hdr{font-size:14px;font-weight:700;color:#fff;background:rgba(0,0,0,.22);padding:8px 12px;margin:-16px -16px 14px -16px;border-radius:5px 5px 0 0;border-bottom:1px solid var(--border);display:flex;justify-content:space-between;align-items:center}
.badge{font-size:11px;padding:2px 8px;border-radius:10px;background:#1e293b;color:#93c5fd;border:1px solid #3b82f6}
.desc{color:var(--muted);font-size:12px;margin:0 0 12px 0}
.row{display:flex;flex-wrap:wrap;gap:10px;align-items:center}
input[type=file]{background:#14171c;color:var(--text);border:1px solid #4b5563;border-radius:4px;padding:6px 10px;font-size:12px;flex:1 1 240px}
select{background:#14171c;color:#fff;border:1px solid #4b5563;border-radius:4px;padding:6px 10px;font-size:12.5px;height:35px}
.btn{background:#3b4252;color:#fff;border:1px solid #4c566a;border-bottom:3px solid #2e3440;border-radius:4px;padding:0 16px;height:35px;font-size:12px;font-weight:600;cursor:pointer;transition:all .12s;display:inline-flex;align-items:center;justify-content:center;text-decoration:none}
.btn:hover{background:#434c5e;border-color:#60a5fa}
.btn:disabled{opacity:.5;cursor:not-allowed}
.btn.primary{background:#2563eb;border-color:#3b82f6;border-bottom-color:#1d4ed8}
.btn.primary:hover{background:#3b82f6}
.btn.emerald{background:#059669;border-color:#10b981;border-bottom-color:#065f46}
.btn.emerald:hover{background:#10b981}
.prog-wrap{display:none;background:#14171c;border:1px solid var(--border);border-radius:4px;margin-top:12px;overflow:hidden;height:22px}
.prog-bar{width:0%;height:100%;background:var(--accent);color:#fff;font-size:11px;font-weight:700;display:flex;align-items:center;justify-content:center;transition:width .15s}
.status{margin-top:10px;font-size:12.5px;font-weight:600;min-height:18px}
.status.ok{color:var(--emerald)}
.status.err{color:var(--alizarin)}
table.vt{width:100%;border-collapse:collapse;margin:0 0 4px 0;font-size:12.5px}
table.vt th{text-align:left;color:var(--muted);font-weight:600;padding:6px 8px;border-bottom:1px solid var(--border)}
table.vt td{padding:7px 8px;border-bottom:1px solid #2f3640;vertical-align:middle}
table.vt td:last-child{text-align:right;width:1%}
.newer{color:var(--emerald);font-weight:700}
.sw{display:inline-flex;align-items:center;gap:6px;color:var(--muted);font-size:12px;margin-left:auto;cursor:pointer}
.sw input{width:16px;height:16px;accent-color:var(--accent)}
</style>
</head>
<body>
<header>
  <div class="hdr-inner">
    <h1>ZIGBEE ⇄ SUPLA UPDATE CENTER</h1>
    <button class="btn" onclick="location.href='/'">← Back to Control Panel</button>
  </div>
</header>
<main>
  <section class="panel" id="sec-gh">
    <div class="panel-hdr">
      <span>1. Online Update (GitHub)</span>
      <span class="badge" id="gh-variant">GitHub</span>
    </div>
    <p class="desc">Checks the latest release on GitHub; the gateway downloads and installs the update itself. A backup can be saved first.</p>
    <table class="vt">
      <tr><th>Component</th><th>Installed</th><th>Latest</th><th></th></tr>
      <tr><td>Gateway</td><td id="gh-gw-cur">-</td><td id="gh-gw-latest">-</td>
        <td><button class="btn primary" id="gh-gw-btn" onclick="ghInstall('gateway')" disabled>Install</button></td></tr>
      <tr id="gh-ncp-row" style="display:none"><td>C6 NCP</td><td id="gh-ncp-cur">-</td><td id="gh-ncp-latest">-</td>
        <td><button class="btn primary" id="gh-ncp-btn" onclick="ghInstall('ncp')" disabled>Install</button></td></tr>
    </table>
    <div class="row" style="margin-top:12px">
      <button class="btn" id="gh-check-btn" onclick="ghCheck()">Check for updates</button>
      <button class="btn emerald" id="gh-all-btn" onclick="ghInstall('all')" style="display:none" disabled>Update all</button>
      <button class="btn" id="gh-ncp-reset-btn" onclick="ghNcpReset()" style="display:none" title="Clears a stuck C6 OTA session and restarts the C6 NCP. The gateway restarts after it. Zigbee network and paired devices are kept.">Restart C6 NCP</button>
      <label class="sw" title="Updates started from Supla Cloud install without a partition backup. Updates from this page are always allowed."><input type="checkbox" id="gh-cloud" onchange="ghCloud(this.checked)">Allow updates from Supla Cloud (no backup)</label>
    </div>
    <div class="prog-wrap" id="gh-prog-wrap"><div class="prog-bar" id="gh-prog-bar">0%</div></div>
    <div class="status" id="gh-status"></div>
  </section>

  <section class="panel" id="sec-fw">
    <div class="panel-hdr">
      <span>2. Manual Firmware & Partition Update</span>
      <span class="badge">ESP32 OTA</span>
    </div>
    <p class="desc">Select a target image (<b>.bin</b>) and click <b>Start Gateway Update</b>. You will be offered an optional partition backup before flashing.</p>
    <div class="row">
      <select id="fw-type">
        <option value="firmware">Gateway Firmware (.bin)</option>
        <option value="filesystem">Gateway Filesystem (.bin)</option>
)rawliteral"
#if CONFIG_IDF_TARGET_ESP32S3
R"rawliteral(
        <option value="ncp">C6 NCP Firmware (.bin)</option>
        <option value="zb_storage">C6 ZigBee Storage Restore (16KB / 64KB .bin)</option>
)rawliteral"
#endif
R"rawliteral(
      </select>
      <input type="file" id="fw-file" accept=".bin,.bin.gz">
      <button class="btn primary" id="fw-btn" onclick="uploadGateway()">Start Gateway Update</button>
    </div>
    <div class="prog-wrap" id="fw-prog-wrap"><div class="prog-bar" id="fw-prog-bar">0%</div></div>
    <div class="status" id="fw-status"></div>
  </section>

  <section class="panel" id="sec-zb">
    <div class="panel-hdr">
      <span>3. ZigBee Device OTA File</span>
      <span class="badge">LittleFS /zigbee_ota</span>
    </div>
    <p class="desc">Upload a ZigBee device OTA firmware file (<b>.ota</b> / <b>.zigbee</b>) to the gateway's local storage. Once uploaded, you can trigger the OTA upgrade in the <b>ZigBee devices</b> tab.</p>
    <div class="desc" id="zb-info">Checking uploaded file...</div>
    <div class="row">
      <input type="file" id="zb-file" accept=".ota,.zigbee,.bin,*/*">
      <button class="btn emerald" id="zb-btn" onclick="uploadZigbeeOta()">Upload ZigBee OTA File</button>
      <button class="btn" id="zb-clear-btn" onclick="clearZigbeeOta()" disabled>Clear uploaded file</button>
    </div>
    <div class="prog-wrap" id="zb-prog-wrap"><div class="prog-bar" id="zb-prog-bar">0%</div></div>
    <div class="status" id="zb-status"></div>
  </section>

  <section class="panel" id="sec-bk">
    <div class="panel-hdr">
      <span>4. Partition Backup</span>
      <span class="badge">NVS / LittleFS / ZigBee</span>
    </div>
    <p class="desc">Download raw backups of gateway configuration and ZigBee coordinator storage directly to your computer.</p>
    <div class="row">
      <button class="btn primary" data-bk-btn onclick="runManualBackup(['nvs','spiffs','zb_storage'])">Backup All Partitions</button>
      <button class="btn" data-bk-btn onclick="runManualBackup(['nvs'])">NVS</button>
      <button class="btn" data-bk-btn onclick="runManualBackup(['spiffs'])">LittleFS (spiffs)</button>
      <button class="btn" data-bk-btn onclick="runManualBackup(['zb_storage'])">ZigBee (zb_storage)</button>
    </div>
    <div class="prog-wrap" id="bk-prog-wrap"><div class="prog-bar" id="bk-prog-bar">0%</div></div>
    <div class="status" id="bk-status"></div>
  </section>
</main>
<script src="/z2s_backup.js"></script>
<script>
if(location.hash==="#zigbee"){
  const el=document.getElementById("sec-zb");
  if(el){el.classList.add("highlight");el.scrollIntoView({behavior:"smooth"});}
}

function runUpload(url,fileInputId,fieldName,btnId,wrapId,barId,statusId,onSuccess){
  const fileEl=document.getElementById(fileInputId);
  const btn=document.getElementById(btnId);
  const wrap=document.getElementById(wrapId);
  const bar=document.getElementById(barId);
  const st=document.getElementById(statusId);
  if(!fileEl.files||!fileEl.files[0]){
    st.className="status err";
    st.textContent="Please select a file first!";
    return;
  }
  const fd=new FormData();
  fd.append(fieldName,fileEl.files[0],fileEl.files[0].name);
  btn.disabled=true;
  wrap.style.display="block";
  bar.style.width="0%";
  bar.textContent="0%";
  st.className="status";
  st.textContent="Uploading...";

  const xhr=new XMLHttpRequest();
  xhr.upload.addEventListener("progress",function(e){
    if(e.lengthComputable){
      const p=Math.round((e.loaded/e.total)*100)+"%";
      bar.style.width=p;
      bar.textContent=p;
    }
  });
  xhr.onreadystatechange=function(){
    if(xhr.readyState===4){
      btn.disabled=false;
      if(xhr.status===200&&!xhr.responseText.includes("Update error")&&!xhr.responseText.includes("aborted")){
        st.className="status ok";
        onSuccess(st,xhr.responseText);
      }else{
        st.className="status err";
        st.textContent="Upload failed: "+(xhr.responseText||("HTTP "+xhr.status));
      }
    }
  };
  xhr.open("POST",url,true);
  xhr.send(fd);
}

function uploadGateway(){
  const fileEl=document.getElementById("fw-file");
  const st=document.getElementById("fw-status");
  if(!fileEl.files||!fileEl.files[0]){
    st.className="status err";
    st.textContent="Please select a file first!";
    return;
  }
  const type=document.getElementById("fw-type").value;
  const partitions=(type==="ncp"||type==="zb_storage")?["zb_storage"]:window.Z2SBackup.PARTITIONS;
  const labels={
    firmware:"Gateway Firmware Update",
    filesystem:"Gateway Filesystem Update",
    ncp:"C6 NCP Firmware Update",
    zb_storage:"C6 ZigBee Storage Restore"
  };
  window.Z2SBackup.confirmAndRun({
    title:labels[type]||"Gateway Update",
    actionLabel:"Update",
    partitions:partitions,
    onProceed:function(){
      runUpload("/update?name="+encodeURIComponent(type),"fw-file",type,"fw-btn","fw-prog-wrap","fw-prog-bar","fw-status",function(st){
        let sec=15;
        st.textContent=`Update successful! Rebooting gateway (${sec}s)...`;
        const timer=setInterval(function(){
          sec--;
          if(sec<=0){clearInterval(timer);location.href="/";}
          else st.textContent=`Update successful! Rebooting gateway (${sec}s)...`;
        },1000);
      });
    }
  });
}

function uploadZigbeeOta(){
  runUpload("/upload_zigbee_ota","zb-file","data","zb-btn","zb-prog-wrap","zb-prog-bar","zb-status",function(st,resp){
    st.textContent="ZigBee OTA file uploaded ("+resp+")! Ready for OTA in ZigBee devices tab.";
    zbInfo();
  });
}

function zbInfo(){
  const el=document.getElementById("zb-info");
  const btn=document.getElementById("zb-clear-btn");
  fetch("/zigbee_ota/info",{cache:"no-store"}).then(r=>r.json()).then(i=>{
    if(!i.present){
      el.textContent="No ZigBee OTA file uploaded.";
      btn.disabled=true;
      return;
    }
    el.textContent="Uploaded file: "+i.size.toLocaleString()+" B | manufacturer "+i.mfr+
      " | image type "+i.type+" | file version "+i.ver+(i.valid?"":" | header not recognised")+
      (i.busy?" | transfer to a device in progress":"");
    btn.disabled=!!i.busy;
  }).catch(()=>{el.textContent="";btn.disabled=true;});
}

function clearZigbeeOta(){
  const st=document.getElementById("zb-status");
  if(!confirm("Delete the uploaded ZigBee OTA file?"))return;
  fetch("/zigbee_ota/clear",{method:"POST"}).then(r=>r.text().then(t=>({ok:r.ok,t:t}))).then(r=>{
    st.className="status "+(r.ok?"ok":"err");
    st.textContent=r.ok?"ZigBee OTA file deleted.":("Delete failed: "+r.t);
    zbInfo();
  }).catch(()=>{st.className="status err";st.textContent="Delete failed: no response";});
}

/* ---------- Online update (GitHub) ---------- */
let ghTimer=null,ghRebooting=false;

function ghSet(id,txt,cls){const e=document.getElementById(id);e.textContent=txt;e.className=cls||"";}

function ghRender(s){
  const running=s.busy||s.job.s==="running";
  document.getElementById("gh-variant").textContent="GitHub | "+s.variant;
  ghSet("gh-gw-cur",s.ver);
  ghSet("gh-gw-latest",s.gw.latest||(s.checked?"?":"-"),s.gw.newer?"newer":"");
  const gwBtn=document.getElementById("gh-gw-btn");
  gwBtn.disabled=running||!s.hw||!s.gw.newer;
  gwBtn.title=s.hw?"":"This hardware can't install updates over the air";

  document.getElementById("gh-ncp-row").style.display=s.ncp_sup?"":"none";
  document.getElementById("gh-all-btn").style.display=s.ncp_sup?"":"none";
  const rstBtn=document.getElementById("gh-ncp-reset-btn");
  rstBtn.style.display=s.ncp_sup?"":"none";
  rstBtn.disabled=running;
  if(s.ncp_sup){
    ghSet("gh-ncp-cur",s.ncp.known?s.ncp.cur:"unknown");
    ghSet("gh-ncp-latest",s.ncp.latest||(s.checked?"?":"-"),s.ncp.newer?"newer":"");
    document.getElementById("gh-ncp-btn").disabled=running||!s.ncp.newer;
    document.getElementById("gh-all-btn").disabled=running||!(s.ncp.newer||(s.hw&&s.gw.newer));
  }
  document.getElementById("gh-check-btn").disabled=running;
  const cloud=document.getElementById("gh-cloud");
  cloud.checked=!!s.cloud;
  cloud.disabled=!s.hw||running;

  const wrap=document.getElementById("gh-prog-wrap");
  const bar=document.getElementById("gh-prog-bar");
  const flashing=running&&(s.job.t==="gateway"||s.job.t==="ncp");
  wrap.style.display=flashing?"block":"none";
  if(flashing){
    const p=s.job.total>0?Math.min(100,Math.round(s.job.cur*100/s.job.total)):0;
    bar.style.width=p+"%";
    bar.textContent=s.job.total>0?p+"%":"...";
  }

  const st=document.getElementById("gh-status");
  if(!ghRebooting){
    st.className="status"+(s.job.s==="success"?" ok":s.job.s==="failed"?" err":"");
    let msg=s.job.msg||"";
    if(!running&&s.checked&&s.check_err&&s.job.t==="check")msg+=" ("+s.check_err+")";
    st.textContent=msg;
  }

  const restarting=s.job.s==="success"&&(s.job.t==="gateway"||s.job.t==="ncp"||s.job.t==="ncp_reset")&&!running;
  if(restarting&&!ghRebooting){
    ghRebooting=true;
    let sec=30;
    const tick=()=>{
      st.className="status ok";
      st.textContent=s.job.msg+" Reloading in "+sec+" s...";
      if(--sec<0)location.href="/update";else setTimeout(tick,1000);
    };
    tick();
  }
  return running;
}

function ghRefresh(){
  clearTimeout(ghTimer);
  fetch("/ota/status",{cache:"no-store"}).then(r=>r.json()).then(s=>{
    if(ghRender(s))ghTimer=setTimeout(ghRefresh,1000);
  }).catch(()=>{if(!ghRebooting)ghTimer=setTimeout(ghRefresh,3000);});
}

function ghPost(url,onDone){
  return fetch(url,{method:"POST"}).then(r=>r.text().then(t=>({ok:r.ok,t:t}))).then(r=>{
    if(!r.ok){
      const st=document.getElementById("gh-status");
      st.className="status err";
      st.textContent=r.t||"Request failed";
    }
    if(onDone)onDone(r);
    setTimeout(ghRefresh,300);
  }).catch(()=>setTimeout(ghRefresh,1000));
}

function ghCheck(){ghPost("/ota/check");}

function ghInstall(target){
  const titles={gateway:"GitHub Gateway Firmware Update",ncp:"GitHub C6 NCP Firmware Update",all:"GitHub Update (C6 NCP + Gateway)"};
  window.Z2SBackup.confirmAndRun({
    title:titles[target],
    actionLabel:"Update",
    partitions:(target==="ncp")?["zb_storage"]:window.Z2SBackup.PARTITIONS,
    onProceed:function(){ghPost("/ota/install?target="+target);}
  });
}

function ghNcpReset(){
  if(!confirm("Restart the C6 NCP?\n\nA stuck C6 firmware update session is cleared first. The gateway restarts after the C6. The Zigbee network and paired devices are kept."))return;
  ghPost("/ota/ncp_reset");
}

function ghCloud(on){ghPost("/ota/cloud?on="+(on?1:0));}

ghRefresh();
zbInfo();

async function runManualBackup(labels){
  const btns=document.querySelectorAll("[data-bk-btn]");
  const wrap=document.getElementById("bk-prog-wrap");
  const bar=document.getElementById("bk-prog-bar");
  const st=document.getElementById("bk-status");
  btns.forEach(b=>b.disabled=true);
  wrap.style.display="block";
  bar.style.width="0%";
  bar.textContent="0%";
  st.className="status";
  st.textContent="Starting partition backup...";
  const res=await window.Z2SBackup.backupPartitions(labels,(name,pct,idx,total)=>{
    const overall=Math.round(((idx+pct/100)/total)*100);
    bar.style.width=overall+"%";
    bar.textContent=overall+"%";
    st.textContent=`Downloading ${name} (${pct}%)...`;
  });
  btns.forEach(b=>b.disabled=false);
  if(res.ok){
    st.className="status ok";
    st.textContent="Backup completed: "+labels.join(", ");
  }else{
    st.className="status err";
    st.textContent="Backup failed: "+res.failed.join(", ");
  }
}
</script>
</body>
</html>)rawliteral";

static const char successResponse[] PROGMEM =
    R"(<meta content="15;URL=/" http-equiv="refresh">Update Success! Rebooting...)";

Ticker restartTimer;

ESPAsyncHTTPUpdateServer::ESPAsyncHTTPUpdateServer()
{
    _server = NULL;
    _username = emptyString;
    _password = emptyString;
    _authenticated = false;
    _updateType = UpdateType::FIRMWARE;
    _updateResult = UpdateResult::UPDATE_OK;
}

void ESPAsyncHTTPUpdateServer::setup(AsyncWebServer *server, const String &path, const String &username, const String &password)
{
    _server = server;
    _username = username;
    _password = password;

    _server->on(path.c_str(), HTTP_GET, [&](AsyncWebServerRequest *request) {
        if (_username.length() > 0 && _password.length() > 0) {
            if (!request->authenticate(_username.c_str(), _password.c_str())) {
                return request->requestAuthentication();
            }
        }
        request->send_P(200, "text/html", UPDATE_CENTER_HTML);
    });

    // No CORS headers: only pages served by the gateway itself may upload
    // (other sites are also stopped by the Z2S_ESPUI request guard).
    _server->on(path.c_str(), HTTP_OPTIONS, [&](AsyncWebServerRequest *request) {
        AsyncWebServerResponse *response = request->beginResponse(200, "text/plain", "y");
        request->send(response);

        _authenticated = (_username.length() == 0 || _password.length() == 0 ||
                          request->authenticate(_username.c_str(), _password.c_str()));
    });

    _server->on(
        path.c_str(), HTTP_POST,
        [&](AsyncWebServerRequest *request) {
            if (!_authenticated) {
                return request->requestAuthentication();
            }

            if (_updateResult != UpdateResult::UPDATE_OK) {
                String errMsg = (_updaterError.length() > 0)
                    ? (String(F("Update error: ")) + _updaterError)
                    : String(F("Update aborted by server."));
                AsyncWebServerResponse *response = request->beginResponse(200, "text/html", errMsg);
                response->addHeader("Connection", "close");
                request->send(response);
            } else {
                request->send_P(200, "text/html", successResponse);
                // When onUpdateEnd is registered, it handles clean soft restart on loopTask.
                if (onUpdateEnd == NULL) {
                    Log("Rebooting...\n");
                    restartTimer.once_ms(1000, []() { ESP.restart(); });
                }
            }
        },
        [&](AsyncWebServerRequest *request, String filename, size_t index, uint8_t *data, size_t len, bool final) {
            const AsyncWebParameter *pName = request->getParam("name");
            if (pName && strcmp(pName->value().c_str(), "filesystem") == 0) {
                _updateType = UpdateType::FILE_SYSTEM;
            } else if (pName && strcmp(pName->value().c_str(), "ncp") == 0) {
                _updateType = UpdateType::NCP_FIRMWARE;
            } else if (pName && strcmp(pName->value().c_str(), "zb_storage") == 0) {
                _updateType = UpdateType::ZB_STORAGE;
            } else {
                _updateType = UpdateType::FIRMWARE;
            }

            if (!index) {
                _updaterError.clear();

                _authenticated = (_username.length() == 0 || _password.length() == 0 ||
                                  request->authenticate(_username.c_str(), _password.c_str()));
                if (!_authenticated) {
                    Log("Unauthenticated Update\n");
                    return;
                }

                _updateResult = UpdateResult::UPDATE_OK;
                if (onUpdateBegin) {
                    onUpdateBegin(_updateType, _updateResult);
                    if (_updateResult != UpdateResult::UPDATE_OK) {
                        Log("Update aborted by server: %d\n", _updateResult);
                        if (onUpdateEnd) onUpdateEnd(_updateType, _updateResult);
                        return;
                    }
                }

                Log("Update: %s (type=%d)\n", filename.c_str(), (int)_updateType);

                if (_updateType == UpdateType::NCP_FIRMWARE) {
                    if (!z2s_ncp_ota_begin || !z2s_ncp_ota_begin()) {
                        _updaterError = F("C6 NCP OTA begin failed");
                        _updateResult = UpdateResult::UPDATE_ERROR;
                        if (onUpdateEnd) onUpdateEnd(_updateType, _updateResult);
                    }
                } else if (_updateType == UpdateType::ZB_STORAGE) {
                    if (!z2s_zb_storage_begin || !z2s_zb_storage_begin()) {
                        _updaterError = F("C6 zb_storage stage begin failed");
                        _updateResult = UpdateResult::UPDATE_ERROR;
                        if (onUpdateEnd) onUpdateEnd(_updateType, _updateResult);
                    }
                } else if (_updateType == UpdateType::FILE_SYSTEM) {
                    size_t fsSize = UPDATE_SIZE_UNKNOWN;
                    const esp_partition_t *part = esp_partition_find_first(
                        ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_DATA_SPIFFS, nullptr);
                    if (part) fsSize = part->size;
                    if (!Update.begin(fsSize, U_SPIFFS)) {
                        _setUpdaterError();
                    }
                } else {
                    uint32_t maxSketchSpace = (ESP.getFreeSketchSpace() - 0x1000) & 0xFFFFF000;
                    if (!Update.begin(maxSketchSpace, U_FLASH)) {
                        _setUpdaterError();
                    }
                }
            }

            if (_authenticated && len && _updateResult == UpdateResult::UPDATE_OK) {
                if (_updateType == UpdateType::NCP_FIRMWARE) {
                    if (!z2s_ncp_ota_write || !z2s_ncp_ota_write(data, len)) {
                        if (z2s_ncp_ota_abort) z2s_ncp_ota_abort();
                        _updaterError = F("C6 NCP OTA write failed");
                        _updateResult = UpdateResult::UPDATE_ERROR;
                        if (onUpdateEnd) onUpdateEnd(_updateType, _updateResult);
                    }
                } else if (_updateType == UpdateType::ZB_STORAGE) {
                    if (!z2s_zb_storage_write || !z2s_zb_storage_write(data, len)) {
                        _updaterError = F("C6 zb_storage write failed");
                        _updateResult = UpdateResult::UPDATE_ERROR;
                        if (onUpdateEnd) onUpdateEnd(_updateType, _updateResult);
                    }
                } else if (Update.write(data, len) != len) {
                    _setUpdaterError();
                }
            }

            if (_authenticated && final && _updateResult == UpdateResult::UPDATE_OK) {
                if (_updateType == UpdateType::NCP_FIRMWARE) {
                    if (z2s_ncp_ota_end && z2s_ncp_ota_end()) {
                        _updateResult = UpdateResult::UPDATE_OK;
                        if (onUpdateEnd) onUpdateEnd(_updateType, _updateResult);
                    } else {
                        _updaterError = F("C6 NCP OTA end failed");
                        _updateResult = UpdateResult::UPDATE_ERROR;
                        if (onUpdateEnd) onUpdateEnd(_updateType, _updateResult);
                    }
                } else if (_updateType == UpdateType::ZB_STORAGE) {
                    if (z2s_zb_storage_end && z2s_zb_storage_end()) {
                        _updateResult = UpdateResult::UPDATE_OK;
                        if (onUpdateEnd) onUpdateEnd(_updateType, _updateResult);
                    } else {
                        _updaterError = F("C6 zb_storage restore failed (check 16KB/64KB size)");
                        _updateResult = UpdateResult::UPDATE_ERROR;
                        if (onUpdateEnd) onUpdateEnd(_updateType, _updateResult);
                    }
                } else if (Update.end(true)) {
                    Log("Update Success.\n");
                    _updateResult = UpdateResult::UPDATE_OK;
                    if (onUpdateEnd) onUpdateEnd(_updateType, _updateResult);
                } else {
                    _setUpdaterError();
                }
            }
        });
}

void ESPAsyncHTTPUpdateServer::_setUpdaterError()
{
#ifdef ESPASYNCHTTPUPDATESERVER_DEBUG
    Update.printError(ESPASYNCHTTPUPDATESERVER_SerialOutput);
#endif
    StreamString str;
    Update.printError(str);
    _updaterError = str.c_str();

    _updateResult = UpdateResult::UPDATE_ERROR;
    if (onUpdateEnd) {
        onUpdateEnd(_updateType, _updateResult);
    }
}