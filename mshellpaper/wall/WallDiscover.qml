import QtQuick
import QtQuick.Effects
import "../I18n.js" as I18n

// The Discover page: online results in a grid. First click downloads, the next one uses the wallpaper.
Item {
    id: view
    required property var studio              // the picker's root item
    readonly property var store: studio.store
    readonly property var bar: studio.bar
    readonly property string fam: studio.fam
    signal use(string path)

    readonly property var topics: store.source === "live"
        ? ["aurora timelapse", "clouds timelapse", "ocean waves", "night sky timelapse", "waterfall", "city timelapse", "rain", "fireplace"]
        : store.source === "wallhaven" ? ["nature", "space", "anime scenery", "minimalism", "city night", "mountains"] : []

    // ── source, order, topics ──
    Rectangle {
        id: bar1
        anchors.horizontalCenter: parent.horizontalCenter
        y: 80
        width: row1.implicitWidth + 16; height: 42; radius: 21
        color: Qt.rgba(1, 1, 1, 0.07)
        border.width: 1; border.color: Qt.rgba(1, 1, 1, 0.12)
        scale: Math.min(1, (view.width - 24) / width)
        MouseArea { anchors.fill: parent }
        Row {
            id: row1
            anchors.centerIn: parent
            spacing: 5
            Repeater {
                model: [["wallhaven", "Pictures"], ["live", "▶ Live"], ["bing", "Daily photos"], ["link", "Paste link"]]
                WallPill {
                    required property var modelData
                    fam: view.fam; tone: view.bar.accent
                    label: I18n.tr(modelData[1])
                    on: view.store.source === modelData[0]
                    onClicked: { view.store.setSource(modelData[0]); view.studio.syncMode(); }
                }
            }
            Rectangle { visible: view.store.source === "wallhaven"; width: 1; height: 22; anchors.verticalCenter: parent.verticalCenter; color: Qt.rgba(1, 1, 1, 0.25) }
            Repeater {
                model: view.store.source === "wallhaven" ? [["top", "Top"], ["hot", "Hot"], ["new", "New"], ["random", "Random"]] : []
                WallPill {
                    required property var modelData
                    fam: view.fam; tone: view.bar.accent
                    label: I18n.tr(modelData[1])
                    on: view.store.sort === modelData[0]
                    onClicked: view.store.setSort(modelData[0])
                }
            }
        }
    }
    Row {
        id: topicRow
        anchors.horizontalCenter: parent.horizontalCenter
        y: 130
        spacing: 5
        scale: Math.min(1, (view.width - 24) / Math.max(1, width))
        Repeater {
            model: view.topics
            WallPill {
                required property string modelData
                fam: view.fam; tone: view.bar.accent
                implicitHeight: 26
                label: modelData
                on: view.store.query === modelData
                onClicked: { view.store.find(on ? "" : modelData); view.studio.syncMode(); }
            }
        }
    }

    // ── results ──
    GridView {
        id: grid
        x: 40; y: view.topics.length ? 168 : 136
        width: parent.width - 80; height: parent.height - y - 94
        clip: true
        visible: view.store.source !== "link"
        readonly property int cols: Math.max(2, Math.floor(width / 280))
        cellWidth: Math.floor(width / cols)
        cellHeight: Math.round(cellWidth * 0.6)
        model: view.store.results
        boundsBehavior: Flickable.StopAtBounds
        // the next page arrives when the end comes into view
        onContentYChanged: if (contentHeight > 0 && contentY - originY + height > contentHeight - cellHeight) view.store.loadMore()

        delegate: Item {
            id: cell
            required property string json
            readonly property var item: JSON.parse(json)
            readonly property var job: view.store.jobs[item.id] || null
            readonly property string path: { view.store.jobs; view.store.gone; return view.store.pathOf(item); }
            readonly property bool busy: job !== null && (job.state === "queued" || job.state === "loading")
            width: grid.cellWidth; height: grid.cellHeight

            Item {
                id: box
                anchors.fill: parent
                anchors.margins: 6
                scale: ma.containsMouse ? 1.03 : 1
                Behavior on scale { NumberAnimation { duration: 110 } }
                Item { id: mask; anchors.fill: parent; visible: false; layer.enabled: true; Rectangle { anchors.fill: parent; radius: 14; color: "black" } }
                Item {
                    anchors.fill: parent
                    layer.enabled: true
                    layer.smooth: true
                    layer.effect: MultiEffect { maskEnabled: true; maskSource: mask; maskThresholdMin: 0.5; maskSpreadAtMin: 1.0 }
                    Rectangle { anchors.fill: parent; color: "#1c1d22" }
                    Image {
                        anchors.fill: parent
                        source: view.bar.fileUrl(cell.item.thumb)
                        sourceSize: Qt.size(480, 300)
                        fillMode: Image.PreserveAspectCrop
                        asynchronous: true
                    }
                    Rectangle {
                        anchors { left: parent.left; right: parent.right; bottom: parent.bottom }
                        height: 28
                        color: Qt.rgba(0, 0, 0, 0.55)
                        Text {
                            anchors.fill: parent; anchors.leftMargin: 10; anchors.rightMargin: 10
                            verticalAlignment: Text.AlignVCenter
                            elide: Text.ElideRight
                            textFormat: Text.PlainText      // titles come from the internet
                            text: cell.job && cell.job.state === "error" ? cell.job.error
                                  : (cell.item.video ? "▶  " : "") + cell.item.title + (cell.item.size > 0 ? "  ·  " + (cell.item.size / 1048576).toFixed(1) + " MB" : "")
                            color: cell.job && cell.job.state === "error" ? "#ff8a80" : "white"
                            font.family: view.fam; font.pixelSize: 11
                        }
                    }
                    Rectangle {
                        anchors.fill: parent
                        color: Qt.rgba(0, 0, 0, 0.45)
                        visible: cell.busy
                    }
                    Rectangle {
                        visible: cell.busy
                        anchors { left: parent.left; bottom: parent.bottom }
                        height: 4
                        width: parent.width * (cell.job ? Math.max(3, cell.job.percent) / 100 : 0)
                        color: view.bar.accent
                    }
                }
                Rectangle {
                    anchors.fill: parent
                    radius: 14
                    color: "transparent"
                    border.width: cell.path !== "" ? 2 : 1
                    border.color: cell.path !== "" ? "#32d74b" : Qt.rgba(1, 1, 1, ma.containsMouse ? 0.7 : 0.18)
                }
                Rectangle {
                    anchors.centerIn: parent
                    visible: cell.busy || ma.containsMouse || cell.path !== ""
                    width: stateText.implicitWidth + 24; height: 30; radius: 15
                    color: Qt.rgba(0, 0, 0, 0.68)
                    Text {
                        id: stateText
                        anchors.centerIn: parent
                        text: cell.busy ? (cell.job.state === "queued" ? I18n.tr("Waiting…") : cell.job.percent > 0 ? cell.job.percent + "%" : I18n.tr("Downloading…"))
                              : cell.path !== "" ? (ma.containsMouse ? I18n.tr("Use this") : "✓")
                              : "↓  " + I18n.tr("Download")
                        color: "white"
                        font.family: view.fam; font.pixelSize: 12; font.weight: Font.Medium
                    }
                }
                MouseArea {
                    id: ma
                    anchors.fill: parent
                    hoverEnabled: true
                    onClicked: {
                        if (cell.path !== "") view.use(cell.path);
                        else view.store.download(cell.item);
                    }
                }
            }
        }
    }
    Text {
        anchors.centerIn: parent
        width: parent.width - 160
        horizontalAlignment: Text.AlignHCenter
        wrapMode: Text.WordWrap
        textFormat: Text.PlainText
        color: Qt.rgba(1, 1, 1, 0.85)
        font.family: view.fam; font.pixelSize: 15
        visible: text !== ""
        text: view.store.source === "link"
              ? (view.store.note !== "" ? view.store.note : I18n.tr("Paste a direct https link to a picture or video into the box above and press Enter."))
              : view.store.results.count > 0 ? ""
              : view.store.loading ? I18n.tr("Searching…")
              : view.store.error !== "" ? I18n.tr("Could not search: ") + view.store.error
              : I18n.tr("Nothing found. Try other words.")
    }

    // ── queue controls ──
    Row {
        anchors.horizontalCenter: parent.horizontalCenter
        y: parent.height - 76
        spacing: 8
        WallPill {
            readonly property int count: { view.store.jobs; view.store.gone; view.store.results.count; return view.store.waiting().length; }
            visible: view.store.source !== "link" && count > 0
            fam: view.fam; tone: view.bar.accent
            on: true
            // videos are big, so a batch of them asks first
            label: view.studio.armed === "all" ? I18n.tr("Click again: ") + count + I18n.tr(" videos, possibly several GB")
                                               : "↓ " + I18n.tr("Download all ") + count
            onClicked: {
                if (view.store.source === "live" && view.studio.armed !== "all") { view.studio.arm("all"); return; }
                view.studio.armed = "";
                view.store.downloadAll();
            }
        }
        WallPill {
            visible: view.store.source !== "link" && view.store.more
            fam: view.fam
            label: view.store.loading ? I18n.tr("Loading…") : I18n.tr("More results")
            onClicked: view.store.loadMore()
        }
        WallPill {
            visible: view.store.active > 0
            fam: view.fam
            label: view.store.active + I18n.tr(" downloading · stop waiting ones")
            onClicked: view.store.cancelQueued()
        }
        WallPill { fam: view.fam; label: I18n.tr("My library"); onClicked: view.studio.setDiscover(false) }
    }
}
