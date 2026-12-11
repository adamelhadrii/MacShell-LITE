import QtQuick
import Quickshell
import Quickshell.Io
import Quickshell.Wayland
import Quickshell.Hyprland

// Everything behind the wallpaper picker: the colour / tag index, filters, rotation, time-of-day matching,
// accent tinting and the desktop transition layer. MacBar.qml still does the actual setting (wpApplyNow).
// Its own state lives in ~/.config/macshell/wallstudio.json.
Scope {
    id: wall
    required property var bar

    // ── saved choices ──
    property string transition: "liquid"
    property int rotateMin: 0                 // 0 = rotation off
    property bool paused: false
    property bool onLogin: false              // shuffle once per login
    property bool timeAware: false            // rotation and shuffle stay within the pictures that suit the time of day
    property bool tintShell: false            // bar and Dock accent follow the wallpaper
    property bool favsOnly: false             // rotation source
    property string savedAccent: ""
    property string savedDockAccent: ""
    property var tags: ({})                   // path → [user tags]

    readonly property var transitions: [
        { id: "liquid", label: "Liquid lens", mode: 0 }, { id: "ripple", label: "Ripple", mode: 1 },
        { id: "aurora", label: "Aurora", mode: 2 }, { id: "ember", label: "Ember burn", mode: 3 },
        { id: "shatter", label: "Shatter", mode: 4 }, { id: "fade", label: "Fade", mode: 5 },
        { id: "random", label: "Surprise me", mode: -1 }, { id: "off", label: "No effect", mode: -2 }
    ]
    readonly property var transitionInfo: {
        for (var i = 0; i < transitions.length; i++) if (transitions[i].id === transition) return transitions[i];
        return transitions[0];
    }
    function nextMode() { var m = transitionInfo.mode; return m === -1 ? Math.floor(Math.random() * 5) : Math.max(0, m); }
    function cycleTransition(step) {
        var i = transitions.indexOf(transitionInfo), n = transitions.length;
        transition = transitions[(i + step + n) % n].id;
    }

    // ── persistence ──
    readonly property var keys: ["transition", "rotateMin", "paused", "onLogin", "timeAware", "tintShell", "favsOnly",
                                 "savedAccent", "savedDockAccent", "tags"]
    property bool loaded: false
    readonly property string signature: JSON.stringify(keys.map(function (k) { return wall[k]; }))
    onSignatureChanged: if (loaded) saveT.restart()
    Timer {
        id: saveT
        interval: 300
        onTriggered: {
            var o = {};
            for (var i = 0; i < wall.keys.length; i++) o[wall.keys[i]] = wall[wall.keys[i]];
            state.setText(JSON.stringify(o, null, 2));
        }
    }
    FileView {
        id: state
        path: Quickshell.env("HOME") + "/.config/macshell/wallstudio.json"
        printErrors: false
        onLoaded: {
            try {
                var o = JSON.parse(text());
                for (var i = 0; i < wall.keys.length; i++) if (o[wall.keys[i]] !== undefined) wall[wall.keys[i]] = o[wall.keys[i]];
            } catch (e) { console.log("[wallstudio] bad state file:", e); }
            wall.loaded = true;
        }
        onLoadFailed: wall.loaded = true
    }

    // ── index (colour, brightness, still frames) ──
    property var meta: ({})
    property bool indexAgain: false
    readonly property string currentPath: bar.wallpaperVideo !== "" ? bar.wallpaperVideo
                                          : (bar.wallpaperPath !== "" ? bar.wallpaperPath : bar.dominantWallpaperPath)
    // the folder, the favourites, and the wallpaper in use even when it lives somewhere else
    readonly property var library: {
        var out = bar.wpFiles.slice(), cur = wall.currentPath;
        if (cur !== "" && cur.indexOf("/.cache/") < 0) {
            for (var i = 0; i < out.length; i++) if (out[i].path === cur) return out;
            out.push({ path: cur, name: bar.wpName(cur), fav: false, video: bar.wpIsVideo(cur),
                       thumb: bar.wpThumbs[cur] || "", preview: bar.wpPreviews[cur] || "" });
        }
        return out;
    }
    readonly property string librarySig: library.map(function (f) { return f.path; }).join("\n")
    onLibrarySigChanged: index()
    function index() {
        if (indexProc.running) { indexAgain = true; return; }
        if (library.length === 0) return;
        indexProc.command = ["python3", String(Qt.resolvedUrl("wallindex.py")).replace(/^file:\/\//, "")]
                            .concat(library.map(function (f) { return f.path; }));
        indexProc.running = true;
    }
    Process {
        id: indexProc
        stdout: StdioCollector {
            onStreamFinished: { try { wall.meta = JSON.parse(text); } catch (e) { console.log("[wallstudio] index:", e); } }
        }
        stderr: StdioCollector { onStreamFinished: if (text.trim() !== "") console.log("[wallstudio]", text.trim()) }
        onExited: if (wall.indexAgain) { wall.indexAgain = false; wall.index(); }
    }

    function tagsOf(path) {
        var m = meta[path], u = tags[path] || [];
        return u.concat(m ? m.tags : []);
    }
    function setTags(path, text) {
        var list = text.split(/[,\s]+/).map(function (t) { return t.replace(/^#/, "").toLowerCase(); }).filter(function (t) { return t !== ""; });
        var o = Object.assign({}, tags);
        if (list.length) o[path] = list; else delete o[path];
        tags = o;
    }
    // what a picture is shown as: the file itself, or the still frame of a video
    function stillOf(path) {
        if (!bar.wpIsVideo(path)) return path;
        return meta[path] ? meta[path].still : "";
    }
    function accentOf(path) { return meta[path] ? meta[path].accent : "#8e8e93"; }

    // ── time of day ──
    property int clockTick: 0
    function sunTimes() {
        var rise = 390, set_ = 1110;
        try {
            var wx = bar.hub.widgets.weather;
            var a = bar.hhmmToMin(wx.daily.sunrise[0]), b = bar.hhmmToMin(wx.daily.sunset[0]);
            if (a > 0) rise = a;
            if (b > 0) set_ = b;
        } catch (e) {}
        return [rise, set_];
    }
    readonly property string period: {
        clockTick;
        var d = new Date(), n = d.getHours() * 60 + d.getMinutes(), s = sunTimes();
        if (n >= s[0] - 45 && n < s[0] + 90) return "dawn";
        if (n >= s[0] + 90 && n < s[1] - 90) return "day";
        if (n >= s[1] - 90 && n < s[1] + 45) return "dusk";
        return "night";
    }
    // an explicit dawn/day/dusk/night tag wins; otherwise brightness and warmth decide
    function suits(path, when) {
        var t = tagsOf(path), named = ["dawn", "day", "dusk", "night"].filter(function (p) { return t.indexOf(p) >= 0; });
        if (named.length) return named.indexOf(when) >= 0;
        var m = meta[path];
        if (!m) return false;
        if (when === "night") return m.lum < 0.35;
        if (when === "day") return m.lum > 0.45;
        var warm = m.hue >= 0 && (m.hue < 60 || m.hue > 290);
        return warm && m.lum > 0.2;
    }
    function nearAccent(path) {
        var m = meta[path];
        if (!m) return false;
        var a = Qt.color(String(bar.accent)).hslHue * 360;
        if (m.hue < 0) return false;
        var d = Math.abs(m.hue - a) % 360;
        return Math.min(d, 360 - d) <= 35;
    }

    // filter: all | fav | animated | dark | light | now | accent | c:<colour name>
    function filtered(filter, query) {
        var words = query.trim().toLowerCase().split(/\s+/).filter(function (w) { return w !== ""; });
        var out = library.filter(function (f) {
            var m = wall.meta[f.path], t = wall.tagsOf(f.path);
            if (filter === "fav" && !f.fav) return false;
            if (filter === "animated" && !f.video) return false;
            if ((filter === "dark" || filter === "light") && t.indexOf(filter) < 0) return false;
            if (filter === "now" && !wall.suits(f.path, wall.period)) return false;
            if (filter === "accent" && !wall.nearAccent(f.path)) return false;
            if (filter.indexOf("c:") === 0 && (!m || m.color !== filter.substring(2))) return false;
            var hay = (f.name + " " + t.join(" ")).toLowerCase();
            return words.every(function (w) { return w.charAt(0) === "#" ? t.indexOf(w.substring(1)) >= 0 : hay.indexOf(w) >= 0; });
        });
        return out;
    }

    // ── choosing automatically ──
    function pool() {
        var all = library.filter(function (f) { return !wall.favsOnly || f.fav; });
        if (all.length < 2) all = library.slice();
        if (timeAware) {
            var now = all.filter(function (f) { return wall.suits(f.path, wall.period); });
            if (now.length) return now;
        }
        return all;
    }
    function shuffle() {
        var p = pool().filter(function (f) { return f.path !== wall.currentPath; });
        if (p.length) apply(p[Math.floor(Math.random() * p.length)].path);
    }
    function next() {
        var p = pool();
        if (!p.length) return;
        var i = p.findIndex(function (f) { return f.path === wall.currentPath; });
        apply(p[(i + 1) % p.length].path);
    }
    property double lastChange: Date.now()
    onRotateMinChanged: lastChange = Date.now()
    onPausedChanged: if (!paused) lastChange = Date.now()
    onPeriodChanged: {
        if (!timeAware || paused || !loaded || bar.gaming || fxJob) return;
        if (!suits(currentPath, period)) {
            var p = pool();
            if (p.length && suits(p[0].path, period)) shuffle();
        }
    }
    onTimeAwareChanged: if (timeAware && loaded && !bar.wpOpen && !suits(currentPath, period)) shuffle()
    Timer {
        interval: 20000; repeat: true; running: true
        onTriggered: {
            wall.clockTick++;
            if (wall.rotateMin <= 0 || wall.paused || wall.bar.gaming || wall.bar.wpOpen) return;
            if (Date.now() - wall.lastChange >= wall.rotateMin * 60000 - 1000) wall.shuffle();
        }
    }
    // shuffle once per login (a shell reload is not a login: the marker lives until the session ends)
    Timer { interval: 7000; running: true; onTriggered: if (wall.onLogin) loginProc.running = true }
    Process {
        id: loginProc
        command: ["sh", "-c", 'm="${XDG_RUNTIME_DIR:-/tmp}/macshell-wall-$HYPRLAND_INSTANCE_SIGNATURE"; [ -e "$m" ] && exit 1; : > "$m"']
        onExited: code => { if (code === 0) wall.shuffle(); }
    }

    // ── accent tint ──
    function applyTint() {
        if (!loaded || !tintShell || !meta[currentPath]) return;
        var c = meta[currentPath].accent, dock = bar.hub ? bar.hub.dock : null;
        bar.accent = c;
        if (dock) dock.accent = c;
    }
    function setTint(on) {
        var dock = bar.hub ? bar.hub.dock : null;
        if (on === tintShell) return;
        if (on) {
            savedAccent = String(bar.accent);
            savedDockAccent = dock ? String(dock.accent) : "";
            tintShell = true;
            applyTint();
        } else {
            tintShell = false;
            if (savedAccent !== "") bar.accent = savedAccent;
            if (dock && savedDockAccent !== "") dock.accent = savedDockAccent;
        }
    }
    onCurrentPathChanged: applyTint()
    onMetaChanged: applyTint()

    // ── applying, with the transition on the real desktop ──
    // The layer sits on the Background level, above the wallpaper daemon and below widgets and windows. It plays the
    // effect from the old picture to the new one, then the wallpaper is really set underneath and the layer goes away.
    property var fxJob: null                  // { path, from, to, mode, origin, id }
    property int jobId: 0
    property bool fxCommitted: false
    property bool fxLeaving: false

    function apply(path, origin) {
        lastChange = Date.now();
        if (fxJob) { holdT.stop(); leaveT.stop(); watchdog.stop(); fxJob = null; }
        var target = path, pair = bar.wpPairOf(path);
        if (pair) {
            var mode = bar.wallpaperAppearance === "auto" ? (bar.darkMode ? "dark" : "light") : bar.wallpaperAppearance;
            if (mode === "dynamic") { var d = new Date(), n = d.getHours() * 60 + d.getMinutes(), s = sunTimes(); mode = n >= s[0] && n < s[1] ? "light" : "dark"; }
            target = mode === "dark" ? pair.dark : pair.light;
        }
        var from = bar.dominantWallpaperPath !== "" ? bar.dominantWallpaperPath : stillOf(currentPath);
        var to = stillOf(target);
        if (transitionInfo.mode === -2 || bar.reduceMotion || bar.gaming || from === "" || to === "" || from === to) {
            bar.wpApplyNow(path, "");
            return;
        }
        fxCommitted = false;
        fxLeaving = false;
        fxJob = { path: path, from: bar.fileUrl(from), to: bar.fileUrl(to), mode: nextMode(),
                  origin: origin || Qt.point(0.5, 0.5), glow: accentOf(path), id: ++jobId };
        watchdog.restart();
    }
    function commitJob() {
        if (!fxJob || fxCommitted) return;
        fxCommitted = true;
        bar.wpApplyNow(fxJob.path, "none");
        holdT.interval = bar.wpIsVideo(fxJob.path) || bar.wpPairOf(fxJob.path) ? 1500 : 650;
        holdT.restart();
    }
    function finishJob() {
        commitJob();
        holdT.stop(); leaveT.stop(); watchdog.stop();
        fxJob = null;
    }
    Timer { id: holdT; onTriggered: { wall.fxLeaving = true; leaveT.restart(); } }
    Timer { id: leaveT; interval: 320; onTriggered: wall.finishJob() }
    Timer { id: watchdog; interval: 5000; onTriggered: wall.finishJob() }

    Variants {
        model: wall.fxJob ? Quickshell.screens : []
        PanelWindow {
            id: fxWin
            required property var modelData
            screen: modelData
            anchors { left: true; right: true; top: true; bottom: true }
            color: "transparent"
            exclusionMode: ExclusionMode.Ignore
            mask: Region {}                   // clicks go through to the desktop
            WlrLayershell.namespace: "macwallfx"
            WlrLayershell.layer: WlrLayer.Background

            WallFx {
                id: deskFx
                anchors.fill: parent
                decodeSize: Qt.size(Math.round(fxWin.modelData.width * 1.5), Math.round(fxWin.modelData.height * 1.5))
                opacity: wall.fxLeaving || !ready ? 0 : 1
                Behavior on opacity { enabled: wall.fxLeaving; NumberAnimation { duration: 300 } }
                property int doneId: 0
                property bool started: false
                function start() {
                    var j = wall.fxJob;
                    if (!j || doneId === j.id) return;
                    doneId = j.id;
                    started = false;
                    glow = j.glow;
                    reset(j.from);
                    Qt.callLater(run);
                }
                // wait until the old picture is up before moving to the new one
                function run() {
                    if (!ready || started || !wall.fxJob) return;
                    started = true;
                    go(wall.fxJob.to, wall.fxJob.mode, wall.fxJob.origin, 1250);
                }
                onReadyChanged: run()
                onFinished: if (started) wall.commitJob()
                onFailed: wall.finishJob()
                Component.onCompleted: start()
                Connections { target: wall; function onFxJobChanged() { deskFx.start(); } }
            }
        }
    }

    // ── the Discover page: search and download ──
    property bool storeMode: false
    readonly property var store: storeObj
    WallStore { id: storeObj; bar: wall.bar; engine: wall }

    // ── the picker, on the focused screen ──
    Variants {
        model: Quickshell.screens
        WallPicker {
            required property var modelData
            screen: modelData
            engine: wall
            bar: wall.bar
            focusedScreen: Quickshell.screens.length === 1 || (Hyprland.focusedMonitor !== null && Hyprland.focusedMonitor.name === modelData.name)
        }
    }
}
