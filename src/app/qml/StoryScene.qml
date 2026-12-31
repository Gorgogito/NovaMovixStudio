import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import MovixStudio

// Una escena del guion en la revisión: lo que se dice y lo que se ve.
Rectangle {
    id: card

    required property int index
    required property var modelData
    required property StoryController story
    required property var media  // [{id, name, path}], con «Solo texto» la primera
    required property int count
    property bool canDraw: false // Stable Diffusion está listo
    signal drawRequested()
    readonly property bool hasPicture: modelData.picture !== ""
    readonly property var options: hasPicture ? media.slice(0, 1).concat([{ id: -1, name: qsTr("Imagen creada"), path: modelData.picture }], media.slice(1)) : media
    property int chosen: Math.max(0, options.findIndex(m => m.id === modelData.media))
    readonly property var facts: story.written ? story.claims(narration.text) : []

    implicitHeight: content.implicitHeight + 16
    color: Theme.surface
    border.color: narration.text.trim() === "" ? Theme.danger : Theme.border
    radius: Theme.radius

    RowLayout {
        id: content
        anchors { left: parent.left; right: parent.right; top: parent.top; margins: 8 }
        spacing: 10

        ColumnLayout {
            Layout.alignment: Qt.AlignTop
            spacing: 4
            Label { text: card.index + 1; font.bold: true; color: Theme.textMuted; Layout.alignment: Qt.AlignHCenter }
            Rectangle {
                Layout.preferredWidth: 112
                Layout.preferredHeight: 64
                color: Theme.viewer
                radius: 3
                clip: true
                Image {
                    anchors.fill: parent
                    visible: card.chosen > 0
                    fillMode: Image.PreserveAspectCrop
                    asynchronous: true
                    sourceSize.height: 64
                    source: card.chosen > 0 ? "image://thumbs/0/" + encodeURIComponent(card.options[card.chosen].path) : ""
                }
                Label {
                    anchors { fill: parent; margins: 4 }
                    visible: card.chosen === 0
                    text: heading.text
                    font.pixelSize: Theme.fontSmall
                    wrapMode: Text.WordWrap
                    elide: Text.ElideRight
                    horizontalAlignment: Text.AlignHCenter
                    verticalAlignment: Text.AlignVCenter
                }
            }
        }

        ColumnLayout {
            Layout.fillWidth: true
            spacing: 6
            TextArea {
                id: narration
                Layout.fillWidth: true
                wrapMode: TextArea.Wrap
                textFormat: TextEdit.PlainText
                text: card.modelData.narration
                placeholderText: qsTr("Lo que dice la voz en esta escena")
                Accessible.name: qsTr("Narración de la escena %1").arg(card.index + 1)
                background: Rectangle { color: Theme.background; border.color: narration.activeFocus ? Theme.accent : Theme.border; radius: 3 }
                onTextChanged: if (activeFocus) card.story.setNarration(card.index, text)
            }
            Label {
                Layout.fillWidth: true
                visible: card.facts.length > 0
                wrapMode: Text.WordWrap
                textFormat: Text.PlainText
                color: Theme.clipSelected
                font.pixelSize: Theme.fontSmall + 1
                text: qsTr("Comprueba: %1").arg(card.facts.join(" · "))
            }
            RowLayout {
                Layout.fillWidth: true
                spacing: 8
                ComboBox {
                    Layout.preferredWidth: 220
                    model: card.options
                    textRole: "name"
                    currentIndex: card.chosen
                    onModelChanged: currentIndex = Qt.binding(() => card.chosen) // al rellenarse la lista vuelve a la primera
                    Accessible.name: qsTr("Qué se ve en la escena %1").arg(card.index + 1)
                    onActivated: i => { card.chosen = i; card.story.setMedia(card.index, card.options[i].id) }
                }
                TextField {
                    id: heading
                    Layout.fillWidth: true
                    visible: card.chosen === 0
                    text: card.modelData.heading
                    maximumLength: 90
                    placeholderText: qsTr("Texto en pantalla")
                    Accessible.name: qsTr("Texto en pantalla de la escena %1").arg(card.index + 1)
                    onTextEdited: card.story.setHeading(card.index, text)
                }
                Item { Layout.fillWidth: true; visible: card.chosen !== 0 }
            }
            RowLayout {
                Layout.fillWidth: true
                spacing: 8
                Label { text: qsTr("Debería verse:"); color: Theme.textMuted; font.pixelSize: Theme.fontSmall + 1 }
                TextField {
                    Layout.fillWidth: true
                    text: card.modelData.visual
                    font.pixelSize: Theme.fontSmall + 1
                    placeholderText: qsTr("Para buscar entre tus medios o crear la imagen")
                    Accessible.name: qsTr("Qué debería verse en la escena %1").arg(card.index + 1)
                    onTextEdited: card.story.setVisual(card.index, text)
                }
                Button {
                    visible: card.canDraw
                    text: card.hasPicture ? qsTr("Crear otra") : qsTr("Crear imagen")
                    font.pixelSize: Theme.fontSmall + 1
                    ToolTip.visible: hovered
                    ToolTip.delay: 600
                    ToolTip.text: qsTr("Crea la imagen de esta escena con Stable Diffusion, con el estilo elegido abajo")
                    onClicked: card.drawRequested()
                }
            }
        }

        ColumnLayout {
            Layout.alignment: Qt.AlignTop
            spacing: 0
            component Tool: ToolButton {
                property string tip
                implicitWidth: 30
                implicitHeight: 28
                Accessible.name: tip
                ToolTip.visible: hovered
                ToolTip.delay: 600
                ToolTip.text: tip
            }
            Tool { text: "↑"; tip: qsTr("Subir la escena"); enabled: card.index > 0; onClicked: card.story.moveScene(card.index, card.index - 1) }
            Tool { text: "↓"; tip: qsTr("Bajar la escena"); enabled: card.index < card.count - 1; onClicked: card.story.moveScene(card.index, card.index + 1) }
            Tool { text: "+"; tip: qsTr("Añadir una escena debajo"); onClicked: card.story.addScene(card.index + 1) }
            Tool { text: "×"; tip: qsTr("Quitar la escena"); onClicked: card.story.removeScene(card.index) }
        }
    }
}
