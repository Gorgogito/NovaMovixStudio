import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import MovixStudio

// Crear imágenes a partir de una descripción con el Stable Diffusion del usuario. Se eligen las que
// pasan a la biblioteca; las demás no se guardan.
Dialog {
    id: dlg

    required property AiController ai
    required property ProjectController project
    readonly property var server: ai.imageServer
    readonly property bool ready: server.state === "ready"
    property var chosen: ({}) // índice → true

    title: qsTr("Crear imágenes")
    modal: true
    anchors.centerIn: Overlay.overlay
    width: Math.min(860, parent ? parent.width - 40 : 860)
    height: Math.min(640, parent ? parent.height - 40 : 640)
    closePolicy: Popup.CloseOnEscape

    onAboutToShow: ai.checkImageServer()
    readonly property int chosenCount: Object.keys(chosen).length
    readonly property var size: { project.canvasWidth; project.canvasHeight; return ai.imageSize(sizeCombo.currentIndex === 0 ? 0.55 : 1.0) }

    Connections {
        target: dlg.ai
        function onImagesCreated() { dlg.chosen = ({}) }
    }

    property string modelTitle: "" // "" = el cargado

    // «carpeta\modelo.safetensors [hash]» → «modelo»
    function shortName(title) { return title.replace(/^.*[\\/]/, "").replace(/\.\w+( \[\w+\])?$/, "") }

    function create() {
        ai.createImages({
            prompt: promptArea.text, negative: negativeField.text,
            model: modelCombo.currentIndex > 0 ? dlg.server.models[modelCombo.currentIndex - 1] : "",
            megapixels: sizeCombo.currentIndex === 0 ? 0.55 : 1.0, count: countBox.value, steps: stepsBox.value,
            seed: seedField.text === "" ? -1 : Number(seedField.text)
        })
    }

    footer: DialogButtonBox {
        Button {
            text: dlg.chosenCount > 0 ? qsTr("Añadir a la biblioteca (%1)").arg(dlg.chosenCount) : qsTr("Añadir a la biblioteca")
            enabled: dlg.chosenCount > 0
            DialogButtonBox.buttonRole: DialogButtonBox.ActionRole
            onClicked: {
                dlg.ai.addGeneratedImages(Object.keys(dlg.chosen).map(Number))
                dlg.chosen = ({})
            }
        }
        Button { text: qsTr("Cerrar"); DialogButtonBox.buttonRole: DialogButtonBox.RejectRole }
    }

    RowLayout {
        anchors.fill: parent
        spacing: 16

        ColumnLayout {
            Layout.preferredWidth: 340
            Layout.maximumWidth: 340
            Layout.fillHeight: true
            spacing: 8

            Label { text: qsTr("Qué quieres ver") }
            ScrollView {
                Layout.fillWidth: true
                Layout.fillHeight: true
                Layout.minimumHeight: 80
                TextArea {
                    id: promptArea
                    wrapMode: TextArea.Wrap
                    placeholderText: qsTr("snowy mountains at sunrise, fog, scenery")
                    background: Rectangle { color: Theme.surface; border.color: promptArea.activeFocus ? Theme.accent : Theme.border; radius: 3 }
                }
            }
            Label {
                Layout.fillWidth: true
                wrapMode: Text.WordWrap
                color: Theme.textMuted
                font.pixelSize: Theme.fontSmall
                text: qsTr("Descríbelo en inglés: estos modelos lo entienden mejor.")
            }
            Label { text: qsTr("Qué evitar") }
            TextField {
                id: negativeField
                Layout.fillWidth: true
                text: "nsfw, nude, lowres, blurry, watermark, text, signature"
            }
            GridLayout {
                Layout.fillWidth: true
                columns: 2
                columnSpacing: 10
                rowSpacing: 6
                Label { text: qsTr("Modelo") }
                ComboBox {
                    id: modelCombo
                    Layout.fillWidth: true
                    enabled: dlg.ready
                    model: [dlg.server.current ? qsTr("El cargado: %1").arg(dlg.shortName(dlg.server.current)) : qsTr("El cargado")]
                           .concat((dlg.server.models ?? []).map(dlg.shortName))
                    // Al volver a comprobar el servidor la lista se rehace: se conserva el elegido.
                    onActivated: dlg.modelTitle = currentIndex > 0 ? dlg.server.models[currentIndex - 1] : ""
                    onModelChanged: Qt.callLater(restore)
                    function restore() { currentIndex = dlg.modelTitle === "" ? 0 : (dlg.server.models ?? []).indexOf(dlg.modelTitle) + 1 }
                }
                Label { text: qsTr("Tamaño") }
                ComboBox {
                    id: sizeCombo
                    Layout.fillWidth: true
                    model: [qsTr("Pequeño (más rápido)"), qsTr("Normal")]
                }
                Label { text: qsTr("Cantidad") }
                SpinBox { id: countBox; from: 1; to: 4; value: 1 }
                Label { text: qsTr("Pasos") }
                SpinBox { id: stepsBox; from: 8; to: 50; value: 25; editable: true }
                Label { text: qsTr("Semilla") }
                TextField {
                    id: seedField
                    Layout.fillWidth: true
                    placeholderText: qsTr("Al azar")
                    validator: RegularExpressionValidator { regularExpression: /[0-9]{0,10}/ }
                }
            }
            Label {
                Layout.fillWidth: true
                wrapMode: Text.WordWrap
                color: Theme.textMuted
                font.pixelSize: Theme.fontSmall
                text: qsTr("%1 × %2, con la proporción del proyecto. Con otro modelo que el cargado, Stable Diffusion tarda más: lo carga y luego vuelve al suyo.").arg(dlg.size.width).arg(dlg.size.height)
            }
            Label {
                Layout.fillWidth: true
                visible: dlg.server.memory !== ""
                wrapMode: Text.WordWrap
                color: Theme.textMuted
                font.pixelSize: Theme.fontSmall
                text: dlg.server.memory ?? ""
            }
            Button {
                Layout.fillWidth: true
                highlighted: true
                text: qsTr("Crear")
                enabled: dlg.ready && !dlg.ai.busy && promptArea.text.trim() !== ""
                onClicked: dlg.create()
            }
        }

        ColumnLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            spacing: 8

            // Sin servidor: qué pasa y cómo arreglarlo.
            Label {
                Layout.fillWidth: true
                visible: !dlg.ready
                wrapMode: Text.WordWrap
                text: dlg.server.state === "checking" ? qsTr("Buscando Stable Diffusion…") : dlg.server.message ?? ""
            }
            RowLayout {
                Layout.fillWidth: true
                visible: dlg.server.state === "off"
                TextField {
                    id: addressField
                    Layout.fillWidth: true
                    text: dlg.server.address ?? ""
                    onAccepted: dlg.ai.setImageServerAddress(text)
                }
                Button { text: qsTr("Comprobar"); onClicked: dlg.ai.setImageServerAddress(addressField.text) }
            }

            RowLayout {
                Layout.fillWidth: true
                visible: dlg.ai.busy
                Label { text: dlg.ai.status; elide: Text.ElideRight; Layout.maximumWidth: 260 }
                ProgressBar { Layout.fillWidth: true; value: Math.max(0, dlg.ai.progress); indeterminate: dlg.ai.progress < 0 }
                Button { text: qsTr("Cancelar"); flat: true; onClicked: dlg.ai.cancel() }
            }
            Label {
                Layout.fillWidth: true
                visible: dlg.ready && !dlg.ai.busy && dlg.ai.generatedImages.length === 0
                wrapMode: Text.WordWrap
                color: Theme.textMuted
                text: qsTr("Las imágenes aparecerán aquí. Haz clic en las que quieras llevar a la biblioteca.")
            }
            GridView {
                id: grid
                Layout.fillWidth: true
                Layout.fillHeight: true
                clip: true
                boundsBehavior: Flickable.StopAtBounds
                cellWidth: width / 2
                cellHeight: cellWidth * Math.min(1.4, project.canvasHeight / Math.max(1, project.canvasWidth)) + 26
                model: dlg.ai.generatedImages
                ScrollBar.vertical: ScrollBar {}
                readonly property ProjectController project: dlg.project
                delegate: Item {
                    id: cell
                    required property int index
                    required property var modelData
                    readonly property bool picked: dlg.chosen[index] === true
                    width: grid.cellWidth
                    height: grid.cellHeight
                    Rectangle {
                        anchors.fill: parent
                        anchors.margins: 4
                        radius: 4
                        color: Theme.surface
                        border.width: cell.picked ? 2 : 1
                        border.color: cell.picked ? Theme.accent : Theme.border
                        Image {
                            anchors.fill: parent
                            anchors.margins: 3
                            anchors.bottomMargin: 22
                            source: cell.modelData.url
                            fillMode: Image.PreserveAspectFit
                            asynchronous: true
                            sourceSize.width: 640
                        }
                        Text {
                            anchors.left: parent.left
                            anchors.right: parent.right
                            anchors.bottom: parent.bottom
                            anchors.margins: 5
                            elide: Text.ElideRight
                            color: Theme.textMuted
                            font.pixelSize: Theme.fontSmall
                            text: (cell.modelData.added ? qsTr("En la biblioteca") + " · " : "") + qsTr("Semilla %1").arg(cell.modelData.seed.toFixed(0))
                        }
                    }
                    MouseArea {
                        anchors.fill: parent
                        enabled: !cell.modelData.added
                        cursorShape: enabled ? Qt.PointingHandCursor : Qt.ArrowCursor
                        onClicked: {
                            const c = Object.assign({}, dlg.chosen)
                            if (c[cell.index])
                                delete c[cell.index]
                            else
                                c[cell.index] = true
                            dlg.chosen = c
                        }
                    }
                }
            }
        }
    }
}
