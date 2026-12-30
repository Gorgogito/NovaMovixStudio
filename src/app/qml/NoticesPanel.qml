import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import MovixStudio

// Historial de avisos de esta sesión, del más nuevo al más antiguo.
Popup {
    id: panel

    property int unread: 0
    property bool unreadError: false
    readonly property int count: notices.count

    function add(message, isError) {
        const time = Qt.formatTime(new Date(), "hh:mm:ss")
        const last = notices.count > 0 ? notices.get(0) : null
        if (last && last.message === message && last.isError === isError) {
            notices.setProperty(0, "times", last.times + 1)
            notices.setProperty(0, "time", time)
        } else {
            notices.insert(0, { message: message, isError: isError, time: time, times: 1 })
            if (notices.count > 200)
                notices.remove(200, notices.count - 200)
        }
        if (!opened) {
            unread += 1
            unreadError = unreadError || isError
        }
    }

    width: 420
    height: 440
    padding: 12
    onOpened: {
        unread = 0
        unreadError = false
    }

    ListModel { id: notices }

    background: Rectangle {
        color: Theme.surfaceRaised
        border.color: Theme.border
        radius: Theme.radius
    }
    contentItem: ColumnLayout {
        spacing: 8
        RowLayout {
            Layout.fillWidth: true
            Label { Layout.fillWidth: true; text: qsTr("Avisos de esta sesión"); font.bold: true }
            Button { text: qsTr("Vaciar"); flat: true; enabled: notices.count > 0; focusPolicy: Qt.NoFocus; onClicked: notices.clear() }
        }
        Label {
            Layout.fillWidth: true
            visible: notices.count === 0
            color: Theme.textMuted
            text: qsTr("Todavía no hay avisos.")
        }
        ListView {
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            spacing: 6
            model: notices
            boundsBehavior: Flickable.StopAtBounds
            ScrollBar.vertical: ScrollBar {}
            delegate: Rectangle {
                id: row
                required property string message
                required property bool isError
                required property string time
                required property int times
                width: ListView.view.width - 10
                height: entry.implicitHeight + 14
                radius: 4
                color: isError ? Theme.dangerSurface : Theme.surface
                ColumnLayout {
                    id: entry
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.top: parent.top
                    anchors.margins: 7
                    spacing: 2
                    Text {
                        text: (row.isError ? qsTr("%1 · Error").arg(row.time) : row.time) + (row.times > 1 ? " · ×" + row.times : "")
                        color: row.isError ? Theme.danger : Theme.textMuted
                        font.pixelSize: Theme.fontSmall
                    }
                    TextEdit { // se puede seleccionar y copiar
                        Layout.fillWidth: true
                        text: row.message
                        textFormat: TextEdit.PlainText
                        color: Theme.text
                        font.pixelSize: Theme.fontSmall + 1
                        wrapMode: TextEdit.Wrap
                        readOnly: true
                        selectByMouse: true
                        selectionColor: Theme.accent
                    }
                }
            }
        }
    }
}
