import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs
import QtQuick.Layouts
import MovixStudio

// Archivos del proyecto que no están donde estaban: se buscan en una carpeta (por nombre) o se
// señalan uno a uno.
Dialog {
    id: dlg

    required property ProjectController project
    property string locatingPath: ""

    title: qsTr("Archivos que faltan")
    modal: true
    anchors.centerIn: Overlay.overlay
    width: 620
    height: 440

    Connections {
        target: dlg.project
        function onMissingFilesChanged() {
            if (dlg.visible && dlg.project.missingFiles.length === 0)
                dlg.close()
        }
    }

    FolderDialog {
        id: folderDialog
        title: qsTr("Buscar en una carpeta y sus subcarpetas")
        onAccepted: dlg.project.locateMissingIn(selectedFolder)
    }
    FileDialog {
        id: fileDialog
        title: qsTr("Buscar el archivo")
        onAccepted: dlg.project.locateMissing(dlg.locatingPath, selectedFile)
    }

    footer: DialogButtonBox {
        Button {
            text: dlg.project.locating ? qsTr("Buscando…") : qsTr("Buscar en una carpeta…")
            highlighted: true
            enabled: !dlg.project.locating && dlg.project.missingFiles.length > 0
            onClicked: folderDialog.open()
        }
        Button { text: qsTr("Cerrar"); DialogButtonBox.buttonRole: DialogButtonBox.RejectRole }
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 10
        Label {
            Layout.fillWidth: true
            wrapMode: Text.WordWrap
            text: qsTr("Estos archivos se movieron, cambiaron de nombre o están en un disco desconectado. Los clips que los usan se conservan y volverán a verse al reconectarlos.")
        }
        ListView {
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            spacing: 6
            model: dlg.project.missingFiles
            ScrollBar.vertical: ScrollBar {}
            delegate: Frame {
                id: row
                required property var modelData
                width: ListView.view.width - 12
                RowLayout {
                    anchors.fill: parent
                    spacing: 10
                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 2
                        Label {
                            Layout.fillWidth: true
                            text: row.modelData.name
                            elide: Text.ElideMiddle
                        }
                        Label {
                            Layout.fillWidth: true
                            text: row.modelData.path
                            color: Theme.textMuted
                            font.pixelSize: Theme.fontSmall
                            elide: Text.ElideMiddle
                        }
                    }
                    Button {
                        text: qsTr("Buscar…")
                        enabled: !dlg.project.locating
                        onClicked: {
                            dlg.locatingPath = row.modelData.path
                            fileDialog.open()
                        }
                    }
                }
            }
        }
    }
}
