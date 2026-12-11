import QtQuick
import Quickshell
import Quickshell.Io

// The Discover page's back end: searches through wallstore.py, a download queue (three at a time) and removal.
// It belongs to the engine, so downloads carry on while the picker is closed.
Scope {
    id: store
    required property var bar
    required property var engine

    property string source: "wallhaven"       // wallhaven | live | bing | link
    property string sort: "top"
    property string query: ""
    property int page: 1
    property bool more: false
    property bool loading: false
    property string error: ""
    property string note: ""                  // outcome of a pasted link
    ListModel { id: resultList }              // { key, json }
    readonly property var results: resultList

    property var jobs: ({})                   // id → { state: queued | loading | done | error, percent, path, error }
    property var queue: []
    property var gone: ({})                   // paths removed since the search that listed them
    readonly property int active: Object.keys(jobs).filter(function (k) { var s = jobs[k].state; return s === "queued" || s === "loading"; }).length

    readonly property string script: String(Qt.resolvedUrl("wallstore.py")).replace(/^file:\/\//, "")
    readonly property string dest: bar.wpDirEff + "/Downloads"

    // ── searching ──
    property string wanted: ""                // the request whose answer we are waiting for
    property string sent: ""
    property bool searched: false
    function ensure() { if (!searched && source !== "link") restart(); }
    function find(text) { query = text; restart(); }
    function setSource(s) {
        if (s === source) return;
        source = s; query = ""; sort = "top";
        resultList.clear(); more = false; error = ""; note = ""; searched = false;
        wanted = "";
        loading = false;
        if (s !== "link") restart();
    }
    function setSort(s) { sort = s; restart(); }
    function restart() {
        page = 1; more = false; error = ""; searched = true;
        resultList.clear();
        request();
    }
    function loadMore() {
        if (loading || !more) return;
        page++;
        request();
    }
    function request() {
        var args = [source, String(page), sort, dest, query];
        wanted = args.join("|");
        loading = true;
        if (searcher.running) return;         // onExited sends the newest request
        sent = wanted;
        searcher.command = ["python3", script, "search"].concat(args);
        searcher.running = true;
    }
    function receive(text) {
        var out;
        try { out = JSON.parse(text); } catch (e) { return; }
        if (out.key !== wanted) return;
        loading = false;
        error = out.error;
        more = out.more;
        var have = {};
        for (var i = 0; i < resultList.count; i++) have[resultList.get(i).key] = true;
        out.items.forEach(function (it) { if (!have[it.id]) resultList.append({ key: it.id, json: JSON.stringify(it) }); });
    }
    Process {
        id: searcher
        stdout: StdioCollector { onStreamFinished: store.receive(text) }
        stderr: StdioCollector { onStreamFinished: if (text.trim() !== "") console.log("[wallstore]", text.trim()) }
        onExited: Qt.callLater(function () {
            if (store.wanted !== "" && store.wanted !== store.sent) store.request();
            else if (store.loading) { store.loading = false; store.error = "The search stopped unexpectedly"; }
        })
    }

    // ── downloading ──
    function setJob(id, patch) {
        var o = Object.assign({}, jobs);
        o[id] = Object.assign({ state: "queued", percent: 0, path: "", error: "" }, o[id] || {}, patch);
        jobs = o;
    }
    // where a result already is on disk, "" if nowhere
    function pathOf(item) {
        var j = jobs[item.id];
        var p = j && j.state === "done" ? j.path : (item.have || "");
        return gone[p] ? "" : p;
    }
    function download(item) {
        var j = jobs[item.id];
        if (j && (j.state === "queued" || j.state === "loading")) return;
        if (pathOf(item) !== "") return;
        setJob(item.id, { state: "queued", percent: 0, error: "" });
        queue.push({ item: item, query: item.source === "link" ? "" : query });
        pump();
    }
    function waiting() {
        var out = [];
        for (var i = 0; i < resultList.count; i++) {
            var it = JSON.parse(resultList.get(i).json), j = jobs[it.id];
            if (pathOf(it) === "" && !(j && (j.state === "queued" || j.state === "loading"))) out.push(it);
        }
        return out;
    }
    function downloadAll() { waiting().forEach(download); }
    function cancelQueued() {
        var o = Object.assign({}, jobs);
        queue.forEach(function (q) { delete o[q.item.id]; });
        queue = [];
        jobs = o;
    }
    function addLink(url) {
        if (url.indexOf("https://") !== 0) { note = "Only https links can be downloaded"; return; }
        note = "Downloading the link…";
        download({ id: "link-" + url, source: "link", url: url, credit: "pasted link" });
    }
    function pump() {
        var slots = [slotA, slotB, slotC];
        for (var i = 0; i < slots.length && queue.length; i++) {
            var s = slots[i];
            if (s.running || s.job) continue;
            s.job = queue.shift();
            setJob(s.job.item.id, { state: "loading" });
            s.command = ["python3", script, "get", dest, JSON.stringify(s.job.item)];
            s.running = true;
        }
    }
    function progress(job, line) {
        if (!job) return;
        var id = job.item.id, rest = line.substring(2);
        if (line.charAt(0) === "P") setJob(id, { percent: parseInt(rest) || 0 });
        else if (line.charAt(0) === "D") {
            setJob(id, { state: "done", percent: 100, path: rest });
            if (gone[rest]) { var g = Object.assign({}, gone); delete g[rest]; gone = g; }
            // the search words become tags, so downloads can be found again
            if (job.query !== "" && !engine.tags[rest]) engine.setTags(rest, job.query);
            if (job.item.source === "link") note = "Added to your library";
            refreshSoon.restart();
            refreshLater.restart();
        } else if (line.charAt(0) === "E") {
            setJob(id, { state: "error", error: rest });
            if (job.item.source === "link") note = "Could not download: " + rest;
            console.log("[wallstore]", rest);
        }
    }
    function slotDone(slot) {
        var job = slot.job;
        if (job && jobs[job.item.id] && jobs[job.item.id].state === "loading") setJob(job.item.id, { state: "error", error: "stopped" });
        slot.job = null;
        pump();
    }
    component Slot: Process {
        id: slot
        property var job: null
        stdout: SplitParser { onRead: line => store.progress(slot.job, line) }
        stderr: SplitParser { onRead: line => console.log("[wallstore]", line) }
        onExited: Qt.callLater(store.slotDone, slot)
    }
    Slot { id: slotA }
    Slot { id: slotB }
    Slot { id: slotC }
    // a folder scan that is already running swallows a new one, hence the second pass
    Timer { id: refreshSoon; interval: 600; onTriggered: store.bar.wpRefresh() }
    Timer { id: refreshLater; interval: 3000; onTriggered: store.bar.wpRefresh() }

    // ── removing (to the trash, and only inside the wallpaper folder) ──
    function removable(path) {
        return path.indexOf(bar.wpDirEff + "/") === 0 && path.indexOf("/../") < 0
               && path !== engine.currentPath && path !== bar.wpRestorePath && !bar.wpPairOf(path);
    }
    property string removing: ""
    function remove(path) {
        if (!removable(path) || trasher.running) return;
        removing = path;
        trasher.command = ["gio", "trash", "--", path];
        trasher.running = true;
    }
    Process {
        id: trasher
        stderr: SplitParser { onRead: line => console.log("[wallstore]", line) }
        onExited: code => {
            var p = store.removing;
            if (code !== 0) { store.bar.wpStatus = "Could not move it to the trash"; return; }
            var g = Object.assign({}, store.gone);
            g[p] = true;
            store.gone = g;
            if ((store.bar.wallpaperFavs || []).indexOf(p) >= 0) store.bar.wpToggleFav(p);
            if (store.engine.tags[p]) store.engine.setTags(p, "");
            store.bar.wpRefresh();
        }
    }
}
