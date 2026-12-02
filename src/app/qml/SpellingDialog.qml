import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import MovixStudio
import "Format.js" as Format

// Ortografía de los títulos y subtítulos con un diccionario Hunspell (sin IA, en local).
Dialog {
    id: dlg

    required property AiController ai
    readonly property var languages: [
        { code: "es", name: qsTr("Español") },
        { code: "en", name: qsTr("Inglés") }
    ]
    readonly property string language: languages[languageCombo.currentIndex].code
    property bool available: false
    property double downloadMB: 0
    property var issues: []
    property bool checked: false

    title: qsTr("Revisar la ortografía")
    modal: true
    anchors.centerIn: Overlay.overlay
    width: 640
    height: Math.min(600, Overlay.overlay ? Overlay.overlay.height - 80 : 600)

    function refresh() {
        available = ai.spellingAvailable(language)
        downloadMB = ai.pendingDownloadMB(language === "es" ? "dict-es-pe" : "dict-en-us")
        issues = available ? ai.checkSpelling(language) : []
        checked = available
    }
    onAboutToShow: refresh()
    Connections {
        target: dlg.ai
        function onModelsChanged() { if (dlg.visible) dlg.refresh() }
    }

    footer: DialogButtonBox {
        Button { text: qsTr("Volver a revisar"); enabled: dlg.available; onClicked: dlg.refresh() }
        Button { text: qsTr("Cerrar"); DialogButtonBox.buttonRole: DialogButtonBox.RejectRole }
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 10

        RowLayout {
            Label { text: qsTr("Idioma del texto") }
            ComboBox {
                id: languageCombo
                Layout.fillWidth: true
                model: dlg.languages
                textRole: "name"
                onActivated: dlg.refresh()
            }
        }
        RowLayout {
            Layout.fillWidth: true
            visible: !dlg.available
            Label {
                Layout.fillWidth: true
                wrapMode: Text.WordWrap
                color: Theme.textMuted
                text: qsTr("Hace falta el diccionario de este idioma (%1 MB, se descarga una sola vez).").arg(Math.max(1, Math.round(dlg.downloadMB * 10) / 10))
            }
            Button {
                text: dlg.ai.busy ? qsTr("Descargando…") : qsTr("Descargar")
                enabled: !dlg.ai.busy
                highlighted: true
                onClicked: dlg.ai.installDictionary(dlg.language)
            }
        }
        Label {
            Layout.fillWidth: true
            visible: dlg.available && dlg.checked && dlg.issues.length === 0
            wrapMode: Text.WordWrap
            color: Theme.textMuted
            text: qsTr("No hay palabras dudosas en los títulos ni en los subtítulos.")
        }
        Label {
            Layout.fillWidth: true
            visible: dlg.issues.length > 0
            wrapMode: Text.WordWrap
            color: Theme.textMuted
            font.pixelSize: Theme.fontSmall
            text: qsTr("%n palabra(s) dudosa(s). El diccionario no corrige la gramática ni los nombres propios: revisa cada propuesta.", "", dlg.issues.length)
        }
        ListView {
            Layout.fillWidth: true
            Layout.fillHeight: true
            visible: dlg.issues.length > 0
            clip: true
            spacing: 6
            model: dlg.issues
            ScrollBar.vertical: ScrollBar {}
            delegate: Frame {
                id: row
                required property var modelData
                width: ListView.view.width - 12
                ColumnLayout {
                    anchors.fill: parent
                    spacing: 4
                    Label {
                        Layout.fillWidth: true
                        elide: Text.ElideRight
                        text: qsTr("«%1» en %2 · «%3»").arg(row.modelData.word).arg(Format.duration(row.modelData.seconds)).arg(row.modelData.text)
                    }
                    RowLayout {
                        Layout.fillWidth: true
                        ComboBox {
                            id: choice
                            Layout.fillWidth: true
                            editable: true
                            model: row.modelData.suggestions
                            editText: row.modelData.suggestions.length > 0 ? row.modelData.suggestions[0] : row.modelData.word
                        }
                        Button {
                            text: qsTr("Cambiar")
                            highlighted: true
                            enabled: choice.editText.length > 0 && choice.editText !== row.modelData.word
                            onClicked: {
                                dlg.ai.replaceMisspelling(row.modelData.clipId, row.modelData.start, row.modelData.length, row.modelData.word, choice.editText)
                                dlg.refresh()
                            }
                        }
                        Button { text: qsTr("Ignorar"); onClicked: { dlg.ai.ignoreWord(row.modelData.word); dlg.refresh() } }
                        Button { text: qsTr("Añadir"); onClicked: { dlg.ai.addToDictionary(row.modelData.word); dlg.refresh() }
                            ToolTip.visible: hovered
                            ToolTip.text: qsTr("Guarda la palabra en tu diccionario personal") }
                    }
                }
            }
        }
        Item { Layout.fillHeight: true; visible: dlg.issues.length === 0 }
    }
}
