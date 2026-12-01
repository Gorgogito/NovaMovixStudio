import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import MovixStudio

// Pestaña Animación del inspector: la animación de entrada, la de salida y la combinada del clip,
// con su catálogo de miniaturas y su duración.
ColumnLayout {
    id: panel

    required property ProjectController project
    required property var info
    property bool multi: false    // varios clips seleccionados: se cambian todos
    property int slot: 0          // 0 entrada, 1 salida, 2 combinada
    property real listHeight: 360 // alto de la cuadrícula
    signal slotPicked(int slot)

    property var slots: []
    readonly property var current: slots[slot] ?? ({})
    readonly property var chosen: project.animationCatalog.find(a => a.id === current.type)
    // En un solo paso: lista y miniaturas cambian juntas al elegir otro hueco.
    readonly property var cards: {
        const combo = slot === 2, prefix = ["in", "out", "combo"][slot]
        return project.animationCatalog.filter(a => a.combo === combo).map(a => ({
            key: "anim:" + a.id,
            value: a.id,
            name: a.name,
            category: a.category,
            preview: "anim/" + prefix + ":" + a.id,
            glyph: "▶"
        }))
    }

    function refresh() {
        slots = multi ? project.selectionAnimations() : info.clipId !== undefined ? project.clipAnimations(info.clipId) : []
    }
    onInfoChanged: refresh()
    Component.onCompleted: refresh()

    spacing: 6

    TabBar {
        Layout.fillWidth: true
        currentIndex: panel.slot
        onCurrentIndexChanged: if (currentIndex !== panel.slot) panel.slotPicked(currentIndex)
        Repeater {
            model: [qsTr("Entrada"), qsTr("Salida"), qsTr("Combinada")]
            TabButton {
                required property string modelData
                required property int index
                text: panel.slots[index]?.type || panel.slots[index]?.any ? modelData + " •" : modelData
                focusPolicy: Qt.NoFocus
            }
        }
    }
    RowLayout {
        Layout.fillWidth: true
        Text {
            Layout.fillWidth: true
            elide: Text.ElideRight
            color: panel.current.type ? Theme.text : Theme.textMuted
            font.pixelSize: Theme.fontSmall + 1
            text: panel.current.mixed ? qsTr("Distintas en cada clip")
                  : !panel.current.type ? qsTr("Sin animación")
                  : panel.current.known ? panel.current.name
                  : qsTr("%1 (de una versión más nueva)").arg(panel.current.name)
        }
        Button {
            text: qsTr("Quitar")
            enabled: !!panel.current.type || panel.current.any === true
            focusPolicy: Qt.NoFocus
            onClicked: panel.project.setSelectionAnimation(panel.slot, "")
        }
    }
    SliderRow {
        visible: panel.current.timed === true
        label: panel.slot === 2 ? qsTr("Duración de cada ciclo") : qsTr("Duración")
        from: 0.1
        to: panel.slot === 2 ? 10
            : Math.max(0.2, Math.min(5, (panel.info.duration ?? 0) / (panel.project.frameRate || 30)))
        value: panel.current.seconds ?? 0
        defaultValue: panel.chosen?.seconds ?? 0.6
        displayScale: 1
        decimals: 1
        suffix: "s"
        onMoved: (v) => panel.project.setSelectionAnimationSeconds(panel.slot, v)
        onReleased: panel.project.endInteraction()
    }
    CatalogBrowser {
        Layout.fillWidth: true
        Layout.preferredHeight: panel.listHeight
        project: panel.project
        sideMargin: 0
        singleClick: true
        selectedValue: panel.current.type ?? ""
        hint: (panel.slot === 2 ? qsTr("Haz clic en una para aplicarla: dura todo el clip.")
                                : qsTr("Haz clic en una para aplicarla. En un corte con transición manda la transición."))
              + (panel.multi ? " " + qsTr("Se aplica a todos los clips de video seleccionados.") : "")
        items: panel.cards
        onActivated: (value) => panel.project.setSelectionAnimation(panel.slot, value)
    }
}
