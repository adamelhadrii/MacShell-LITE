import QtQuick
import QtQuick.Effects
import Quickshell
import Quickshell.Wayland
import ".."
import "../I18n.js" as I18n

// Ctrl+Alt+W. The chosen picture fills the screen before you commit to it, a curved filmstrip runs along the bottom,
// and every control is a slab of Liquid Glass refracting that picture.
PanelWindow {
    id: win
    required property var engine
    required property var bar
    property bool focusedScreen: true
    readonly property bool shown: bar.wpOpen && focusedScreen
    property real fade: shown ? 1 : 0
    Behavior on fade { NumberAnimation { duration: 200; easing.type: Easing.OutCubic } }

    visible: shown || fade > 0.001
    anchors { left: true; right: true; top: true; bottom: true }
    color: "transparent"
    exclusionMode: ExclusionMode.Ignore
    WlrLayershell.namespace: "macwall"
    WlrLayershell.layer: WlrLayer.Overlay
    WlrLayershell.keyboardFocus: shown ? WlrKeyboardFocus.Exclusive : WlrKeyboardFocus.None

    // chosen picture waits for the picker to be gone, so the desktop transition is seen from its start
    property string applyPath: ""
    Timer { id: applyT; interval: 220; onTriggered: win.engine.apply(win.applyPath, Qt.point(0.5, 0.72)) }
    function commit(path) {
        if (path === "") return;
        applyPath = path;
        bar.wpOpen = false;
        applyT.restart();
    }

    Timer { id: shuffleT; interval: 220; onTriggered: win.engine.shuffle() }

    Loader {
        anchors.fill: parent
        active: win.visible
        sourceComponent: studio
    }

    Component {
        id: studio
        Item {
            id: root
            opacity: win.fade
            readonly property string fam: win.bar.fontFamily
            readonly property var eng: win.engine
            readonly property var store: win.engine.store
            readonly property bool discover: win.engine.storeMode
            property string armed: ""          // "remove:<path>" or "all": a second click confirms
            Timer { id: disarm; interval: 3500; onTriggered: root.armed = "" }
            function arm(what) { armed = what; disarm.restart(); }
            function removeSelected() {
                if (selPath === "" || !store.removable(selPath)) return;
                if (armed !== "remove:" + selPath) { arm("remove:" + selPath); return; }
                armed = "";
                store.remove(selPath);
            }
            function setDiscover(on) { win.engine.storeMode = on; }
            function syncMode() {
                tagging = false; armed = "";
                input.text = discover ? store.query : query;
                input.forceActiveFocus();
                if (discover) store.ensure();
            }
            onDiscoverChanged: syncMode()
            function submit() {
                var t = input.text.trim();
                if (/^https?:\/\//i.test(t)) { store.addLink(t); input.text = ""; }
                else if (store.source !== "link") store.find(t);
            }
            readonly property var bar: win.bar

            property string filter: "all"
            property string query: ""
            readonly property var items: eng.filtered(filter, query)
            property string selPath: ""
            property string hoverPath: ""
            property bool restoring: false
            property bool peek: false
            property bool tagging: false
            property bool started: false
            readonly property var sel: { var i = indexOf(selPath); return i >= 0 ? items[i] : null; }
            readonly property string stagePath: hoverPath !== "" ? hoverPath : selPath
            readonly property string stageStill: { eng.meta; return stagePath === "" ? "" : eng.stillOf(stagePath); }
            readonly property color glowColor: { eng.meta; return eng.accentOf(stagePath); }
            readonly property var colorsPresent: {
                var order = ["red", "orange", "yellow", "green", "teal", "blue", "purple", "pink", "mono"], have = {};
                var lib = eng.library;
                for (var i = 0; i < lib.length; i++) if (eng.meta[lib[i].path]) have[eng.meta[lib[i].path].color] = true;
                return order.filter(function (c) { return have[c]; });
            }
            readonly property var swatch: ({ red: "#ff453a", orange: "#ff9f0a", yellow: "#ffd60a", green: "#32d74b", teal: "#40c8e0",
                                             blue: "#0a84ff", purple: "#bf5af2", pink: "#ff375f", mono: "#a0a0a5" })

            function indexOf(path) {
                for (var i = 0; i < items.length; i++) if (items[i].path === path) return i;
                return -1;
            }
            // keep the same picture selected when the list is rebuilt (search, favourite, finished indexing)
            function restore() {
                restoring = true;
                strip.model = items;
                var i = indexOf(selPath);
                if (i < 0) i = indexOf(eng.currentPath);
                if (i < 0) i = 0;
                strip.currentIndex = items.length ? i : -1;
                strip.forceLayout();
                if (items.length) strip.positionViewAtIndex(i, ListView.Center);
                restoring = false;
                selPath = items.length ? items[i].path : "";
            }
            function step(n) {
                if (!items.length) return;
                hoverPath = "";
                strip.currentIndex = Math.max(0, Math.min(items.length - 1, strip.currentIndex + n));
            }
            function showStage() {
                if (stageStill === "") return;
                var url = bar.fileUrl(stageStill);
                if (!started) { started = true; stage.reset(url); return; }
                stage.go(url, eng.transitionInfo.mode === -2 ? 5 : eng.nextMode(), Qt.point(0.5, 0.72), 750);
            }
            onItemsChanged: Qt.callLater(restore)
            onStageStillChanged: stageT.restart()
            Component.onCompleted: { selPath = eng.currentPath; restore(); showStage(); syncMode(); }
            Timer { id: stageT; interval: 170; onTriggered: root.showStage() }
            Connections {
                target: win
                function onShownChanged() { if (win.shown) input.forceActiveFocus(); }
            }

            // ── the stage: the picture exactly as it would sit on the desktop ──
            Item {
                id: scene
                anchors.fill: parent
                Rectangle { anchors.fill: parent; color: "#0b0c10" }
                WallFx {
                    id: stage
                    anchors.fill: parent
                    glow: root.glowColor
                    decodeSize: Qt.size(Math.round(win.width * 1.5), Math.round(win.height * 1.5))
                }
                Rectangle {
                    anchors { left: parent.left; right: parent.right; top: parent.top }
                    height: 170
                    opacity: chrome.opacity
                    gradient: Gradient { GradientStop { position: 0; color: Qt.rgba(0, 0, 0, 0.45) } GradientStop { position: 1; color: "transparent" } }
                }
                Rectangle {
                    anchors { left: parent.left; right: parent.right; bottom: parent.bottom }
                    height: 430
                    opacity: chrome.opacity
                    gradient: Gradient { GradientStop { position: 0; color: "transparent" } GradientStop { position: 1; color: Qt.rgba(0, 0, 0, 0.68) } }
                }
            }
            ShaderEffectSource { id: sceneTex; sourceItem: scene; live: true; mipmap: true; visible: false }

            component Slab: GlassSlab {
                src: sceneTex
                srcSize: Qt.size(scene.width, scene.height)
                origin: Qt.point(x, y)
                glass: root.bar.liquidActive
                shaderUrl: root.bar.glassShaderUrl
                dark: true
                thickness: 20
                rim: 0.2
                tint: 0.45
                blurPx: 5
            }

            Rectangle { anchors.fill: parent; color: "#08090d"; opacity: root.discover ? 0.78 : 0; Behavior on opacity { NumberAnimation { duration: 200 } } }
            MouseArea { anchors.fill: parent; onClicked: { if (root.tagging) root.tagging = false; else if (!root.discover) root.bar.wpOpen = false; } }
            WheelHandler { enabled: !root.discover; onWheel: event => root.step((event.angleDelta.y || event.angleDelta.x) < 0 ? 1 : -1) }

            Item {
                id: chrome
                anchors.fill: parent
                opacity: root.peek ? 0 : 1
                Behavior on opacity { NumberAnimation { duration: 180 } }

                // ── search ──
                Slab {
                    id: searchSlab
                    x: Math.round((parent.width - width) / 2); y: 26
                    width: 440; height: 44
                    MouseArea { anchors.fill: parent; onClicked: input.forceActiveFocus() }
                    Text { x: 18; anchors.verticalCenter: parent.verticalCenter; text: "⌕"; color: Qt.rgba(1, 1, 1, 0.7); font.pixelSize: 20 }
                    TextInput {
                        id: input
                        anchors.fill: parent
                        anchors.leftMargin: 46; anchors.rightMargin: 64
                        verticalAlignment: TextInput.AlignVCenter
                        clip: true
                        color: "white"
                        selectionColor: root.bar.accent
                        font.family: root.fam; font.pixelSize: 14
                        onTextChanged: if (!root.discover) root.query = text
                        Keys.onPressed: event => {
                            var ctrl = event.modifiers & Qt.ControlModifier, k = event.key;
                            if (ctrl && k === Qt.Key_D) { root.setDiscover(!root.discover); event.accepted = true; return; }
                            if (root.discover) {
                                // the arrows and space belong to the text here
                                if (k === Qt.Key_Escape) { if (input.text !== "") input.text = ""; else root.setDiscover(false); }
                                else if (k === Qt.Key_Return || k === Qt.Key_Enter) root.submit();
                                else if (k !== Qt.Key_Tab) return;
                                event.accepted = true;
                                return;
                            }
                            if (k === Qt.Key_Delete && input.text === "") { root.removeSelected(); event.accepted = true; return; }
                            if (k === Qt.Key_Escape) { if (input.text !== "") input.text = ""; else root.bar.wpOpen = false; }
                            else if (k === Qt.Key_Left) root.step(-1);
                            else if (k === Qt.Key_Right) root.step(1);
                            else if (k === Qt.Key_PageUp) root.step(-5);
                            else if (k === Qt.Key_PageDown) root.step(5);
                            else if (k === Qt.Key_Home) root.step(-100000);
                            else if (k === Qt.Key_End) root.step(100000);
                            else if (k === Qt.Key_Return || k === Qt.Key_Enter) win.commit(root.selPath);
                            else if (k === Qt.Key_Tab) root.peek = true;
                            else if ((k === Qt.Key_Space && input.text === "") || (ctrl && k === Qt.Key_F)) { if (root.selPath !== "") root.bar.wpToggleFav(root.selPath); }
                            else if (ctrl && k === Qt.Key_R) root.eng.shuffle();
                            else if (ctrl && k === Qt.Key_T) root.eng.cycleTransition(1);
                            else if (ctrl && k === Qt.Key_P) root.eng.paused = !root.eng.paused;
                            else if (ctrl && k === Qt.Key_E) { if (root.selPath !== "") root.tagging = true; }
                            else return;
                            event.accepted = true;
                        }
                        Keys.onReleased: event => { if (event.key === Qt.Key_Tab && !event.isAutoRepeat) { root.peek = false; event.accepted = true; } }
                        Text {
                            visible: input.text === ""
                            anchors.verticalCenter: parent.verticalCenter
                            text: !root.discover ? I18n.tr("Search name, colour or #tag") : root.store.source === "link" ? I18n.tr("Paste an https link, then Enter") : root.store.source === "bing" ? I18n.tr("Filter the daily photos, then Enter") : I18n.tr("Search online, then Enter")
                            color: Qt.rgba(1, 1, 1, 0.5)
                            font: input.font
                        }
                    }
                    Text {
                        anchors.right: parent.right; anchors.rightMargin: 18
                        anchors.verticalCenter: parent.verticalCenter
                        text: root.discover ? root.store.results.count : root.items.length
                        color: Qt.rgba(1, 1, 1, 0.55)
                        font.family: root.fam; font.pixelSize: 12
                    }
                }

                // ── my library / discover ──
                Slab {
                    id: modeSlab
                    x: searchSlab.x - width - 10; y: searchSlab.y
                    width: modeRow.implicitWidth + 14; height: 44
                    MouseArea { anchors.fill: parent }
                    Row {
                        id: modeRow
                        anchors.centerIn: parent
                        spacing: 4
                        WallPill { fam: root.fam; tone: root.bar.accent; label: I18n.tr("Library"); on: !root.discover; onClicked: root.setDiscover(false) }
                        WallPill {
                            fam: root.fam; tone: root.bar.accent; on: root.discover
                            label: "↓ " + I18n.tr("Discover") + (root.store.active > 0 ? "  " + root.store.active : "")
                            onClicked: root.setDiscover(true)
                        }
                    }
                }

                // ── filters ──
                Slab {
                    id: chipSlab
                    visible: !root.discover
                    x: Math.round((parent.width - width) / 2); y: 80
                    width: chips.implicitWidth + 16; height: 42
                    MouseArea { anchors.fill: parent }
                    Row {
                        id: chips
                        anchors.centerIn: parent
                        spacing: 5
                        Repeater {
                            model: [["all", "All"], ["fav", "★"], ["animated", "▶ Animated"], ["dark", "Dark"], ["light", "Light"], ["now", "Now"], ["accent", "Accent"]]
                            WallPill {
                                required property var modelData
                                fam: root.fam; tone: root.bar.accent
                                label: modelData[0] === "now" ? "Now · " + root.eng.period : I18n.tr(modelData[1])
                                dot: modelData[0] === "accent" ? root.bar.accent : "transparent"
                                on: root.filter === modelData[0]
                                onClicked: root.filter = modelData[0]
                            }
                        }
                        Repeater {
                            model: root.colorsPresent
                            Item {
                                required property string modelData
                                width: 24; height: 30
                                Rectangle {
                                    anchors.centerIn: parent
                                    width: root.filter === "c:" + parent.modelData ? 20 : 14; height: width; radius: width / 2
                                    Behavior on width { NumberAnimation { duration: 120 } }
                                    color: root.swatch[parent.modelData]
                                    border.width: root.filter === "c:" + parent.modelData ? 2 : 0
                                    border.color: "white"
                                }
                                MouseArea { anchors.fill: parent; onClicked: root.filter = root.filter === "c:" + parent.modelData ? "all" : "c:" + parent.modelData }
                            }
                        }
                    }
                }

                // ── name of what is selected ──
                Column {
                    visible: !root.discover
                    anchors.horizontalCenter: parent.horizontalCenter
                    anchors.bottom: strip.top; anchors.bottomMargin: 8
                    spacing: 2
                    Text {
                        anchors.horizontalCenter: parent.horizontalCenter
                        text: root.sel ? root.sel.name : ""
                        color: "white"
                        style: Text.Raised; styleColor: Qt.rgba(0, 0, 0, 0.5)
                        font.family: root.bar.boldFontFamily; font.pixelSize: 30
                    }
                    Text {
                        anchors.horizontalCenter: parent.horizontalCenter
                        text: {
                            if (!root.sel) return "";
                            var cur = root.sel.path === root.eng.currentPath ? "On your desktop  ·  " : "";
                            var seen = {};
                            var t = root.eng.tagsOf(root.sel.path).filter(function (x) { if (seen[x]) return false; seen[x] = true; return true; });
                            return cur + (root.sel.fav ? "★  " : "") + t.map(function (x) { return "#" + x; }).join("  ");
                        }
                        color: Qt.rgba(1, 1, 1, 0.78)
                        style: Text.Raised; styleColor: Qt.rgba(0, 0, 0, 0.5)
                        font.family: root.fam; font.pixelSize: 12
                    }
                }

                // ── curved filmstrip ──
                ListView {
                    id: strip
                    visible: !root.discover
                    readonly property real cardW: 224
                    anchors { left: parent.left; right: parent.right; bottom: parent.bottom; bottomMargin: 100 }
                    height: 196
                    orientation: ListView.Horizontal
                    spacing: -18
                    interactive: false
                    highlightRangeMode: ListView.StrictlyEnforceRange
                    preferredHighlightBegin: width / 2 - cardW / 2
                    preferredHighlightEnd: width / 2 + cardW / 2
                    highlightMoveDuration: 320
                    cacheBuffer: 800
                    onCurrentIndexChanged: if (!root.restoring && currentIndex >= 0 && currentIndex < root.items.length) root.selPath = root.items[currentIndex].path

                    delegate: Item {
                        id: card
                        required property int index
                        required property var modelData
                        readonly property real d: (x + width / 2 - strip.contentX - strip.width / 2) / (strip.cardW + strip.spacing)
                        readonly property real away: Math.abs(d)
                        readonly property bool selected: strip.currentIndex === index
                        readonly property bool current: modelData.path === root.eng.currentPath
                        readonly property color tone: { root.eng.meta; return root.eng.accentOf(modelData.path); }
                        width: strip.cardW
                        height: strip.height
                        z: 100 - away
                        opacity: Math.max(0.35, Math.min(1, 1.2 - away * 0.16))

                        Item {
                            id: face
                            width: strip.cardW; height: 140
                            anchors.centerIn: parent
                            scale: 1 + 0.26 * Math.max(0, 1 - card.away) - Math.min(card.away, 5) * 0.028 + (cardMa.containsMouse && !card.selected ? 0.04 : 0)
                            transform: Rotation {
                                origin.x: face.width / 2; origin.y: face.height / 2
                                axis { x: 0; y: 1; z: 0 }
                                angle: -Math.max(-1.4, Math.min(1.4, card.d)) * 24
                            }
                            RectangularShadow {
                                anchors.fill: parent
                                radius: 16
                                blur: card.selected ? 34 : 18
                                spread: card.selected ? 2 : 0
                                color: card.selected ? Qt.rgba(card.tone.r, card.tone.g, card.tone.b, 0.85) : Qt.rgba(0, 0, 0, 0.5)
                            }
                            Item {
                                id: mask
                                anchors.fill: parent
                                visible: false
                                layer.enabled: true
                                Rectangle { anchors.fill: parent; radius: 16; color: "black" }
                            }
                            Item {
                                anchors.fill: parent
                                layer.enabled: true
                                layer.smooth: true
                                layer.effect: MultiEffect { maskEnabled: true; maskSource: mask; maskThresholdMin: 0.5; maskSpreadAtMin: 1.0 }
                                Rectangle { anchors.fill: parent; color: "#1c1d22" }
                                Image {
                                    anchors.fill: parent
                                    source: card.modelData.video ? root.bar.fileUrl(card.modelData.thumb || (root.eng.meta[card.modelData.path] ? root.eng.meta[card.modelData.path].still : ""))
                                                                 : root.bar.fileUrl(card.modelData.path)
                                    sourceSize: Qt.size(480, 300)
                                    fillMode: Image.PreserveAspectCrop
                                    asynchronous: true
                                    cache: true
                                }
                                // animated wallpapers move while selected or hovered
                                Loader {
                                    anchors.fill: parent
                                    active: card.modelData.video && card.modelData.preview !== "" && (cardMa.containsMouse || card.selected)
                                    sourceComponent: AnimatedImage {
                                        source: root.bar.fileUrl(card.modelData.preview)
                                        fillMode: Image.PreserveAspectCrop
                                        asynchronous: true
                                        cache: false
                                    }
                                }
                            }
                            Rectangle {
                                anchors.fill: parent
                                radius: 16
                                color: "transparent"
                                border.width: card.selected ? 2 : 1
                                border.color: card.selected ? "white" : Qt.rgba(1, 1, 1, 0.22)
                            }
                            Rectangle {
                                visible: card.modelData.video || card.current
                                x: 8; y: 8
                                width: badge.implicitWidth + 14; height: 19; radius: 10
                                color: Qt.rgba(0, 0, 0, 0.55)
                                Text { id: badge; anchors.centerIn: parent; color: "white"; font.family: root.fam; font.pixelSize: 10
                                       text: (card.current ? "✓" : "") + (card.current && card.modelData.video ? "  " : "") + (card.modelData.video ? "▶" : "") }
                            }
                            MouseArea {
                                id: cardMa
                                anchors.fill: parent
                                hoverEnabled: true
                                acceptedButtons: Qt.LeftButton | Qt.RightButton
                                // resting on a card previews it full screen without moving the strip
                                onContainsMouseChanged: {
                                    if (containsMouse) hoverT.restart();
                                    else { hoverT.stop(); if (root.hoverPath === card.modelData.path) root.hoverPath = ""; }
                                }
                                Timer { id: hoverT; interval: 280; onTriggered: root.hoverPath = card.modelData.path }
                                onClicked: mouse => {
                                    if (mouse.button === Qt.RightButton) root.bar.wpToggleFav(card.modelData.path);
                                    else if (card.selected) win.commit(card.modelData.path);
                                    else { root.hoverPath = ""; strip.currentIndex = card.index; }
                                }
                            }
                            Rectangle {
                                anchors { right: parent.right; top: parent.top; margins: 7 }
                                width: 25; height: 25; radius: 13
                                visible: card.modelData.fav || card.selected
                                color: Qt.rgba(0, 0, 0, starMa.containsMouse ? 0.7 : 0.45)
                                Text { anchors.centerIn: parent; text: card.modelData.fav ? "★" : "☆"; color: card.modelData.fav ? "#ffd60a" : "white"; font.pixelSize: 15 }
                                MouseArea { id: starMa; anchors.fill: parent; hoverEnabled: true; onClicked: root.bar.wpToggleFav(card.modelData.path) }
                            }
                        }
                    }
                }

                Text {
                    visible: !root.discover && root.items.length === 0
                    anchors.centerIn: parent
                    horizontalAlignment: Text.AlignHCenter
                    color: "white"
                    font.family: root.fam; font.pixelSize: 15
                    text: root.eng.library.length === 0 ? I18n.tr("No pictures in ") + root.bar.wpDirEff + "\n" + I18n.tr("Press Ctrl+D to download some, or drop your own in")
                                                        : I18n.tr("Nothing matches this filter")
                }

                // ── controls ──
                Slab {
                    id: toolSlab
                    visible: !root.discover
                    x: Math.round((parent.width - width) / 2)
                    y: parent.height - height - 36
                    width: tools.implicitWidth + 18; height: 46
                    MouseArea { anchors.fill: parent }
                    Row {
                        id: tools
                        anchors.centerIn: parent
                        spacing: 5
                        WallPill {
                            fam: root.fam; label: "✦ " + I18n.tr(root.eng.transitionInfo.label)
                            onClicked: button => root.eng.cycleTransition(button === Qt.RightButton ? -1 : 1)
                        }
                        WallPill {
                            fam: root.fam; tone: root.bar.accent
                            on: root.eng.rotateMin > 0
                            label: "↻ " + (root.eng.rotateMin === 0 ? I18n.tr("Rotate") : root.eng.rotateMin < 60 ? root.eng.rotateMin + " min" : (root.eng.rotateMin / 60) + " h")
                            onClicked: button => {
                                var s = [0, 5, 15, 30, 60, 180], i = s.indexOf(root.eng.rotateMin);
                                root.eng.rotateMin = s[(i + (button === Qt.RightButton ? s.length - 1 : 1)) % s.length];
                                root.eng.paused = false;
                            }
                        }
                        WallPill {
                            visible: root.eng.rotateMin > 0
                            fam: root.fam; label: root.eng.paused ? "▶ " + I18n.tr("Resume") : "❘❘ " + I18n.tr("Pause")
                            onClicked: root.eng.paused = !root.eng.paused
                        }
                        WallPill { fam: root.fam; tone: root.bar.accent; label: I18n.tr("At login"); on: root.eng.onLogin; onClicked: root.eng.onLogin = !root.eng.onLogin }
                        WallPill { fam: root.fam; tone: root.bar.accent; label: "★ " + I18n.tr("only"); on: root.eng.favsOnly; onClicked: root.eng.favsOnly = !root.eng.favsOnly }
                        WallPill { fam: root.fam; tone: root.bar.accent; label: I18n.tr("Time of day"); on: root.eng.timeAware; onClicked: root.eng.timeAware = !root.eng.timeAware }
                        WallPill { fam: root.fam; tone: root.bar.accent; label: I18n.tr("Tint shell"); dot: root.glowColor; on: root.eng.tintShell; onClicked: root.eng.setTint(!root.eng.tintShell) }
                        WallPill {
                            visible: root.bar.wpHasPair
                            fam: root.fam; label: "◐ " + root.bar.wallpaperAppearance
                            onClicked: { var a = ["auto", "light", "dark", "dynamic"]; root.bar.wallpaperAppearance = a[(a.indexOf(root.bar.wallpaperAppearance) + 1) % 4]; }
                        }
                        WallPill { fam: root.fam; label: "⤨ " + I18n.tr("Shuffle"); onClicked: { shuffleT.start(); root.bar.wpOpen = false; } }
                        WallPill { fam: root.fam; label: I18n.tr("Folder…"); onClicked: root.bar.wpPickFolder() }
                        WallPill {
                            visible: root.selPath !== "" && root.store.removable(root.selPath)
                            fam: root.fam; tone: "#ff453a"
                            on: root.armed === "remove:" + root.selPath
                            label: on ? I18n.tr("Click again to remove") : I18n.tr("Remove")
                            onClicked: root.removeSelected()
                        }
                        WallPill { fam: root.fam; tone: root.bar.accent; on: true; label: I18n.tr("Apply") + "  ⏎"; onClicked: win.commit(root.selPath) }
                    }
                }
                Text {
                    anchors.horizontalCenter: parent.horizontalCenter
                    anchors.bottom: parent.bottom; anchors.bottomMargin: 12
                    text: root.discover ? "Click a picture to download it, click again to use it   ·   only your search words are sent online   ·   Ctrl+D library"
                          : root.bar.wpStatus !== "" ? root.bar.wpStatus
                          : "← → browse   ·   hold Tab to peek   ·   Space favourite   ·   Ctrl+E tags   ·   Ctrl+D discover   ·   Del remove   ·   Esc close"
                    color: Qt.rgba(1, 1, 1, 0.55)
                    font.family: root.fam; font.pixelSize: 11
                }

                WallDiscover {
                    anchors.fill: parent
                    visible: root.discover
                    studio: root
                    onUse: path => win.commit(path)
                }

                // ── tag editor ──
                Slab {
                    id: tagSlab
                    visible: root.tagging && !root.discover
                    x: Math.round((parent.width - width) / 2); y: 138
                    width: 440; height: 44
                    onVisibleChanged: if (visible) { tagInput.text = (root.eng.tags[root.selPath] || []).join(" "); tagInput.forceActiveFocus(); }
                    MouseArea { anchors.fill: parent }
                    Text { x: 18; anchors.verticalCenter: parent.verticalCenter; text: "#"; color: "white"; font.pixelSize: 16 }
                    TextInput {
                        id: tagInput
                        anchors.fill: parent
                        anchors.leftMargin: 40; anchors.rightMargin: 18
                        verticalAlignment: TextInput.AlignVCenter
                        clip: true
                        color: "white"
                        font.family: root.fam; font.pixelSize: 13
                        onAccepted: { root.eng.setTags(root.selPath, text); root.tagging = false; input.forceActiveFocus(); }
                        Keys.onEscapePressed: { root.tagging = false; input.forceActiveFocus(); }
                        Text { visible: tagInput.text === ""; anchors.verticalCenter: parent.verticalCenter; text: I18n.tr("your tags, space separated, then Enter"); color: Qt.rgba(1, 1, 1, 0.45); font: tagInput.font }
                    }
                }
            }
        }
    }
}
