import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs
import QtQuick.Layouts
import MovixStudio

// Miniatura de portada: un fotograma del video (o una imagen de la biblioteca) con un título encima.
Dialog {
    id: dlg

    required property CoverController cover
    required property ProjectController project
    property string suggestedText: "" // el título del guion, si lo hay
    signal imagesRequested() // abrir «Crear imágenes»

    property string path: "" // vacío = un fotograma del video
    property real frame: 0
    property string design: cover.designs[0].id
    property string tint: "" // vacío = el color del diseño
    property var images: []
    property bool untouched: true // todavía no se ha elegido imagen
    readonly property var sizes: [
        { name: qsTr("YouTube (1280 × 720)"), w: 1280, h: 720 },
        { name: qsTr("Vertical (1080 × 1920)"), w: 1080, h: 1920 },
        { name: qsTr("Cuadrada (1080 × 1080)"), w: 1080, h: 1080 },
        { name: qsTr("Como el proyecto (%1 × %2)").arg(project.canvasWidth).arg(project.canvasHeight), w: project.canvasWidth, h: project.canvasHeight }
    ]
    readonly property var size: sizes[Math.max(0, sizeCombo.currentIndex)]
    readonly property var options: ({
        path: path, frame: frame, text: textArea.text, design: design, color: tint, width: size.w, height: size.h,
        focusX: focusXSlider.value, focusY: focusYSlider.value, clean: cleanCheck.checked
    })
    onOptionsChanged: if (visible) cover.update(options)

    function reload() {
        images = cover.images()
        cover.findFrames(cleanCheck.checked)
        cover.update(options)
    }

    title: qsTr("Crear miniatura de portada")
    modal: true
    anchors.centerIn: Overlay.overlay
    width: Math.min(980, parent ? parent.width - 40 : 980)
    height: Math.min(680, parent ? parent.height - 40 : 680)
    closePolicy: Popup.CloseOnEscape

    onAboutToShow: {
        frame = cover.currentFrame()
        path = ""
        untouched = true
        if (textArea.text === "")
            textArea.text = suggestedText
        if (sizeCombo.currentIndex < 0)
            sizeCombo.currentIndex = project.canvasHeight > project.canvasWidth ? 1 : project.canvasHeight === project.canvasWidth ? 2 : 0
        reload()
        if (project.durationFrames <= 0 && images.length > 0)
            path = images[0].path
    }

    // Con el cabezal al principio (donde suele haber un fundido o nada), se propone el mejor fotograma.
    Connections {
        target: dlg.cover
        enabled: dlg.visible
        function onFramesChanged() {
            if (dlg.untouched && dlg.path === "" && dlg.frame === 0 && dlg.cover.frames.length > 0)
                dlg.frame = dlg.cover.frames.reduce((a, b) => b.score > a.score ? b : a).frame
        }
    }

    // Las imágenes que se importen o se creen con la ventana abierta.
    Connections {
        target: dlg.project
        enabled: dlg.visible
        function onTimelineChanged() { dlg.images = dlg.cover.images() }
    }

    footer: DialogButtonBox {
        Button {
            text: dlg.cover.saving ? qsTr("Guardando…") : qsTr("Guardar miniatura…")
            highlighted: true
            enabled: !dlg.cover.saving && dlg.cover.error === "" && String(dlg.cover.preview) !== ""
            DialogButtonBox.buttonRole: DialogButtonBox.ActionRole
            onClicked: {
                saveDialog.selectedFile = dlg.cover.suggestedFile()
                saveDialog.open()
            }
        }
        Button { text: qsTr("Cerrar"); DialogButtonBox.buttonRole: DialogButtonBox.RejectRole }
    }

    FileDialog {
        id: saveDialog
        title: qsTr("Guardar miniatura")
        fileMode: FileDialog.SaveFile
        defaultSuffix: "jpg"
        nameFilters: [qsTr("Imagen JPEG") + " (*.jpg *.jpeg)", qsTr("Imagen PNG") + " (*.png)"]
        onAccepted: dlg.cover.save(selectedFile, dlg.options)
    }

    // Una imagen que se puede elegir como fondo.
    component Choice: Rectangle {
        id: choice
        property alias source: picture.source
        property string label
        property bool picked: false
        signal chosen()
        width: 112
        height: 78
        radius: 4
        color: Theme.surface
        border.width: picked || activeFocus ? 2 : 1
        border.color: picked ? Theme.accent : activeFocus ? Theme.text : Theme.border
        activeFocusOnTab: true
        Accessible.role: Accessible.RadioButton
        Accessible.name: label
        Accessible.checked: picked
        Accessible.onPressAction: chosen()
        Keys.onSpacePressed: chosen()
        Keys.onReturnPressed: chosen()
        Image {
            id: picture
            anchors.fill: parent
            anchors.margins: 3
            anchors.bottomMargin: 18
            fillMode: Image.PreserveAspectFit
            asynchronous: true
            sourceSize.width: 224
        }
        Text {
            anchors { left: parent.left; right: parent.right; bottom: parent.bottom; margins: 3 }
            horizontalAlignment: Text.AlignHCenter
            elide: Text.ElideMiddle
            color: Theme.textMuted
            font.pixelSize: Theme.fontSmall
            text: choice.label
        }
        MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: choice.chosen() }
    }

    RowLayout {
        anchors.fill: parent
        spacing: 16

        ColumnLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            spacing: 8

            Rectangle {
                Layout.fillWidth: true
                Layout.fillHeight: true
                color: Theme.viewer
                radius: 4
                Image {
                    anchors.fill: parent
                    anchors.margins: 6
                    fillMode: Image.PreserveAspectFit
                    cache: false
                    source: dlg.cover.preview
                    Accessible.role: Accessible.Graphic
                    Accessible.name: qsTr("Vista previa de la miniatura")
                }
                Label {
                    anchors.centerIn: parent
                    width: parent.width - 40
                    visible: dlg.cover.error !== ""
                    wrapMode: Text.WordWrap
                    horizontalAlignment: Text.AlignHCenter
                    color: Theme.textMuted
                    text: dlg.cover.error
                }
            }

            RowLayout {
                Layout.fillWidth: true
                Label { text: qsTr("Del video"); font.bold: true }
                BusyIndicator { visible: dlg.cover.searching; running: visible; implicitWidth: 20; implicitHeight: 20 }
                Label { visible: dlg.cover.searching; color: Theme.textMuted; text: qsTr("Buscando buenos fotogramas…") }
                Item { Layout.fillWidth: true }
                CheckBox {
                    id: cleanCheck
                    checked: true
                    text: qsTr("Sin los títulos ni subtítulos del video")
                    onToggled: dlg.cover.findFrames(checked)
                }
            }
            ListView {
                Layout.fillWidth: true
                Layout.preferredHeight: 80
                orientation: ListView.Horizontal
                spacing: 6
                clip: true
                boundsBehavior: Flickable.StopAtBounds
                model: dlg.cover.frames
                header: Row {
                    Button {
                        width: 112
                        height: 78
                        enabled: dlg.project.durationFrames > 0
                        text: qsTr("Donde está\nel cabezal")
                        onClicked: { dlg.untouched = false; dlg.path = ""; dlg.frame = dlg.cover.currentFrame() }
                    }
                    Item { width: 6; height: 1 }
                }
                delegate: Choice {
                    required property var modelData
                    source: modelData.url
                    label: modelData.time
                    picked: dlg.path === "" && dlg.frame === modelData.frame
                    onChosen: { dlg.untouched = false; dlg.path = ""; dlg.frame = modelData.frame }
                }
            }

            RowLayout {
                Layout.fillWidth: true
                Label { text: qsTr("Imágenes de la biblioteca"); font.bold: true }
                Item { Layout.fillWidth: true }
                Button { flat: true; text: qsTr("Crear una con IA…"); onClicked: dlg.imagesRequested() }
            }
            Label {
                visible: dlg.images.length === 0
                color: Theme.textMuted
                text: qsTr("No hay ninguna en este proyecto.")
            }
            ListView {
                Layout.fillWidth: true
                Layout.preferredHeight: 80
                visible: dlg.images.length > 0
                orientation: ListView.Horizontal
                spacing: 6
                clip: true
                boundsBehavior: Flickable.StopAtBounds
                model: dlg.images
                delegate: Choice {
                    required property var modelData
                    source: "image://thumbs/0/" + encodeURIComponent(modelData.path)
                    label: modelData.name
                    picked: dlg.path === modelData.path
                    onChosen: { dlg.untouched = false; dlg.path = modelData.path }
                }
            }
        }

        ColumnLayout {
            Layout.preferredWidth: 290
            Layout.maximumWidth: 290
            Layout.fillHeight: true
            spacing: 8

            Label { text: qsTr("Título") }
            ScrollView {
                Layout.fillWidth: true
                Layout.preferredHeight: 90
                TextArea {
                    id: textArea
                    wrapMode: TextArea.Wrap
                    placeholderText: qsTr("Pocas palabras, que se lean en pequeño")
                    Accessible.name: qsTr("Título de la miniatura")
                    background: Rectangle { color: Theme.surface; border.color: textArea.activeFocus ? Theme.accent : Theme.border; radius: 3 }
                }
            }
            Label {
                Layout.fillWidth: true
                wrapMode: Text.WordWrap
                color: Theme.textMuted
                font.pixelSize: Theme.fontSmall
                text: qsTr("Se reparte y se ajusta solo. Con Intro eliges tú las líneas. Sin título, queda solo la imagen.")
            }

            Label { text: qsTr("Diseño") }
            Flow {
                Layout.fillWidth: true
                spacing: 6
                Repeater {
                    model: dlg.cover.designs
                    Button {
                        required property var modelData
                        text: modelData.name
                        checkable: true
                        autoExclusive: true
                        checked: dlg.design === modelData.id
                        highlighted: checked
                        onClicked: { dlg.design = modelData.id; dlg.tint = "" }
                    }
                }
            }

            Label { text: qsTr("Color") }
            Flow {
                Layout.fillWidth: true
                spacing: 8
                Repeater {
                    model: [{ name: qsTr("El del diseño"), color: "" }, { name: qsTr("Amarillo"), color: "#ffd23f" }, { name: qsTr("Rojo"), color: "#ff3d57" },
                            { name: qsTr("Naranja"), color: "#ff8a1f" }, { name: qsTr("Verde"), color: "#2fd67b" }, { name: qsTr("Celeste"), color: "#21d4fd" },
                            { name: qsTr("Violeta"), color: "#7c6cff" }, { name: qsTr("Blanco"), color: "#ffffff" }]
                    AbstractButton {
                        id: swatch
                        required property var modelData
                        readonly property bool picked: dlg.tint === modelData.color
                        implicitWidth: 26
                        implicitHeight: 26
                        Accessible.name: modelData.name
                        ToolTip.visible: hovered
                        ToolTip.text: modelData.name
                        onClicked: dlg.tint = modelData.color
                        background: Rectangle {
                            radius: 13
                            color: swatch.modelData.color !== "" ? swatch.modelData.color : dlg.cover.designs.find(d => d.id === dlg.design).color
                            border.width: swatch.picked || swatch.visualFocus ? 3 : 1
                            border.color: swatch.picked ? Theme.accentHover : swatch.visualFocus ? Theme.text : Theme.border
                            Text { anchors.centerIn: parent; visible: swatch.modelData.color === ""; text: "A"; font.bold: true; color: "#101420" }
                        }
                    }
                }
            }

            Label { text: qsTr("Tamaño") }
            ComboBox { id: sizeCombo; Layout.fillWidth: true; currentIndex: -1; model: dlg.sizes; textRole: "name"; Accessible.name: qsTr("Tamaño") }

            Label { text: qsTr("Encuadre") }
            GridLayout {
                Layout.fillWidth: true
                columns: 2
                Label { text: qsTr("Horizontal"); color: Theme.textMuted }
                Slider { id: focusXSlider; Layout.fillWidth: true; from: 0; to: 1; value: 0.5; Accessible.name: qsTr("Encuadre horizontal") }
                Label { text: qsTr("Vertical"); color: Theme.textMuted }
                Slider { id: focusYSlider; Layout.fillWidth: true; from: 0; to: 1; value: 0.5; Accessible.name: qsTr("Encuadre vertical") }
            }
            Label {
                Layout.fillWidth: true
                wrapMode: Text.WordWrap
                color: Theme.textMuted
                font.pixelSize: Theme.fontSmall
                text: qsTr("Solo se nota si la imagen no tiene la misma proporción que la miniatura.")
            }
            Item { Layout.fillHeight: true }
        }
    }
}
