(function () {
  var REPO = "Nienkie/ModBeats";

  // mobile menu
  var burger = document.getElementById("burger"), menu = document.getElementById("menu");
  burger.addEventListener("click", function () {
    var open = menu.classList.toggle("open");
    burger.setAttribute("aria-expanded", open ? "true" : "false");
  });
  menu.addEventListener("click", function (e) {
    if (e.target.tagName === "A") { menu.classList.remove("open"); burger.setAttribute("aria-expanded", "false"); }
  });

  // reveal on scroll
  var items = document.querySelectorAll(".card, .steps li, figure, details, .req li, .strip-in > div");
  items.forEach(function (el) { el.classList.add("rv"); });
  if ("IntersectionObserver" in window) {
    var io = new IntersectionObserver(function (entries) {
      entries.forEach(function (en) { if (en.isIntersecting) { en.target.classList.add("in"); io.unobserve(en.target); } });
    }, { threshold: 0.12 });
    items.forEach(function (el) { io.observe(el); });
  } else items.forEach(function (el) { el.classList.add("in"); });

  function setText(id, t) { var el = document.getElementById(id); if (el) el.textContent = t; }
  function hide(id) { var el = document.getElementById(id); if (el && el.parentNode) el.parentNode.style.display = "none"; }
  function nf(n) { return n.toLocaleString("en-GB"); }
  function isPkg(a) { return /\.pkg$/i.test(a.name); }

  // Downloads = downloads of the .pkg files. Times opened = downloads of the tiny asset "open.txt" in the release "stats",
  // which the app fetches once at startup (GitHub counts it). The download button points to the newest release with a .pkg.
  fetch("https://api.github.com/repos/" + REPO + "/releases?per_page=100", { headers: { Accept: "application/vnd.github+json" } })
    .then(function (r) { if (!r.ok) throw new Error(r.status); return r.json(); })
    .then(function (list) {
      list = list.filter(function (x) { return !x.draft; });
      var dl = 0, opens = null;
      list.forEach(function (rel) {
        (rel.assets || []).forEach(function (a) {
          if (isPkg(a)) dl += a.download_count;
          else if (a.name === "open.txt") opens = (opens || 0) + a.download_count;
        });
      });
      setText("cDl", nf(dl));
      if (opens !== null) setText("cOpen", nf(opens)); else hide("cOpen");
      var rel = list.filter(function (x) { return (x.assets || []).some(isPkg); })[0];
      if (!rel) return;
      var pkg = rel.assets.filter(isPkg)[0];
      var date = new Date(rel.published_at).toLocaleDateString("en-GB", { day: "numeric", month: "long", year: "numeric" });
      var line = (rel.name || rel.tag_name) + " · " + date + " · " + (pkg.size / 1048576).toFixed(1) + " MB";
      ["dl", "dl2"].forEach(function (id) {
        var a = document.getElementById(id);
        if (a) { a.href = pkg.browser_download_url; a.textContent = "Download " + rel.tag_name; }
      });
      setText("dlmeta", line + " · release notes on GitHub");
      setText("dlmeta2", line);
    })
    .catch(function () { hide("cDl"); hide("cOpen"); /* offline or rate limited: the buttons still go to the releases page */ });
})();
