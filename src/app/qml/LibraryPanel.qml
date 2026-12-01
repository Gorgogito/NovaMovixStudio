import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import MovixStudio

// Biblioteca con pestañas: medios del proyecto, plantillas de título, efectos, transiciones y
// transcripción.
Rectangle {
    id: library

    required property ProjectController project
    required property AiController ai
    signal importRequested()
    signal previewRequested(var mediaId)
    signal transcribeRequested()
    signal timelineRequested()

    // Hay palabras seleccionadas en la transcripción visible (la tecla Supr las corta).
    readonly property bool wordSelectionActive: current === 4 && transcript.hasSelection
    function deleteWordSelection() { transcript.deleteSelection() }

    color: Theme.surface

    component Tab: AbstractButton {
        id: tab
        property bool active: false
        focusPolicy: Qt.NoFocus
        implicitHeight: 34
        Layout.fillWidth: true
        contentItem: Text {
            text: tab.text
            color: tab.active ? Theme.text : Theme.textMuted
            font.pixelSize: Theme.fontSmall + 1
            font.bold: tab.active
            horizontalAlignment: Text.AlignHCenter
            verticalAlignment: Text.AlignVCenter
        }
        background: Rectangle {
            color: tab.hovered ? Theme.surfaceRaised : "transparent"
            Rectangle {
                anchors.bottom: parent.bottom
                width: parent.width
                height: 2
                color: tab.active ? Theme.accent : "transparent"
            }
        }
    }

    property int current: 0

    ColumnLayout {
        anchors.fill: parent
        spacing: 0

        RowLayout {
            Layout.fillWidth: true
            spacing: 0
            Tab { text: qsTr("Medios"); active: library.current === 0; onClicked: library.current = 0 }
            Tab { text: qsTr("Títulos"); active: library.current === 1; onClicked: library.current = 1 }
            Tab { text: qsTr("Efectos"); active: library.current === 2; onClicked: library.current = 2 }
            Tab { text: qsTr("Transiciones"); active: library.current === 3; onClicked: library.current = 3 }
            Tab { text: qsTr("Texto"); active: library.current === 4; onClicked: library.current = 4 }
        }
        Rectangle { Layout.fillWidth: true; height: 1; color: Theme.border }

        StackLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            currentIndex: library.current

            MediaBin {
                project: library.project
                onImportRequested: library.importRequested()
                onPreviewRequested: (id) => library.previewRequested(id)
            }

            ScrollView {
                id: titlesTab
                contentWidth: availableWidth
                clip: true

                ColumnLayout {
                    width: titlesTab.availableWidth
                    spacing: 8
                    Text {
                        Layout.margins: 10
                        Layout.bottomMargin: 0
                        Layout.fillWidth: true
                        Layout.preferredWidth: 1 // que ajuste al panel en vez de ensancharlo
                        wrapMode: Text.WordWrap
                        text: qsTr("Arrastra un título a la línea de tiempo o haz doble clic para añadirlo en el cabezal. Guarda los tuyos como plantilla desde las propiedades de un título.")
                        color: Theme.textMuted
                        font.pixelSize: Theme.fontSmall + 1
                    }
                    GridLayout {
                        Layout.margins: 10
                        Layout.fillWidth: true
                        columns: 2
                        columnSpacing: 8
                        rowSpacing: 8
                        uniformCellWidths: true
                        Repeater {
                            model: library.project.titlePresets
                            PreviewCard {
                                required property var modelData
                                required property int index
                                Layout.fillWidth: true
                                Layout.preferredWidth: 1
                                label: modelData.name
                                preview: modelData.preview
                                glyph: "T"
                                mimeKey: "application/x-movix-title"
                                mimeValue: String(index)
                                removable: modelData.user
                                onActivated: library.project.addTitle(index)
                                onRemoveRequested: library.project.removeTitleTemplate(index)
                            }
                        }
                    }
                    // Generadores OpenFX instalados (como los títulos: se arrastran o con doble clic).
                    Text {
                        Layout.leftMargin: 10
                        Layout.rightMargin: 10
                        Layout.fillWidth: true
                        visible: library.project.ofxGenerators.length > 0
                        text: qsTr("Generadores OpenFX")
                        color: Theme.textMuted
                        font.pixelSize: Theme.fontSmall
                        font.bold: true
                    }
                    GridLayout {
                        Layout.leftMargin: 10
                        Layout.rightMargin: 10
                        Layout.fillWidth: true
                        visible: library.project.ofxGenerators.length > 0
                        columns: 2
                        columnSpacing: 8
                        rowSpacing: 8
                        uniformCellWidths: true
                        Repeater {
                            model: library.project.ofxGenerators
                            PreviewCard {
                                required property var modelData
                                Layout.fillWidth: true
                                Layout.preferredWidth: 1
                                label: modelData.label
                                mimeKey: "application/x-movix-generator"
                                mimeValue: modelData.id
                                onActivated: library.project.addGenerator(modelData.id)
                            }
                        }
                    }
                }
            }

            ColumnLayout {
                spacing: 0
                Button {
                    Layout.fillWidth: true
                    Layout.margins: 10
                    Layout.bottomMargin: 0
                    text: qsTr("Añadir capa de ajuste")
                    focusPolicy: Qt.NoFocus
                    ToolTip.visible: hovered
                    ToolTip.delay: 500
                    ToolTip.text: qsTr("Un clip en el cabezal cuyos efectos y color se aplican a todo lo de debajo.")
                    onClicked: library.project.addAdjustmentLayer()
                }
                CatalogBrowser {
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    project: library.project
                    hint: qsTr("Arrastra un efecto sobre un clip, o haz doble clic para añadirlo a los clips seleccionados. Se ajusta en la pestaña «Efectos» de las propiedades.")
                    mimeKey: "application/x-movix-effect"
                    items: library.project.effectCatalog.map(e => ({ key: "fx/" + e.id, value: e.id, name: e.name, category: e.category,
                                                                     preview: "fx/" + e.id, glyph: "✦" }))
                    onActivated: (value) => library.project.addEffectToSelection(value)
                }
            }

            CatalogBrowser {
                project: library.project
                hint: qsTr("Arrastra una transición al corte entre dos clips contiguos de la misma pista, o haz doble clic con el segundo seleccionado.")
                mimeKey: "application/x-movix-transition"
                // Las propias y las de los plugins OpenFX (estas sin miniatura).
                items: library.project.transitionCatalog.map(t => ({ key: "tr/" + t.type, value: t.type, name: t.name, category: t.category,
                                                                     preview: "tr/" + t.type, glyph: "◐" }))
                       .concat(library.project.ofxTransitions.map(p => ({ key: "tr/ofx:" + p.id, value: "ofx:" + p.id, name: p.label,
                                                                          category: "OpenFX", preview: "", glyph: "✦" })))
                // Doble clic: en el corte de entrada del clip seleccionado, si lo tiene.
                onActivated: (value) => {
                    if (library.project.selection.length === 1)
                        library.project.setTransition(library.project.selection[0], value, 1.0)
                }
            }
            TranscriptPanel {
                id: transcript
                ai: library.ai
                project: library.project
                onTranscribeRequested: library.transcribeRequested()
                onSeekRequested: library.timelineRequested()
            }
        }
    }
}
