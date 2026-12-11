import QtQuick

// the round button of the picker
Rectangle {
    id: pill
    property string label: ""
    property bool on: false
    property color dot: "transparent"
    property color tone: "#0A84FF"
    property string fam: "Open Runde"
    signal clicked(int button)
    implicitWidth: row.implicitWidth + 22
    implicitHeight: 30
    radius: height / 2
    color: on ? Qt.rgba(tone.r, tone.g, tone.b, 0.85) : Qt.rgba(1, 1, 1, ma.containsMouse ? 0.22 : 0.09)
    Behavior on color { ColorAnimation { duration: 120 } }
    scale: ma.pressed ? 0.95 : 1
    Behavior on scale { NumberAnimation { duration: 90 } }
    Row {
        id: row
        anchors.centerIn: parent
        spacing: 6
        Rectangle { visible: pill.dot.a > 0; width: 10; height: 10; radius: 5; color: pill.dot; anchors.verticalCenter: parent.verticalCenter }
        Text { text: pill.label; color: "white"; font.family: pill.fam; font.pixelSize: 12; font.weight: Font.Medium; anchors.verticalCenter: parent.verticalCenter }
    }
    MouseArea { id: ma; anchors.fill: parent; hoverEnabled: true; acceptedButtons: Qt.LeftButton | Qt.RightButton; onClicked: mouse => pill.clicked(mouse.button) }
}
