import QtQuick
import QtQuick.Controls
import MovixStudio

// Tarjeta de la biblioteca: miniatura (animada al pasar el ratón), nombre y estrella de favorito.
// Se arrastra a la línea de tiempo o se activa con doble clic.
Rectangle {
    id: card

    property string label
    property string preview          // identificador de image://library ("" = sin miniatura)
    property string glyph: "✦"
    property string mimeKey
    property string mimeValue
    property bool favoritable: false
    property bool favorite: false
    property bool removable: false   // elemento del usuario: clic derecho para eliminarlo
    property string removeText: qsTr("Eliminar plantilla")
    property string removeHint: qsTr("%1 (plantilla propia: clic derecho para eliminarla)")
    property bool selected: false    // es la elegida (borde resaltado)
    property bool singleClick: false // se activa con un clic en vez de dos
    signal activated()
    signal removeRequested()
    signal favoriteToggled()

    readonly property int frames: 20 // las de app::kPreviewFrames
    property int frame: 0
    property bool previewing: hover.hovered // se anima

    implicitHeight: Math.round((width - 8) * 9 / 16) + 28
    radius: Theme.radius
    color: hover.hovered ? Theme.surfaceHover : Theme.surfaceRaised
    border.width: selected ? 2 : 0
    border.color: Theme.accentHover

    Drag.active: dragArea.drag.active
    Drag.dragType: Drag.Automatic
    Drag.supportedActions: Qt.CopyAction
    Drag.mimeData: {
        const m = {}
        m[card.mimeKey] = card.mimeValue
        return m
    }

    Item {
        id: thumb
        x: 4
        y: 4
        width: card.width - 8
        height: Math.round(width * 9 / 16)
        clip: true

        Text {
            anchors.centerIn: parent
            visible: still.status !== Image.Ready
            text: card.glyph
            color: Theme.accentHover
            font.pixelSize: 22
            font.bold: true
        }
        Image {
            id: still
            anchors.fill: parent
            asynchronous: true
            source: card.preview !== "" ? "image://library/" + card.preview + "/still" : ""
        }
        // La tira de fotogramas, que se desplaza dentro del recuadro.
        Image {
            id: strip
            visible: card.previewing && status === Image.Ready
            x: -card.frame * thumb.width
            width: thumb.width * card.frames
            height: thumb.height
            asynchronous: true
            source: card.previewing && card.preview !== "" ? "image://library/" + card.preview + "/strip" : ""
        }
        Timer {
            interval: 90
            repeat: true
            running: strip.visible
            onTriggered: card.frame = (card.frame + 1) % card.frames
        }
    }
    Text {
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.bottom: parent.bottom
        anchors.bottomMargin: 6
        width: Math.min(implicitWidth, card.width - 8)
        elide: Text.ElideRight
        text: card.label
        color: Theme.text
        font.pixelSize: Theme.fontSmall + 1
    }
    HoverHandler {
        id: hover
        onHoveredChanged: if (!hovered) card.frame = 0
    }
    ToolTip.visible: hover.hovered && !star.hovered
    ToolTip.delay: 900
    ToolTip.text: card.removable ? card.removeHint.arg(card.label) : card.label

    MouseArea {
        id: dragArea
        anchors.fill: parent
        drag.target: card.mimeKey !== "" ? proxy : null
        acceptedButtons: Qt.LeftButton | Qt.RightButton
        onClicked: (mouse) => {
            if (mouse.button === Qt.RightButton) {
                if (card.removable || card.favoritable) cardMenu.popup()
            } else if (card.singleClick) {
                card.activated()
            }
        }
        onDoubleClicked: (mouse) => { if (mouse.button === Qt.LeftButton && !card.singleClick) card.activated() }
    }
    Item { id: proxy }

    AbstractButton {
        id: star
        visible: card.favoritable && (card.favorite || hover.hovered)
        anchors.top: parent.top
        anchors.right: parent.right
        anchors.margins: 6
        width: 22
        height: 22
        focusPolicy: Qt.NoFocus
        onClicked: card.favoriteToggled()
        background: Rectangle { radius: 11; color: "#B0101420" }
        contentItem: Text {
            text: card.favorite ? "★" : "☆"
            color: card.favorite ? Theme.clipSelected : Theme.text
            font.pixelSize: 14
            horizontalAlignment: Text.AlignHCenter
            verticalAlignment: Text.AlignVCenter
        }
    }
    Menu {
        id: cardMenu
        MenuItem {
            visible: card.favoritable
            height: visible ? implicitHeight : 0
            text: card.favorite ? qsTr("Quitar de favoritas") : qsTr("Añadir a favoritas")
            onTriggered: card.favoriteToggled()
        }
        MenuItem {
            visible: card.removable
            height: visible ? implicitHeight : 0
            text: card.removeText
            onTriggered: card.removeRequested()
        }
    }
}
