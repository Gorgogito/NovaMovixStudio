import QtQuick
import QtQuick.Controls
import QtQuick.Controls.impl
import QtQuick.Layouts
import MovixStudio
import "Format.js" as Format

// Biblioteca de medios del proyecto: importar, previsualizar y arrastrar a la línea de tiempo.
Rectangle {
    id: bin

    required property ProjectController project
    signal importRequested()
    signal missingRequested() // ver los archivos que faltan
    signal previewRequested(var mediaId)
    // Medios elegidos (Ctrl+clic añade o quita): para crear una multicámara.
    property var picked: []

    color: Theme.surface

    // Etiquetas que siempre se ofrecen como filtro rápido (las automáticas más útiles).
    readonly property var quickTags: ["video", "audio", "imagen", "vertical", "horizontal", "sin usar"]

    // El término de una etiqueta dentro de la búsqueda: «#etiqueta» o «#"dos palabras"».
    function tagTerm(tag) {
        return tag.indexOf(" ") >= 0 ? '#"' + tag + '"' : "#" + tag
    }
    function hasTerm(tag) {
        return (" " + project.mediaFilter + " ").indexOf(" " + tagTerm(tag) + " ") >= 0
    }
    function toggleTerm(tag) {
        const term = tagTerm(tag)
        if (hasTerm(tag))
            project.mediaFilter = (" " + project.mediaFilter + " ").replace(" " + term + " ", " ").trim()
        else
            project.mediaFilter = (project.mediaFilter.trim() + " " + term).trim()
    }

    Dialog {
        id: tagsDialog
        property var ids: []
        property bool adding: false
        title: qsTr("Etiquetas")
        modal: true
        anchors.centerIn: Overlay.overlay
        width: 440
        standardButtons: Dialog.Ok | Dialog.Cancel
        onAboutToShow: {
            tagsField.text = adding ? "" : bin.project.mediaTagsText(ids[0])
            tagsField.forceActiveFocus()
        }
        onAccepted: bin.project.setMediaTags(ids, tagsField.text, adding)
        ColumnLayout {
            anchors.fill: parent
            spacing: 8
            Label {
                Layout.fillWidth: true
                wrapMode: Text.WordWrap
                text: tagsDialog.adding ? qsTr("Etiquetas que se añadirán a los %1 medios elegidos, separadas por comas.").arg(tagsDialog.ids.length)
                                        : qsTr("Etiquetas separadas por comas (por ejemplo: playa, familia, verano).")
            }
            TextField {
                id: tagsField
                Layout.fillWidth: true
                onAccepted: tagsDialog.accept()
            }
        }
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 0

        RowLayout {
            Layout.fillWidth: true
            Layout.margins: 10
            spacing: 6

            Text {
                text: qsTr("Medios del proyecto")
                color: Theme.text
                font.pixelSize: Theme.fontNormal + 1
                font.bold: true
                Layout.fillWidth: true
            }
            BusyIndicator {
                running: bin.project.importing > 0
                visible: running
                Layout.preferredWidth: 22
                Layout.preferredHeight: 22
            }
            IconButton {
                iconName: "import"
                tip: qsTr("Importar medios (Ctrl+I)")
                size: 30
                onClicked: bin.importRequested()
            }
        }

        TextField {
            id: searchField
            Layout.fillWidth: true
            Layout.leftMargin: 10
            Layout.rightMargin: 10
            placeholderText: qsTr("Buscar por nombre, etiqueta o lo que se dice…")
            text: bin.project.mediaFilter
            selectByMouse: true
            font.pixelSize: Theme.fontSmall + 1
            onTextEdited: bin.project.mediaFilter = text
            Keys.onEscapePressed: { bin.project.mediaFilter = ""; focus = false }
            ToolTip.visible: hovered
            ToolTip.delay: 800
            ToolTip.text: qsTr("Varias palabras: deben estar todas. «#etiqueta» busca solo en las etiquetas; entre comillas, varias palabras juntas.")
        }
        Flow {
            Layout.fillWidth: true
            Layout.leftMargin: 10
            Layout.rightMargin: 10
            Layout.topMargin: 4
            Layout.bottomMargin: 4
            spacing: 4
            Repeater {
                model: bin.project.mediaTags.slice(0, 10).concat(bin.quickTags)
                delegate: Rectangle {
                    id: chip
                    required property string modelData
                    readonly property bool on: bin.project.mediaFilter.length >= 0 && bin.hasTerm(chip.modelData)
                    width: chipText.implicitWidth + 14
                    height: chipText.implicitHeight + 6
                    radius: height / 2
                    color: on ? Theme.accent : (chipHover.hovered ? Theme.surfaceHover : Theme.surfaceRaised)
                    Text {
                        id: chipText
                        anchors.centerIn: parent
                        text: chip.modelData
                        color: chip.on ? "white" : Theme.textMuted
                        font.pixelSize: Theme.fontSmall
                    }
                    HoverHandler { id: chipHover }
                    TapHandler { onTapped: bin.toggleTerm(chip.modelData) }
                }
            }
        }

        GridView {
            id: grid
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.leftMargin: 8
            Layout.rightMargin: 4
            clip: true
            model: bin.project.media
            cellWidth: Math.max(120, Math.floor(width / Math.max(1, Math.floor(width / 150))))
            cellHeight: cellWidth * 0.56 + 40 + 16 + (bin.project.mediaFilter !== "" ? 14 : 0)
            ScrollBar.vertical: ScrollBar {}

            delegate: Item {
                id: tile
                required property var mediaId
                required property string name
                required property string path
                required property real duration
                required property bool hasVideo
                required property bool hasAudio
                required property string thumbnail
                required property int usage
                required property var tags
                required property string hitText
                required property real hitTime
                required property bool missing
                required property int index
                // "" sin proxy, "ready" o el porcentaje mientras se crea.
                readonly property string proxy: bin.project.proxyRevision >= 0 && tile.hasVideo ? bin.project.proxyState(tile.mediaId) : ""
                readonly property bool isPicked: bin.picked.indexOf(tile.mediaId) >= 0

                width: grid.cellWidth
                height: grid.cellHeight

                Rectangle {
                    id: card
                    anchors.fill: parent
                    anchors.margins: 4
                    radius: Theme.radius
                    color: hover.hovered || dragArea.drag.active ? Theme.surfaceHover : Theme.surfaceRaised
                    border.color: tile.isPicked ? Theme.accent : "transparent"
                    border.width: 2

                    Drag.active: dragArea.drag.active
                    Drag.dragType: Drag.Automatic
                    Drag.supportedActions: Qt.CopyAction
                    Drag.mimeData: { "application/x-movix-media": String(tile.mediaId) }
                    Drag.imageSource: tile.thumbnail

                    Rectangle {
                        id: thumbBox
                        anchors.left: parent.left
                        anchors.right: parent.right
                        anchors.top: parent.top
                        anchors.margins: 4
                        height: width * 0.56
                        radius: 4
                        color: Theme.viewer
                        clip: true

                        Image {
                            anchors.fill: parent
                            source: tile.missing ? "" : tile.thumbnail
                            sourceSize.width: 320
                            fillMode: Image.PreserveAspectFit
                            asynchronous: true
                            visible: tile.hasVideo
                        }
                        IconImage {
                            anchors.centerIn: parent
                            source: "qrc:/qt/qml/MovixStudio/icons/music.svg"
                            sourceSize: Qt.size(36, 36)
                            visible: !tile.hasVideo
                            color: Theme.clipAudio
                        }
                        Rectangle {
                            anchors.centerIn: parent
                            width: missingText.implicitWidth + 12
                            height: missingText.implicitHeight + 6
                            radius: 3
                            color: Theme.dangerSurface
                            border.color: Theme.danger
                            visible: tile.missing
                            Text {
                                id: missingText
                                anchors.centerIn: parent
                                text: qsTr("Falta el archivo")
                                color: Theme.text
                                font.pixelSize: Theme.fontSmall
                            }
                        }
                        Rectangle {
                            anchors.right: parent.right
                            anchors.bottom: parent.bottom
                            anchors.margins: 4
                            width: durationText.implicitWidth + 8
                            height: durationText.implicitHeight + 4
                            radius: 3
                            color: "#B0000000"
                            Text {
                                id: durationText
                                anchors.centerIn: parent
                                text: Format.duration(tile.duration)
                                color: "white"
                                font.pixelSize: 10
                            }
                        }
                        Rectangle {
                            anchors.left: parent.left
                            anchors.top: parent.top
                            anchors.margins: 4
                            width: 8
                            height: 8
                            radius: 4
                            color: Theme.clipSelected
                            visible: tile.usage > 0
                            ToolTip.visible: usageHover.hovered
                            ToolTip.text: qsTr("En uso en la línea de tiempo")
                            HoverHandler { id: usageHover }
                        }
                        Rectangle {
                            anchors.right: parent.right
                            anchors.top: parent.top
                            anchors.margins: 4
                            width: proxyText.implicitWidth + 8
                            height: proxyText.implicitHeight + 4
                            radius: 3
                            color: tile.proxy === "ready" ? "#B0205020" : "#B0000000"
                            visible: tile.proxy !== ""
                            Text {
                                id: proxyText
                                anchors.centerIn: parent
                                text: tile.proxy === "ready" ? qsTr("Proxy") : qsTr("Proxy %1 %").arg(tile.proxy)
                                color: "white"
                                font.pixelSize: 10
                            }
                            ToolTip.visible: proxyHover.hovered
                            ToolTip.text: tile.proxy === "ready" ? qsTr("La vista previa usa una copia ligera; la exportación, el original")
                                                                 : qsTr("Creando una copia ligera para la vista previa")
                            HoverHandler { id: proxyHover }
                        }
                    }
                    Text {
                        anchors.left: parent.left
                        anchors.right: parent.right
                        anchors.top: thumbBox.bottom
                        anchors.margins: 6
                        text: tile.name
                        color: Theme.text
                        font.pixelSize: Theme.fontSmall + 1
                        elide: Text.ElideMiddle
                    }
                    Text {
                        anchors.left: parent.left
                        anchors.right: parent.right
                        anchors.bottom: parent.bottom
                        anchors.margins: 6
                        anchors.bottomMargin: 4
                        text: tile.hitText !== "" ? "«" + tile.hitText + "» · " + Format.duration(tile.hitTime) : tile.tags.join(" · ")
                        color: tile.hitText !== "" ? Theme.accent : Theme.textMuted
                        font.pixelSize: Theme.fontSmall
                        elide: Text.ElideRight
                        visible: text !== ""
                    }

                    HoverHandler { id: hover }
                    ToolTip.visible: hover.hovered && !dragArea.drag.active
                    ToolTip.delay: 800
                    ToolTip.text: tile.path

                    MouseArea {
                        id: dragArea
                        anchors.fill: parent
                        acceptedButtons: Qt.LeftButton | Qt.RightButton
                        drag.target: dragProxy
                        onPressed: (mouse) => {
                            grid.currentIndex = tile.index
                            if (mouse.modifiers & Qt.ControlModifier)
                                bin.picked = tile.isPicked ? bin.picked.filter(id => id !== tile.mediaId) : bin.picked.concat([tile.mediaId])
                            else if (!tile.isPicked || mouse.button === Qt.LeftButton)
                                bin.picked = [tile.mediaId]
                        }
                        onClicked: (mouse) => {
                            if (mouse.button === Qt.RightButton)
                                contextMenu.popup()
                        }
                        onDoubleClicked: bin.previewRequested(tile.mediaId)
                    }
                    Item { id: dragProxy }

                    Menu {
                        id: contextMenu
                        MenuItem {
                            text: qsTr("Buscar el archivo que falta…")
                            visible: tile.missing
                            height: visible ? implicitHeight : 0
                            onTriggered: bin.missingRequested()
                        }
                        MenuItem { text: qsTr("Vista previa"); onTriggered: bin.previewRequested(tile.mediaId) }
                        MenuItem { text: qsTr("Añadir a la línea de tiempo"); onTriggered: bin.project.appendToTimeline(tile.mediaId) }
                        MenuItem {
                            text: bin.picked.length >= 2 && tile.isPicked ? qsTr("Añadir etiquetas a los %1 elegidos…").arg(bin.picked.length)
                                                                           : qsTr("Etiquetas…")
                            onTriggered: {
                                tagsDialog.ids = bin.picked.length >= 2 && tile.isPicked ? bin.picked : [tile.mediaId]
                                tagsDialog.adding = tagsDialog.ids.length > 1
                                tagsDialog.open()
                            }
                        }
                        MenuSeparator {}
                        MenuItem {
                            text: bin.picked.length >= 2 ? qsTr("Crear multicámara con los %1 elegidos (sincronizar por el audio)").arg(bin.picked.length)
                                                         : qsTr("Crear multicámara (elige varios con Ctrl+clic)")
                            enabled: bin.picked.length >= 2
                            onTriggered: bin.project.createMulticam(bin.picked, true)
                        }
                        MenuItem {
                            text: qsTr("Crear multicámara alineada al inicio")
                            enabled: bin.picked.length >= 2
                            onTriggered: bin.project.createMulticam(bin.picked, false)
                        }
                        MenuSeparator {}
                        MenuItem {
                            text: qsTr("Crear proxy")
                            visible: tile.hasVideo && tile.proxy === ""
                            height: visible ? implicitHeight : 0
                            onTriggered: bin.project.createProxy(tile.mediaId)
                        }
                        MenuItem {
                            text: qsTr("Borrar proxy")
                            visible: tile.proxy === "ready"
                            height: visible ? implicitHeight : 0
                            onTriggered: bin.project.removeProxy(tile.mediaId)
                        }
                        MenuSeparator {}
                        MenuItem {
                            text: tile.usage > 0 ? qsTr("Quitar del proyecto (y sus clips)") : qsTr("Quitar del proyecto")
                            onTriggered: bin.project.removeMedia(tile.mediaId)
                        }
                    }
                }
            }

            // Estado vacío.
            Column {
                anchors.centerIn: parent
                spacing: 10
                visible: grid.count === 0
                width: parent.width - 32
                IconImage {
                    anchors.horizontalCenter: parent.horizontalCenter
                    source: "qrc:/qt/qml/MovixStudio/icons/import.svg"
                    sourceSize: Qt.size(40, 40)
                    color: Theme.textMuted
                }
                Text {
                    width: parent.width
                    horizontalAlignment: Text.AlignHCenter
                    wrapMode: Text.WordWrap
                    text: bin.project.mediaFilter !== "" ? qsTr("Ningún medio coincide con la búsqueda.")
                                                          : qsTr("Importa videos, audio o imágenes, o arrástralos aquí desde el explorador.")
                    color: Theme.textMuted
                    font.pixelSize: Theme.fontSmall + 1
                }
                Button {
                    anchors.horizontalCenter: parent.horizontalCenter
                    text: qsTr("Importar medios…")
                    visible: bin.project.mediaFilter === ""
                    focusPolicy: Qt.NoFocus
                    onClicked: bin.importRequested()
                }
            }
        }
    }
}
