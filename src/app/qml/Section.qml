import QtQuick
import QtQuick.Layouts
import MovixStudio

// Sección plegable de un panel. Recuerda si está abierta (Workspace); mientras el usuario no lo elija,
// se abre si `startOpen` o si lo que contiene está en uso (`active`, que también pone un punto).
ColumnLayout {
    id: section

    required property string key
    required property string title
    property bool startOpen: true
    property bool active: false
    default property alias content: body.data

    property string choice: Workspace.value("seccion/" + key, "") // "", "abierta" o "cerrada"
    readonly property bool open: choice === "" ? startOpen || used : choice === "abierta"
    property bool used: false // no se pliega sola al quitar lo que contiene (a mitad de un arrastre)
    onActiveChanged: if (active) used = true
    Component.onCompleted: if (active) used = true
    function toggle() {
        choice = open ? "cerrada" : "abierta"
        Workspace.set("seccion/" + key, choice)
    }

    Layout.fillWidth: true
    spacing: 4

    Connections {
        target: Workspace
        function onWasReset() { section.choice = "" }
    }

    Item {
        Layout.fillWidth: true
        Layout.topMargin: 6
        implicitHeight: 24
        Accessible.role: Accessible.Button
        Accessible.name: section.title
        Accessible.onPressAction: section.toggle()
        Rectangle {
            anchors.fill: parent
            anchors.leftMargin: -4
            anchors.rightMargin: -4
            radius: 4
            color: Theme.surfaceHover
            visible: area.containsMouse
        }
        Text {
            id: arrow
            anchors.verticalCenter: parent.verticalCenter
            width: 12
            horizontalAlignment: Text.AlignHCenter
            text: "›"
            rotation: section.open ? 90 : 0
            color: Theme.textMuted
            font.pixelSize: Theme.fontNormal + 2
        }
        Text {
            anchors.left: arrow.right
            anchors.leftMargin: 4
            anchors.right: parent.right
            anchors.verticalCenter: parent.verticalCenter
            elide: Text.ElideRight
            text: section.active && !section.open ? section.title + " •" : section.title
            color: Theme.accentHover
            font.pixelSize: Theme.fontSmall
            font.bold: true
            font.letterSpacing: 0.8
            font.capitalization: Font.AllUppercase
        }
        MouseArea {
            id: area
            anchors.fill: parent
            hoverEnabled: true
            cursorShape: Qt.PointingHandCursor
            onClicked: section.toggle()
        }
    }
    ColumnLayout {
        id: body
        Layout.fillWidth: true
        visible: section.open
        spacing: 8
    }
}
