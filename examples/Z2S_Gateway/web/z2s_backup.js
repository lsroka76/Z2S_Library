
(function(){
  const PARTITIONS = ["nvs", "spiffs", "zb_storage"];

  // An S3 running without the C6 NCP has no zb_storage to back up:
  // /ota/status reports zb = 0. Changed in place - pages keep the reference.
  fetch("/ota/status", { cache: "no-store" }).then(r => r.json()).then(s => {
    if (s && s.zb === 0) {
      const i = PARTITIONS.indexOf("zb_storage");
      if (i >= 0) PARTITIONS.splice(i, 1);
    }
  }).catch(() => {});

  function ensureModal(){
    let ov = document.getElementById("z2s-bk-overlay");
    if (ov) return ov;
    const style = document.createElement("style");
    style.textContent =
      "#z2s-bk-overlay{position:fixed;inset:0;background:rgba(0,0,0,.72);z-index:9999;display:none;align-items:center;justify-content:center;padding:16px}" +
      "#z2s-bk-box{background:var(--card);border:1px solid var(--border);border-bottom:3px solid var(--edge);border-radius:8px;max-width:440px;width:100%;padding:16px;color:var(--text);font-family:-apple-system,BlinkMacSystemFont,'Segoe UI',Roboto,Arial,sans-serif;box-shadow:0 12px 32px rgba(0,0,0,.55)}" +
      "#z2s-bk-title{font-size:15px;font-weight:700;margin:0 0 8px 0;color:var(--strong)}" +
      "#z2s-bk-msg{font-size:12.5px;color:var(--muted);margin:0 0 12px 0;line-height:1.45}" +
      "#z2s-bk-pwrap{display:none;background:var(--field);border:1px solid var(--border);border-radius:4px;overflow:hidden;height:20px;margin-bottom:8px}" +
      "#z2s-bk-pbar{width:0%;height:100%;background:var(--accent);color:#fff;font-size:11px;font-weight:700;display:flex;align-items:center;justify-content:center;transition:width .12s}" +
      "#z2s-bk-st{font-size:12px;min-height:16px;margin-bottom:12px;color:var(--muted)}" +
      "#z2s-bk-st.err{color:var(--bad)}" +
      "#z2s-bk-st.ok{color:var(--ok)}" +
      "#z2s-bk-btns{display:flex;flex-wrap:wrap;gap:8px;justify-content:flex-end}" +
      ".z2s-bk-btn{border-radius:4px;padding:0 12px;height:34px;font-size:12px;font-weight:600;cursor:pointer;color:#fff;border:1px solid var(--btn-b);border-bottom:3px solid var(--btn-e);background:var(--btn)}" +
      ".z2s-bk-btn:hover{background:var(--btn-h)}" +
      ".z2s-bk-btn:disabled{opacity:.5;cursor:not-allowed}" +
      ".z2s-bk-btn.primary{background:#2563eb;border-color:#3b82f6;border-bottom-color:#1d4ed8}" +
      ".z2s-bk-btn.primary:hover{background:#3b82f6}" +
      ".z2s-bk-btn.emerald{background:#059669;border-color:#10b981;border-bottom-color:#065f46}" +
      ".z2s-bk-btn.emerald:hover{background:#10b981}" +
      ".z2s-bk-btn.danger{background:#c0392b;border-color:#e74c3c;border-bottom-color:#922b21}" +
      ".z2s-bk-btn.danger:hover{background:#e74c3c}";
    document.head.appendChild(style);

    ov = document.createElement("div");
    ov.id = "z2s-bk-overlay";
    ov.innerHTML =
      "<div id='z2s-bk-box'>" +
        "<div id='z2s-bk-title'></div>" +
        "<div id='z2s-bk-msg'></div>" +
        "<div id='z2s-bk-pwrap'><div id='z2s-bk-pbar'>0%</div></div>" +
        "<div id='z2s-bk-st'></div>" +
        "<div id='z2s-bk-btns'>" +
          "<button type='button' class='z2s-bk-btn danger' id='z2s-bk-cancel'>Cancel</button>" +
          "<button type='button' class='z2s-bk-btn emerald' id='z2s-bk-skip'></button>" +
          "<button type='button' class='z2s-bk-btn primary' id='z2s-bk-do'></button>" +
        "</div>" +
      "</div>";
    document.body.appendChild(ov);
    return ov;
  }

  async function downloadPartition(label, onProgress){
    if (onProgress) onProgress(label, 0);
    const res = await fetch("/partition?label=" + encodeURIComponent(label), { cache: "no-store" });
    if (!res.ok) throw new Error(label + " (HTTP " + res.status + ")");
    const total = parseInt(res.headers.get("content-length") || "0", 10);
    const reader = res.body.getReader();
    const chunks = [];
    let loaded = 0;
    while (true) {
      const { done, value } = await reader.read();
      if (done) break;
      chunks.push(value);
      loaded += value.length;
      if (total > 0 && onProgress) {
        onProgress(label, Math.min(100, Math.round((loaded / total) * 100)));
      }
    }
    if (onProgress) onProgress(label, 100);
    const blobUrl = window.URL.createObjectURL(new Blob(chunks, { type: "application/octet-stream" }));
    const a = document.createElement("a");
    a.style.display = "none";
    a.href = blobUrl;
    a.download = window.location.hostname.replace(".local", "") + "_" + label + "_backup.bin";
    document.body.appendChild(a);
    a.click();
    window.URL.revokeObjectURL(blobUrl);
    a.remove();
    await new Promise(r => setTimeout(r, 350));
  }

  async function backupPartitions(labels, onProgress){
    const list = (Array.isArray(labels) && labels.length) ? labels : PARTITIONS;
    const failed = [];
    for (let i = 0; i < list.length; i++) {
      const lbl = list[i];
      try {
        await downloadPartition(lbl, (name, pct) => {
          if (onProgress) onProgress(name, pct, i, list.length);
        });
      } catch (e) {
        failed.push(e.message || lbl);
      }
    }
    return { ok: failed.length === 0, failed };
  }

  function confirmAndRun(opts){
    const ov = ensureModal();
    const titleEl = document.getElementById("z2s-bk-title");
    const msgEl   = document.getElementById("z2s-bk-msg");
    const pwrap   = document.getElementById("z2s-bk-pwrap");
    const pbar    = document.getElementById("z2s-bk-pbar");
    const stEl    = document.getElementById("z2s-bk-st");
    const btnDo   = document.getElementById("z2s-bk-do");
    const btnSkip = document.getElementById("z2s-bk-skip");
    const btnCan  = document.getElementById("z2s-bk-cancel");

    const labels = (opts && opts.partitions && opts.partitions.length) ? opts.partitions : PARTITIONS;
    const verb   = (opts && opts.actionLabel) ? opts.actionLabel : "Update";

    titleEl.textContent = (opts && opts.title) ? opts.title : "Firmware Update Backup";
    msgEl.innerHTML = "Do you want to back up partitions (<b>" + labels.join(", ") + "</b>) before starting the update?";
    pwrap.style.display = "none";
    pbar.style.width = "0%";
    pbar.textContent = "0%";
    stEl.className = "";
    stEl.textContent = "";

    btnDo.textContent = "Backup & " + verb;
    btnSkip.textContent = verb + " without Backup";
    btnDo.disabled = false;
    btnSkip.disabled = false;
    btnCan.disabled = false;
    btnDo.style.display = "";

    let busy = false;
    const close = () => {
      if (busy) return;
      ov.style.display = "none";
      document.removeEventListener("keydown", onKey);
    };
    const onKey = (e) => { if (e.key === "Escape") close(); };
    document.addEventListener("keydown", onKey);

    ov.onclick = (e) => { if (e.target === ov) close(); };
    btnCan.onclick = () => { close(); if (opts && opts.onCancel) opts.onCancel(); };
    btnSkip.onclick = () => {
      if (busy) return;
      ov.style.display = "none";
      document.removeEventListener("keydown", onKey);
      if (opts && opts.onProceed) opts.onProceed(false);
    };
    btnDo.onclick = async () => {
      if (busy) return;
      busy = true;
      btnDo.disabled = true;
      btnSkip.disabled = true;
      btnCan.disabled = true;
      pwrap.style.display = "block";
      stEl.className = "";
      stEl.textContent = "Starting backup...";

      const res = await backupPartitions(labels, (name, pct, idx, total) => {
        const overall = Math.round(((idx + pct / 100) / total) * 100);
        pbar.style.width = overall + "%";
        pbar.textContent = overall + "%";
        stEl.textContent = "Backing up " + name + " (" + pct + "%)...";
      });

      busy = false;
      if (res.ok) {
        stEl.className = "ok";
        stEl.textContent = "Backup complete! Starting update...";
        setTimeout(() => {
          ov.style.display = "none";
          document.removeEventListener("keydown", onKey);
          if (opts && opts.onProceed) opts.onProceed(true);
        }, 350);
      } else {
        stEl.className = "err";
        stEl.textContent = "Backup failed: " + res.failed.join(", ");
        btnDo.textContent = "Retry Backup";
        btnSkip.textContent = "Continue Anyway";
        btnDo.disabled = false;
        btnSkip.disabled = false;
        btnCan.disabled = false;
      }
    };

    ov.style.display = "flex";
  }

  window.Z2SBackup = { PARTITIONS, downloadPartition, backupPartitions, confirmAndRun };
})();
