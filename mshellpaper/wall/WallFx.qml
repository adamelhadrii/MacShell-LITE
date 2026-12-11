import QtQuick

// A picture that changes into another picture through wallfx.frag.
// reset(url) shows a picture at once; go(url, mode, origin, ms) animates to it. Used by the picker's stage and by the
// desktop transition layer. If the shader cannot be used, the new picture simply replaces the old one.
Item {
    id: fx

    property bool flip: false                 // which of the two images is on screen
    readonly property Image front: flip ? imgB : imgA
    readonly property Image back: flip ? imgA : imgB
    property real progress: 0
    property int mode: 0
    property point origin: Qt.point(0.5, 0.5)
    property int duration: 1100
    property color glow: "#38E6A8"
    property size decodeSize: Qt.size(1920, 1080)
    property bool pending: false              // the back image is loading
    property bool broken: false               // shader failed
    readonly property bool busy: pending || anim.running
    readonly property bool ready: front.status === Image.Ready
    property var queued: null

    signal finished()
    signal failed()

    function reset(url) {
        anim.stop(); pending = false; queued = null; progress = 0;
        if (String(front.source) !== String(url)) front.source = url;
    }
    function go(url, m, at, ms) {
        if (anim.running) { queued = [url, m, at, ms]; return; }
        mode = m; origin = at || Qt.point(0.5, 0.5); duration = ms || 1100;
        if (String(front.source) === String(url)) { pending = false; finished(); return; }
        if (String(front.source) === "") { front.source = url; pending = false; finished(); return; }
        pending = true;
        back.source = url;
        maybeStart();
    }
    function maybeStart() {
        if (!pending) return;
        if (back.status === Image.Error) { pending = false; failed(); return; }
        if (back.status !== Image.Ready) return;
        if (front.status !== Image.Ready || broken) { commit(); return; }
        pending = false;
        anim.restart();
    }
    function commit() {
        pending = false;
        flip = !flip;
        progress = 0;
        finished();
        if (queued) { var q = queued; queued = null; go(q[0], q[1], q[2], q[3]); }
    }

    Image {
        id: imgA
        anchors.fill: parent
        visible: fx.broken && !fx.flip
        asynchronous: true
        cache: false
        fillMode: Image.PreserveAspectCrop
        sourceSize: fx.decodeSize
        onStatusChanged: fx.maybeStart()
    }
    Image {
        id: imgB
        anchors.fill: parent
        visible: fx.broken && fx.flip
        asynchronous: true
        cache: false
        fillMode: Image.PreserveAspectCrop
        sourceSize: fx.decodeSize
        onStatusChanged: fx.maybeStart()
    }
    ShaderEffect {
        anchors.fill: parent
        visible: !fx.broken && fx.front.status === Image.Ready
        fragmentShader: Qt.resolvedUrl("wallfx.frag.qsb")
        onStatusChanged: if (status === ShaderEffect.Error) fx.broken = true
        property real progress: fx.progress
        property real mode: fx.mode
        property vector2d itemSize: Qt.vector2d(width, height)
        property vector2d fromSize: Qt.vector2d(fx.front.implicitWidth, fx.front.implicitHeight)
        property vector2d toSize: fx.back.status === Image.Ready ? Qt.vector2d(fx.back.implicitWidth, fx.back.implicitHeight) : fromSize
        property vector2d origin: Qt.vector2d(fx.origin.x, fx.origin.y)
        property color glow: fx.glow
        property var fromTex: fx.front
        property var toTex: fx.back.status === Image.Ready ? fx.back : fx.front
    }
    NumberAnimation {
        id: anim
        target: fx; property: "progress"
        from: 0; to: 1
        duration: fx.duration
        easing.type: Easing.InOutSine
        onFinished: fx.commit()
    }
}
