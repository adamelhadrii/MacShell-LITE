import QtQuick
import Quickshell
import Quickshell.Io
import "wall"

// Stands in for MacShell's MacBar.qml: everything the picker calls on "bar".
// The part below the marker is copied from MacBar.qml.
Scope {
    id: root

    // Under MacShell-LITE (glassd) the host only runs while it is needed: glassd pauses video wallpapers, starts the host
    // when a timed change is due, and takes the accent ("Tint shell") from here. Set by ~/.local/bin/mshellpaper.
    readonly property bool lite: Quickshell.env("MSHELLPAPER_SCHEDULER") === "glassd"
    // what the picker reads from MacShell's hub: sunrise / sunset, written by glassd's weather widget
    property var hub: null
    property color accent: "#0a84ff"
    property bool darkMode: true
    property string fontFamily: "Open Runde"
    readonly property string boldFontFamily: "Open Runde Semibold"
    readonly property bool gaming: false
    readonly property bool reduceMotion: false
    readonly property bool liquidActive: true
    readonly property url glassShaderUrl: Qt.resolvedUrl("liquidglass.frag.qsb")
    property string wallpaperPath: ""
    property string awwwWallpaperPath: ""
    readonly property string dominantWallpaperPath: awwwWallpaperPath !== "" ? awwwWallpaperPath : wallpaperPath
    property bool wallpaperSampleForce: false

    function fileUrl(p) {
        if (p === "") return "";
        if (p.indexOf("file://") === 0) return p;
        return "file://" + encodeURI(p).replace(/#/g, "%23").replace(/\?/g, "%3F");
    }

    // ── settings: MacShell's own file, so favourites and folder are the same under both shells ──
    readonly property var savedKeys: ["wallpaperDir", "wallpaperFavs", "wallpaperCmd", "wallpaperVideo", "wpRestorePath",
                                      "wallpaperPath", "wallpaperAppearance", "wpPairLight", "wpPairDark"]
    property bool ready: false
    readonly property string savedSig: JSON.stringify(savedKeys.map(function (k) { return root[k]; }))
    onSavedSigChanged: if (ready) saveT.restart()
    Timer {
        id: saveT
        interval: 300
        onTriggered: {
            var o = {};
            try { o = JSON.parse(settings.text()); } catch (e) { if (settings.text().trim() !== "") return; }
            root.savedKeys.forEach(function (k) { o[k] = root[k]; });
            settings.setText(JSON.stringify(o, null, 2));
        }
    }
    FileView {
        id: settings
        path: Quickshell.env("HOME") + "/.config/macbar/settings.json"
        blockAllReads: true
        printErrors: false
        onLoaded: {
            if (root.ready) return;
            try {
                var o = JSON.parse(text());
                root.savedKeys.concat(root.lite ? ["darkMode", "fontFamily"] : ["accent", "darkMode", "fontFamily"])
                    .forEach(function (k) { if (o[k] !== undefined) root[k] = o[k]; });
            } catch (e) { console.log("[mshellpaper] settings:", e); }
            awwwQuery.running = true;
        }
        onLoadFailed: awwwQuery.running = true
    }

    // ── MacShell-LITE: accent and sun times come from glassd ──
    property bool accentReady: false
    FileView {
        path: root.lite ? Quickshell.env("HOME") + "/.config/macshell/glassd.json" : ""
        blockAllReads: true
        printErrors: false
        onLoaded: {
            try { var o = JSON.parse(text()); if (o.accent) root.accent = o.accent; } catch (e) {}
            root.accentReady = true;
        }
        onLoadFailed: root.accentReady = true
    }
    FileView {
        path: root.lite ? Quickshell.env("HOME") + "/.cache/glassd/sun.json" : ""
        blockAllReads: true
        printErrors: false
        onLoaded: {
            try {
                var o = JSON.parse(text()), hm = function (m) { return "T" + Math.floor(m / 60) + ":" + (m % 60 < 10 ? "0" : "") + (m % 60); };
                if (o.rise > 0 && o.set > o.rise) root.hub = { widgets: { weather: { daily: { sunrise: [hm(o.rise)], sunset: [hm(o.set)] } } } };
            } catch (e) {}
        }
    }
    onAccentChanged: {
        if (!lite || !accentReady) return;
        Quickshell.execDetached(["sh", "-c", 'pgrep -x glassd >/dev/null && exec glassd accent "$1"', "sh", String(accent)]);
    }

    // what is on screen now (it may have been set outside the picker)
    Timer { id: wallpaperColorTimer; interval: 800; onTriggered: awwwQuery.running = true }
    Process {
        id: awwwQuery
        command: ["sh", "-c", 'v="$HOME/.config/macshell/wallpaper-video"; if [ -f "$v" ]; then printf "V:"; cat "$v"; fi; echo; awww query 2>/dev/null | sed -n "s/.*image: /I:/p" | head -n1']
        stdout: StdioCollector {
            onStreamFinished: {
                var video = "", image = "";
                text.split("\n").forEach(function (l) {
                    if (l.indexOf("V:") === 0) video = l.substring(2);
                    else if (l.indexOf("I:") === 0) image = l.substring(2);
                });
                root.wallpaperVideo = video;
                root.awwwWallpaperPath = image;
                if (video === "" && image !== "") root.wallpaperPath = image;
                // a light / dark pair already on screen is not set again (it replayed awww's fade at every start)
                if (!root.ready && video === "") root.wpAppliedPair = image;
                if (!root.ready) root.start();
            }
        }
    }
    function start() {
        ready = true;
        wpRefresh();
        var mode = Quickshell.env("MSHELLPAPER_OPEN");
        if (mode === "discover") wallEngine.storeMode = true;
        if (mode === "toggle" || mode === "discover") wpOpen = true;
    }

    // ── quit when there is nothing left to do, so nothing stays in memory ──
    property int uptime: 0
    property int idle: 0
    readonly property bool busy: !ready || wpOpen || pendingCalls.length > 0 || wallEngine.fxJob !== null || wallEngine.store.active > 0
        || wallEngine.store.loading || wpApplyProc.running || setwallProc.running || wpScan.running
        || wpThumbBuild.running || wpPick.running
    readonly property bool resident: !lite && ((wallEngine.rotateMin > 0 && !wallEngine.paused) || wallEngine.timeAware
        || (wpHasPair && wallpaperAppearance === "dynamic"))
    Timer {
        interval: 1000; repeat: true; running: true
        onTriggered: {
            root.uptime++;
            root.idle = root.busy || root.resident ? 0 : root.idle + 1;
            // 12 s minimum: "shuffle at login" fires after 7 s
            if (root.idle >= 5 && root.uptime >= 12) Qt.quit();
        }
    }

    // ═════════════ WALLPAPER PICKER (CTRL + ALT + W) ═════════════
    //   hl.bind("CTRL + ALT + W", hl.dsp.exec_cmd("qs -c MacShell ipc call wallpapers toggle"))
    property string wallpaperDir: ""          // "" = ~/Pictures/Wallpapers
    property var wallpaperFavs: []            // favourite image paths, shown first
    property string wallpaperVideo: ""        // animated wallpaper (video) playing right now, "" = a still picture
    property string wpRestorePath: ""         // the picture the picker set last: put back at every start (awww does not keep it after a reboot)
    property var wpThumbs: ({})               // video path → cached thumbnail
    property var wpPreviews: ({})             // video path → small looping animated WebP (no video player in the shell)
    property string wallpaperCmd: ""          // "" = auto (awww / swww / hyprpaper); or your own command, {} = the image path
    property real wpBlur: 40                  // blur of the picker glass
    property bool wpOpen: false
    property string wpStatus: ""
    property var wpDirList: []                // images found in the folder
    property var wpFavOk: ({})                // favourites that still exist on disk
    property var wpFiles: []                  // favourites first, then the rest { path, name, fav }
    property string wpQuery: ""               // search filter
    readonly property var wpShown: {          // what the grid shows (wpFiles filtered by the search)
        var q = root.wpQuery.trim().toLowerCase(), f = root.wpFiles;
        if (q === "") return f;
        var out = [];
        for (var i = 0; i < f.length; i++) if (f[i].name.toLowerCase().indexOf(q) >= 0) out.push(f[i]);
        return out;
    }
    function wpResolveDir() {
        var d = (root.wallpaperDir || "").trim();
        if (d === "") d = "~/Pictures/Wallpapers";
        if (d.indexOf("~") === 0) d = Quickshell.env("HOME") + d.substring(1);
        while (d.length > 1 && d.charAt(d.length - 1) === "/") d = d.substring(0, d.length - 1);
        return d;
    }
    readonly property string wpDirEff: { root.wallpaperDir; return root.wpResolveDir(); }
    function wpName(path) {
        var n = path.substring(path.lastIndexOf("/") + 1);
        var k = n.lastIndexOf(".");
        return k > 0 ? n.substring(0, k) : n;
    }
    function wpRebuild() {
        var favs = root.wallpaperFavs || [], inDir = {}, seen = {}, out = [], i;
        for (i = 0; i < root.wpDirList.length; i++) inDir[root.wpDirList[i]] = true;
        for (i = 0; i < favs.length; i++) {
            if (!(inDir[favs[i]] || root.wpFavOk[favs[i]]) || seen[favs[i]]) continue;
            seen[favs[i]] = true;
            out.push({ path: favs[i], name: root.wpName(favs[i]), fav: true, video: root.wpIsVideo(favs[i]), thumb: root.wpThumbs[favs[i]] || "", preview: root.wpPreviews[favs[i]] || "" });
        }
        for (i = 0; i < root.wpDirList.length; i++) {
            var f = root.wpDirList[i];
            if (seen[f]) continue;
            out.push({ path: f, name: root.wpName(f), fav: false, video: root.wpIsVideo(f), thumb: root.wpThumbs[f] || "", preview: root.wpPreviews[f] || "" });
        }
        root.wpFiles = out;
    }
    function wpParse(text) {
        var lines = text.split("\n"), dir = [], ok = {}, th = {}, pv = {};
        for (var i = 0; i < lines.length; i++) {
            var l = lines[i];
            if (l.indexOf("A:") === 0) dir.push(l.substring(2));
            else if (l.indexOf("T:") === 0) { var k = l.indexOf("\t"); if (k > 2) th[l.substring(2, k)] = l.substring(k + 1); }
            else if (l.indexOf("P:") === 0) { var k2 = l.indexOf("\t"); if (k2 > 2) pv[l.substring(2, k2)] = l.substring(k2 + 1); }
            else if (l.indexOf("F:") === 0) ok[l.substring(2)] = true;
        }
        root.wpThumbs = th;
        root.wpPreviews = pv;
        root.wpDirList = dir;
        root.wpFavOk = ok;
        root.wpRebuild();

        // Return the file list immediately; build missing video thumbnails in a separate process.
        var videos = [];
        for (var j = 0; j < dir.length; j++) if (root.wpIsVideo(dir[j])) videos.push(dir[j]);
        if (videos.length && !wpThumbBuild.running) {
            var script = [
                'tc="$HOME/.cache/macshell/thumbs"; mkdir -p "$tc"',
                'for v do',
                '  t="$tc/$(printf "%s:%s" "$v" "$(stat -c %Y "$v" 2>/dev/null)" | md5sum | cut -c1-16).jpg"',
                '  if [ ! -s "$t" ]; then ffmpeg -loglevel error -y -ss 1 -i "$v" -frames:v 1 -vf "scale=360:-2" "$t" </dev/null >/dev/null 2>&1; fi',
                '  [ -s "$t" ] && printf "T:%s\\t%s\\n" "$v" "$t"',
                '  w="${t%.jpg}.webp"; if [ ! -s "$w" ] && [ -x "$HOME/.config/macshell/mshellpaper/scripts/macshell-setwall.sh" ]; then setsid nice -n 15 flock "$HOME/.cache/macshell/prepare.lock" "$HOME/.config/macshell/mshellpaper/scripts/macshell-setwall.sh" --prepare "$v" >/dev/null 2>&1 </dev/null & fi',
                'done'
            ].join("\n");
            wpThumbBuild.command = ["sh", "-c", script, "sh"].concat(videos);
            wpThumbBuild.running = true;
        }
    }
    function wpMergeThumbs(text) {
        var th = Object.assign({}, root.wpThumbs || {}), lines = text.split("\n");
        for (var i = 0; i < lines.length; i++) {
            if (lines[i].indexOf("T:") !== 0) continue;
            var k = lines[i].indexOf("\t");
            if (k > 2) th[lines[i].substring(2, k)] = lines[i].substring(k + 1);
        }
        root.wpThumbs = th;
        root.wpRebuild();
    }
    function wpRefresh() {
        if (wpScan.running) return;
        var script = [
            'd="$1"; mk="$2"; shift 2',
            '[ "$mk" = "1" ] && [ ! -d "$d" ] && mkdir -p "$d" 2>/dev/null',
            'if [ -d "$d" ]; then find -L "$d" -maxdepth 3 -type f 2>/dev/null | grep -iE "[.](jpe?g|png|webp|bmp|gif|mp4|webm|mkv|mov|m4v)$" | sort -V | sed "s/^/A:/"; fi',
            'for f in "$@"; do [ -f "$f" ] && echo "F:$f"; done',
            'exit 0'
        ].join("\n");
        wpScan.command = ["sh", "-c", script, "sh", root.wpDirEff, (root.wallpaperDir || "").trim() === "" ? "1" : "0"].concat(root.wallpaperFavs || []);
        wpScan.running = true;
    }
    function wpSetDir(d) {
        root.wallpaperDir = (d || "").trim();
        root.wpStatus = "";
        root.wpRefresh();
    }
    function wpToggleFav(path) {
        var f = (root.wallpaperFavs || []).slice(), i = f.indexOf(path);
        if (i >= 0) f.splice(i, 1); else f.push(path);
        root.wallpaperFavs = f;
        root.wpRebuild();
    }
    function wpIsVideo(p) { return /[.](mp4|webm|mkv|mov|m4v)$/i.test(p || ""); }
    readonly property string setwallScript: Quickshell.env("HOME") + "/.config/macshell/mshellpaper/scripts/macshell-setwall.sh"
    // ── light / dark wallpaper pairs (macOS "Automatic / Light / Dark / Dynamic") ──
    property string wallpaperAppearance: "auto"     // auto (follows Dark Mode) | light | dark | dynamic (time of day)
    property string wpPairLight: ""
    property string wpPairDark: ""
    readonly property bool wpHasPair: wpPairLight !== "" && wpPairDark !== ""
    readonly property string dynwallScript: Quickshell.env("HOME") + "/.config/macshell/mshellpaper/scripts/macshell-dynwall.sh"
    // "<name>-Light.ext" ↔ "<name>-Dark.ext" in the same folder (from the folder scan)
    function wpPairOf(path) {
        var m = /^(.*[-_ ])(light|dark)(\.[a-z0-9]+)$/i.exec(path || "");
        if (!m) return null;
        var other = m[2].toLowerCase() === "light" ? "Dark" : "Light", list = root.wpDirList, cand = null;
        for (var i = 0; i < list.length; i++) {
            var mm = /^(.*[-_ ])(light|dark)(\.[a-z0-9]+)$/i.exec(list[i]);
            if (mm && mm[1] === m[1] && mm[2].toLowerCase() === other.toLowerCase()) { cand = list[i]; break; }
        }
        if (!cand) return null;
        return m[2].toLowerCase() === "light" ? { light: path, dark: cand } : { light: cand, dark: path };
    }
    function hhmmToMin(t) { var m = /T(\d+):(\d+)/.exec(t || ""); return m ? parseInt(m[1]) * 60 + parseInt(m[2]) : -1; }
    // Sets a picture as the real desktop wallpaper: awww first (its daemon is started if needed), then the other daemons.
    // $1 = image path. Also stops a running animated wallpaper (mpvpaper) so it does not stay on top of the picture.
    // Clear the watched state before stopping mpvpaper; otherwise the live-wallpaper supervisor respawns it.
    readonly property string stopVideoScript: [
        'state="$HOME/.config/macshell/wallpaper-video"',
        'rm -f "$state" "$HOME/.config/macshell/wallpaper-video-play" "$HOME/.config/macshell/wallpaper-video-glass"',
        'supfile="$HOME/.cache/macshell/wallsup.pid"',
        'if [ -f "$supfile" ]; then g=$(cat "$supfile" 2>/dev/null); case "$g" in ""|*[!0-9]*) ;; *) kill -TERM -- "-$g" 2>/dev/null ;; esac; rm -f "$supfile"; fi',
        'pkill -CONT -x mpvpaper >/dev/null 2>&1',
        'pkill -TERM -x mpvpaper >/dev/null 2>&1',
        'for i in 1 2 3 4 5; do pgrep -x mpvpaper >/dev/null || break; sleep 0.1; done',
        'pkill -KILL -x mpvpaper >/dev/null 2>&1'
    ].join("\n")
    readonly property string awwwScript: [
        'p="$1"',
        root.stopVideoScript,
        'if command -v awww >/dev/null 2>&1; then',
        '  if ! awww query >/dev/null 2>&1; then',
        '    if command -v awww-daemon >/dev/null 2>&1; then setsid awww-daemon >/dev/null 2>&1 & fi',
        '    for i in 1 2 3 4 5 6 7 8 9 10 11 12 13 14 15; do awww query >/dev/null 2>&1 && break; sleep 0.3; done',
        '  fi',
        '  if awww img "$p" --transition-type "${2:-fade}" --transition-duration 0.7; then echo "applied with: awww"; exit 0; fi',
        'fi',
        'if command -v swww >/dev/null 2>&1 && swww query >/dev/null 2>&1 && swww img "$p" --transition-type fade --transition-duration 0.7; then echo "applied with: swww"; exit 0; fi',
        'if command -v noctalia >/dev/null 2>&1 && noctalia msg wallpaper-set "$p" >/dev/null 2>&1; then echo "applied with: noctalia"; exit 0; fi',
        'if pgrep -x hyprpaper >/dev/null 2>&1; then',
        '  if hyprctl hyprpaper wallpaper ",$p" >/dev/null 2>&1 || { hyprctl hyprpaper preload "$p" >/dev/null 2>&1; hyprctl hyprpaper wallpaper ",$p" >/dev/null 2>&1; }; then echo "applied with: hyprpaper"; exit 0; fi',
        'fi',
        'if pgrep -f noctalia-shell >/dev/null 2>&1 && qs -c noctalia-shell ipc call wallpaper set "$p" "" >/dev/null 2>&1; then echo "applied with: noctalia-shell (qs ipc)"; exit 0; fi',
        'if pgrep -x swaybg >/dev/null 2>&1; then pkill -x swaybg; setsid swaybg -i "$p" -m fill >/dev/null 2>&1 & echo "applied with: swaybg"; exit 0; fi',
        'echo "no wallpaper daemon accepted the image (tried awww, swww, noctalia, hyprpaper, noctalia-shell, swaybg)" >&2',
        'notify-send "Wallpaper" "Could not set it: install awww (and start awww-daemon), or set wallpaperCmd in settings.json." 2>/dev/null',
        'exit 1'
    ].join("\n")
    property string wpAppliedPair: ""
    function wpApplyAppearance() {
        if (!wpHasPair) return;
        var mode = wallpaperAppearance === "auto" ? (darkMode ? "dark" : "light") : wallpaperAppearance;
        var rise = 390, set_ = 1110;
        try {
            var wx = root.hub && root.hub.widgets ? root.hub.widgets.weather : null;
            if (wx && wx.daily && wx.daily.sunrise) { var a = hhmmToMin(wx.daily.sunrise[0]), b2 = hhmmToMin(wx.daily.sunset[0]); if (a > 0) rise = a; if (b2 > 0) set_ = b2; }
        } catch (e) {}
        if (mode === "dynamic") { var d = new Date(), n = d.getHours() * 60 + d.getMinutes(); mode = (n >= rise && n < set_) ? "light" : "dark"; }
        var p = mode === "dark" ? wpPairDark : wpPairLight;
        if (p === "") return;
        root.wallpaperVideo = "";
        root.wallpaperPath = p;
        try { if (root.hub && root.hub.dock) root.hub.dock.wallpaperPath = p; } catch (e) {}
        if (p === root.wpAppliedPair) return;                         // already on screen
        root.wpAppliedPair = p;
        wpApplyProc.command = ["sh", "-c", root.awwwScript, "sh", p];  // the real desktop wallpaper, through awww
        wpApplyProc.running = true;
    }
    onWallpaperAppearanceChanged: wpApplyAppearance()
    onDarkModeChanged: if (wallpaperAppearance === "auto") wpApplyAppearance()
    Timer { interval: 60000; repeat: true; running: root.wpHasPair && root.wallpaperAppearance === "dynamic" && !root.gaming; onTriggered: root.wpApplyAppearance() }
    // at start: scan the folder, then pick up a pair for the wallpaper already in use
    Timer { interval: 1500; running: true; onTriggered: root.wpRefresh() }
    onWpDirListChanged: {
        if (wpHasPair) return;
        var p = wpPairOf(wallpaperPath);
        if (p) { wpPairLight = p.light; wpPairDark = p.dark; wpApplyAppearance(); }
    }
    Timer { interval: 2500; running: true; onTriggered: root.wpApplyAppearance() }

    // every caller (picker, Settings, IPC) goes through the engine, which plays the transition and then calls wpApplyNow
    function wpApply(path) { wallEngine.apply(path); }
    // fx: "none" when the transition layer already showed the change, "" for awww's own fade
    function wpApplyNow(path, fx) {
        var pair = wpPairOf(path);
        if (pair) { wpPairLight = pair.light; wpPairDark = pair.dark; root.wpAppliedPair = ""; wpApplyAppearance(); return; }
        wpPairLight = ""; wpPairDark = ""; root.wpAppliedPair = "";
        // animated wallpapers go through macshell-setwall.sh (mpvpaper for videos); pictures are always set with awww below
        if (root.wpIsVideo(path)) {
            root.wallpaperVideo = path;
            setwallProc.command = [root.setwallScript, path];
            setwallProc.running = true;
            return;
        }
        root.wallpaperVideo = "";
        root.wpRestorePath = path;
        root.wallpaperPath = path;                                            // the glass refracts the new image straight away
        try { if (root.hub && root.hub.dock) root.hub.dock.wallpaperPath = path; } catch (e) {}
        var cmd = (root.wallpaperCmd || "").trim();
        var script = cmd !== "" ? root.stopVideoScript + "\n" + cmd.split("{}").join('"$1"') : root.awwwScript;
        wpApplyProc.command = ["sh", "-c", script, "sh", path, fx || "fade"];
        wpApplyProc.running = true;
    }
    // Wallpaper that survives a reboot: awww / mpvpaper start empty at login, so the shell puts the last choice back.
    // A picture is skipped when awww already shows it; light/dark pairs are handled by wpApplyAppearance.
    function wpRestore() {
        if (wpHasPair) return;
        if (wallpaperVideo !== "") {
            setwallProc.command = ["sh", "-c", '[ -x "$1" ] && exec "$1" "$2"', "sh", setwallScript, wallpaperVideo];
            setwallProc.running = true;
            return;
        }
        var p = wpRestorePath;
        if (p === "") return;
        var cmd = (wallpaperCmd || "").trim();
        var script = cmd !== "" ? '[ -f "$1" ] || exit 0\n' + root.stopVideoScript + "\n" + cmd.split("{}").join('"$1"')
                                : '[ -f "$1" ] || exit 0\nif command -v awww >/dev/null 2>&1 && awww query 2>/dev/null | grep -qF -- "$1"; then exit 0; fi\n' + root.awwwScript;
        wpApplyProc.command = ["sh", "-c", script, "sh", p];
        wpApplyProc.running = true;
    }
    Process {
        id: setwallProc
        stdout: StdioCollector {
            onStreamFinished: {
                var l = text.trim().split("\n"), still = (l[l.length - 1] || "").trim();
                if (still === "") return;
                root.wallpaperPath = still;
                try { if (root.hub && root.hub.dock) root.hub.dock.wallpaperPath = still; } catch (e) {}
            }
        }
        stderr: StdioCollector { onStreamFinished: if (text.trim() !== "") console.log("[wallpaper] error:", text.trim()) }
    }
    Process {
        id: wpApplyProc
        onExited: { root.wallpaperSampleForce = true; wallpaperColorTimer.restart(); }
        stdout: StdioCollector { onStreamFinished: if (text.trim() !== "") console.log("[wallpaper]", text.trim()) }
        stderr: StdioCollector { onStreamFinished: if (text.trim() !== "") console.log("[wallpaper] error:", text.trim()) }
    }
    function wpToggle() {
        root.wpOpen = !root.wpOpen;
        if (root.wpOpen) root.wpRefresh();
    }
    function wpPickFolder() {
        var script = [
            'd="$1"; [ -d "$d" ] || d="$HOME"',
            'if command -v zenity >/dev/null 2>&1; then zenity --file-selection --directory --filename="$d/" --title="Wallpaper folder" 2>/dev/null',
            'elif command -v kdialog >/dev/null 2>&1; then kdialog --getexistingdirectory "$d" 2>/dev/null',
            'elif command -v yad >/dev/null 2>&1; then yad --file --directory --filename="$d/" 2>/dev/null',
            'else echo "!nopicker"; fi',
            'exit 0'
        ].join("\n");
        wpPick.command = ["sh", "-c", script, "sh", root.wpDirEff];
        root.wpOpen = false;                       // the overlay would sit on top of the dialog, so hide it meanwhile
        wpPick.running = true;
    }
    property bool scanned: false
    Process { id: wpScan; stdout: StdioCollector { onStreamFinished: { root.wpParse(text); root.scanned = true; } } }
    Process { id: wpThumbBuild; stdout: StdioCollector { onStreamFinished: root.wpMergeThumbs(text) } }
    Process {
        id: wpPick
        stdout: StdioCollector {
            onStreamFinished: {
                var r = text.trim();
                if (r === "!nopicker") root.wpStatus = "No folder dialog found (install zenity or kdialog) - type the path instead.";
                else if (r !== "") root.wpSetDir(r);
                root.wpOpen = true;
                root.wpRefresh();
            }
        }
    }
    onWallpaperFavsChanged: if (wpOpen) wpRebuild()
    // ── calls from the launcher and glassd wait until the folder is scanned and indexed ──
    // (a host started just for "next" got the call before it knew any picture, and did nothing)
    property var pendingCalls: []
    property bool indexWaited: false
    Timer { interval: 8000; running: root.ready; onTriggered: root.indexWaited = true }
    readonly property bool settled: ready && wallEngine.loaded && scanned
        && (Object.keys(wallEngine.meta).length > 0 || wallEngine.library.length === 0 || indexWaited)
    onSettledChanged: runPending()
    function later(f) { pendingCalls = pendingCalls.concat([f]); runPending(); }
    function runPending() {
        if (!settled || !pendingCalls.length) return;
        var q = pendingCalls;
        pendingCalls = [];
        q.forEach(function (f) { f(); });
    }
    // the right picture for the hour: light / dark pairs, and "match the time of day"
    function tick() {
        wpApplyAppearance();
        if (wallEngine.timeAware && !wallEngine.paused && !wallEngine.suits(wallEngine.currentPath, wallEngine.period)) {
            var p = wallEngine.pool();
            if (p.length && wallEngine.suits(p[0].path, wallEngine.period)) wallEngine.shuffle();
        }
    }
    // options set from glassd's Settings
    function setOpt(key, value) {
        var on = value === "true" || value === "1";
        if (key === "rotateMin") wallEngine.rotateMin = Math.max(0, parseInt(value) || 0);
        else if (key === "timeAware") wallEngine.timeAware = on;
        else if (key === "onLogin") wallEngine.onLogin = on;
        else if (key === "paused") wallEngine.paused = on;
        else if (key === "favsOnly") wallEngine.favsOnly = on;
        else if (key === "tintShell") wallEngine.setTint(on);
        else if (key === "transition" && wallEngine.transitions.some(function (t) { return t.id === value; })) wallEngine.transition = value;
    }

    IpcHandler {
        target: "wallpapers"
        function toggle(): void { root.wpToggle(); }
        // qs -c MacShell ipc call wallpapers appearance auto|light|dark|dynamic
        function set(path: string): void { root.later(function () { root.wpApply(path); }); }
        function appearance(mode: string): void { if (["auto", "light", "dark", "dynamic"].indexOf(mode) >= 0) root.wallpaperAppearance = mode; }
        function open(): void { if (!root.wpOpen) root.wpToggle(); }
        function close(): void { root.wpOpen = false; }
        function discover(): void { wallEngine.storeMode = true; if (!root.wpOpen) root.wpToggle(); }
        // qs -c MacShell ipc call wallpapers download https://…   (a direct link to a picture or video)
        function download(url: string): void { wallEngine.store.addLink(url); }
        // qs -c MacShell ipc call wallpapers next | shuffle | pause | transition liquid|ripple|aurora|ember|shatter|fade|random|off
        function next(): void { root.later(function () { wallEngine.next(); }); }
        function shuffle(): void { root.later(function () { wallEngine.shuffle(); }); }
        function tick(): void { root.later(function () { root.tick(); }); }
        // qs -c MshellPaper ipc call wallpapers opt rotateMin 60 | timeAware true | onLogin true | tintShell true | paused false
        function opt(key: string, value: string): void { root.later(function () { root.setOpt(key, value); }); }
        function pause(): void { wallEngine.paused = !wallEngine.paused; }
        function transition(name: string): void { if (wallEngine.transitions.some(function (t) { return t.id === name; })) wallEngine.transition = name; }
    }
    WallEngine { id: wallEngine; bar: root }
}
