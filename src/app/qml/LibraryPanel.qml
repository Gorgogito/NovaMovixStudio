import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import MovixStudio

// Biblioteca con pestañas: medios del proyecto, plantillas de título, elementos (formas, stickers
// y pantalla dividida), efectos, transiciones y transcripción.
Rectangle {
    id: library

    required property ProjectController project
    required property AiController ai
    signal importRequested()
    signal missingRequested()
    signal previewRequested(var mediaId)
    signal transcribeRequested()
    signal timelineRequested()
    signal drawRequested(string tool) // "pen" o "pencil": dibujar sobre el visor
    signal stickerImportRequested()

    // Hay palabras seleccionadas en la transcripción visible (la tecla Supr las corta).
    readonly property bool wordSelectionActive: current === 5 && transcript.hasSelection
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
            elide: Text.ElideRight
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
            Tab { text: qsTr("Elementos"); active: library.current === 2; onClicked: library.current = 2 }
            Tab { text: qsTr("Efectos"); active: library.current === 3; onClicked: library.current = 3 }
            Tab { text: qsTr("Transiciones"); Layout.preferredWidth: implicitContentWidth * 1.2; active: library.current === 4; onClicked: library.current = 4 }
            Tab { text: qsTr("Texto"); active: library.current === 5; onClicked: library.current = 5 }
        }
        Rectangle { Layout.fillWidth: true; height: 1; color: Theme.border }

        StackLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            currentIndex: library.current

            MediaBin {
                project: library.project
                onImportRequested: library.importRequested()
                onMissingRequested: library.missingRequested()
                onPreviewRequested: (id) => library.previewRequested(id)
            }

            // Plantillas de título y, si hay instalados, generadores OpenFX (se usan igual).
            CatalogBrowser {
                project: library.project
                hint: qsTr("Arrastra un título a la línea de tiempo o haz doble clic para añadirlo en el cabezal. Guarda los tuyos como plantilla desde las propiedades de un título.")
                mimeKey: "application/x-movix-title"
                items: library.project.titlePresets.map((t, i) => ({ key: "ti/" + t.id, value: String(i), name: t.name,
                                                                     category: t.category, preview: t.preview, glyph: "T",
                                                                     removable: t.user }))
                       .concat(library.project.ofxGenerators.map(g => ({ key: "ti/ofx:" + g.id, value: "ofx:" + g.id, name: g.label,
                                                                         category: qsTr("Generadores OpenFX"), preview: "", glyph: "✦",
                                                                         mimeKey: "application/x-movix-generator", mimeValue: g.id })))
                onActivated: (value) => {
                    if (value.startsWith("ofx:"))
                        library.project.addGenerator(value.substring(4))
                    else
                        library.project.addTitle(Number(value))
                }
                onRemoveRequested: (value) => library.project.removeTitleTemplate(Number(value))
            }

            // Formas (con dibujo a mano), stickers animados y pantalla dividida.
            ColumnLayout {
                id: elements
                property int section: 0 // 0 formas, 1 stickers, 2 pantalla dividida
                spacing: 0
                RowLayout {
                    Layout.fillWidth: true
                    Layout.margins: 10
                    Layout.bottomMargin: 0
                    spacing: 4
                    Repeater {
                        model: [qsTr("Formas"), qsTr("Stickers"), qsTr("Pantalla dividida")]
                        Button {
                            required property int index
                            required property string modelData
                            Layout.fillWidth: true
                            text: modelData
                            focusPolicy: Qt.NoFocus
                            highlighted: elements.section === index
                            onClicked: elements.section = index
                        }
                    }
                }
                RowLayout {
                    visible: elements.section === 0
                    Layout.fillWidth: true
                    Layout.margins: 10
                    Layout.bottomMargin: 0
                    spacing: 4
                    Button {
                        Layout.fillWidth: true
                        text: qsTr("Pluma")
                        focusPolicy: Qt.NoFocus
                        ToolTip.visible: hovered
                        ToolTip.delay: 500
                        ToolTip.text: qsTr("Dibuja en el visor punto a punto; arrastra para curvar.")
                        onClicked: library.drawRequested("pen")
                    }
                    Button {
                        Layout.fillWidth: true
                        text: qsTr("Lápiz")
                        focusPolicy: Qt.NoFocus
                        ToolTip.visible: hovered
                        ToolTip.delay: 500
                        ToolTip.text: qsTr("Dibuja a mano alzada en el visor.")
                        onClicked: library.drawRequested("pencil")
                    }
                }
                Button {
                    visible: elements.section === 1
                    Layout.fillWidth: true
                    Layout.margins: 10
                    Layout.bottomMargin: 0
                    text: qsTr("Importar sticker (Lottie)…")
                    focusPolicy: Qt.NoFocus
                    onClicked: library.stickerImportRequested()
                }
                RowLayout {
                    visible: elements.section === 2
                    Layout.fillWidth: true
                    Layout.margins: 10
                    Layout.bottomMargin: 0
                    Text {
                        text: qsTr("Separación")
                        color: Theme.textMuted
                        font.pixelSize: Theme.fontSmall + 1
                    }
                    ComboBox {
                        id: gap
                        Layout.fillWidth: true
                        focusPolicy: Qt.NoFocus
                        readonly property var values: [0, 0.006, 0.014, 0.028]
                        model: [qsTr("Sin separación"), qsTr("Fina"), qsTr("Media"), qsTr("Ancha")]
                    }
                }
                StackLayout {
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    currentIndex: elements.section
                    CatalogBrowser {
                        project: library.project
                        hint: qsTr("Arrastra una forma a la línea de tiempo o haz doble clic. Se ajusta en las propiedades del clip.")
                        mimeKey: "application/x-movix-shape"
                        items: library.project.shapeCatalog.map(s => ({ key: "sh/" + s.id, value: s.id, name: s.name,
                                                                        category: s.category, preview: s.preview, glyph: "◆" }))
                        onActivated: (value) => library.project.addShape(value)
                    }
                    CatalogBrowser {
                        project: library.project
                        hint: qsTr("Arrastra un sticker a la línea de tiempo o haz doble clic.")
                        mimeKey: "application/x-movix-sticker"
                        items: library.project.stickerCatalog.map(s => ({ key: "st/" + s.source, value: s.source, name: s.name,
                                                                          category: s.category, preview: s.preview, glyph: "★",
                                                                          removable: s.user, removeText: qsTr("Quitar de mis stickers"),
                                                                          removeHint: qsTr("%1 (importado: clic derecho para quitarlo)") }))
                        onActivated: (value) => library.project.addSticker(value)
                        onRemoveRequested: (value) => library.project.removeUserSticker(value)
                    }
                    CatalogBrowser {
                        project: library.project
                        hint: qsTr("Selecciona los clips de video y haz doble clic en una disposición. El número 1 es el clip de la pista más baja.")
                        items: library.project.layoutCatalog.map(l => ({ key: "ly/" + l.id, value: l.id, name: l.name,
                                                                         category: l.category, preview: l.preview, glyph: "▦" }))
                        onActivated: (value) => library.project.applyLayout(value, gap.values[gap.currentIndex])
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
