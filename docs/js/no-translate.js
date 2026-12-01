// Browser translators (Chrome, Edge) skip elements marked translate="no".
// Code, GUI labels (written as `code` in the Markdown) and key names stay
// exactly as they appear in the gateway's web GUI.
function z2sMarkNoTranslate() {
  document.querySelectorAll("code, pre, kbd").forEach(function (el) {
    el.setAttribute("translate", "no");
    el.classList.add("notranslate");
  });
}

if (typeof document$ !== "undefined") {
  // Material for MkDocs: runs again after each instant page load
  document$.subscribe(z2sMarkNoTranslate);
} else {
  document.addEventListener("DOMContentLoaded", z2sMarkNoTranslate);
}
