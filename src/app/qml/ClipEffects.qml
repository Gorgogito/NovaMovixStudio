import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs
import QtQuick.Layouts
import MovixStudio

// Efectos propios del clip: elegir uno del catálogo (por categoría o buscando), activarlo,
// reordenarlo, quitarlo y ajustar sus parámetros en el cabezal, con keyframes.
ColumnLayout {
    id: root

    required property ProjectController project
    required property var info
    readonly property var clipId: info.clipId
    readonly property var catalog: project.effectCatalog
    property var effects: []

    // Los repetidores dependen solo del número de efectos y de parámetros: al cambiar un valor no se
    // rehacen los controles (eso cortaría el arrastre de un deslizador).
    function refresh() {
        // info.clipId y no clipId: al llegar onInfoChanged, el enlace de clipId puede no haberse
        // recalculado todavía.
        effects = info.clipId !== undefined ? project.clipEffects(info.clipId) : []
    }
    onInfoChanged: refresh()
    Component.onCompleted: refresh()
    Connections {
        target: root.project
        function onHistoryChanged() { root.refresh() }
    }
    Connections {
        target: root.project.player
        function onPositionChanged() { if (root.effects.length > 0) root.refresh() }
    }

    // Sin tildes ni mayúsculas, para buscar.
    function plain(text) {
        return text.toLowerCase().normalize("NFD").replace(/[̀-ͯ]/g, "")
    }

    spacing: 6
    Layout.fillWidth: true

    Text {
        Layout.topMargin: 6
        text: qsTr("Efectos")
        color: Theme.accentHover
        font.pixelSize: Theme.fontSmall
        font.bold: true
        font.letterSpacing: 0.8
        font.capitalization: Font.AllUppercase
    }
    Button {
        Layout.fillWidth: true
        text: qsTr("Añadir efecto…")
        focusPolicy: Qt.NoFocus
        onClicked: picker.open()

        Popup {
            id: picker
            readonly property var found: {
                const q = root.plain(search.text.trim())
                return root.catalog.filter(e => q === "" || root.plain(e.name + " " + e.category).indexOf(q) >= 0)
            }
            y: parent.height + 2
            width: parent.width
            height: 380
            padding: 8
            onOpened: {
                search.text = ""
                search.forceActiveFocus()
            }
            background: Rectangle { color: Theme.surfaceRaised; border.color: Theme.border; radius: Theme.radius }

            ColumnLayout {
                anchors.fill: parent
                spacing: 6
                TextField {
                    id: search
                    Layout.fillWidth: true
                    placeholderText: qsTr("Buscar efecto")
                }
                ListView {
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    clip: true
                    model: picker.found
                    ScrollBar.vertical: ScrollBar {}
                    delegate: ItemDelegate {
                        required property var modelData
                        required property int index
                        readonly property bool firstOfCategory: index === 0 || picker.found[index - 1].category !== modelData.category
                        width: ListView.view.width
                        focusPolicy: Qt.NoFocus
                        contentItem: ColumnLayout {
                            spacing: 2
                            Text {
                                visible: firstOfCategory
                                text: modelData.category
                                color: Theme.textMuted
                                font.pixelSize: Theme.fontSmall
                                font.capitalization: Font.AllUppercase
                            }
                            Text {
                                text: modelData.name
                                color: Theme.text
                                font.pixelSize: Theme.fontSmall + 1
                                leftPadding: 8
                            }
                        }
                        onClicked: {
                            root.project.addClipEffect(root.clipId, modelData.id)
                            picker.close()
                        }
                    }
                }
            }
        }
    }

    ColorDialog {
        id: colorDialog
        property int fxIndex: 0
        property string key
        onAccepted: {
            root.project.setClipEffectParam(root.clipId, fxIndex, key, selectedColor.toString())
            root.project.endInteraction()
        }
    }

    Repeater {
        model: root.effects.length
        delegate: Rectangle {
            id: card
            required property int index
            readonly property var fx: root.effects[index] ?? ({ params: [] })
            Layout.fillWidth: true
            implicitHeight: body.implicitHeight + 16
            radius: Theme.radius
            color: Theme.surfaceRaised
            opacity: fx.enabled === false ? 0.6 : 1.0

            ColumnLayout {
                id: body
                anchors.fill: parent
                anchors.margins: 8
                spacing: 4

                RowLayout {
                    Layout.fillWidth: true
                    spacing: 2
                    Switch {
                        focusPolicy: Qt.NoFocus
                        checked: card.fx.enabled === true
                        onToggled: root.project.setClipEffectEnabled(root.clipId, card.index, checked)
                    }
                    Text {
                        Layout.fillWidth: true
                        text: (card.fx.name ?? "") + (card.fx.known === false ? qsTr(" (de una versión más nueva)") : "")
                        color: card.fx.known === false ? Theme.danger : Theme.text
                        font.pixelSize: Theme.fontSmall + 1
                        font.bold: true
                        elide: Text.ElideRight
                    }
                    ToolButton {
                        text: "↑"
                        focusPolicy: Qt.NoFocus
                        enabled: card.index > 0
                        onClicked: root.project.moveClipEffect(root.clipId, card.index, card.index - 1)
                    }
                    ToolButton {
                        text: "↓"
                        focusPolicy: Qt.NoFocus
                        enabled: card.index < root.effects.length - 1
                        onClicked: root.project.moveClipEffect(root.clipId, card.index, card.index + 1)
                    }
                    ToolButton {
                        text: "↺"
                        focusPolicy: Qt.NoFocus
                        ToolTip.visible: hovered
                        ToolTip.text: qsTr("Restablecer el efecto")
                        onClicked: root.project.resetClipEffect(root.clipId, card.index)
                    }
                    ToolButton {
                        text: "✕"
                        focusPolicy: Qt.NoFocus
                        ToolTip.visible: hovered
                        ToolTip.text: qsTr("Quitar el efecto")
                        onClicked: root.project.removeClipEffect(root.clipId, card.index)
                    }
                }

                Repeater {
                    model: card.fx.params.length
                    delegate: ColumnLayout {
                        id: param
                        required property int index
                        readonly property var p: card.fx.params[index] ?? ({})
                        Layout.fillWidth: true
                        spacing: 0

                        function set(value) {
                            root.project.setClipEffectParam(root.clipId, card.index, param.p.key, value)
                        }

                        // Nombre y keyframes en el cabezal (anterior, alternar, siguiente).
                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 2
                            visible: param.p.kind !== "color"
                            Text {
                                Layout.fillWidth: true
                                text: param.p.name ?? ""
                                color: param.p.animated ? Theme.text : Theme.textMuted
                                font.pixelSize: Theme.fontSmall + 1
                                elide: Text.ElideRight
                            }
                            Switch {
                                visible: param.p.kind === "toggle"
                                focusPolicy: Qt.NoFocus
                                checked: param.p.value === 1
                                onToggled: {
                                    param.set(checked ? 1 : 0)
                                    root.project.endInteraction()
                                }
                            }
                            Text {
                                visible: param.p.kind === "number"
                                text: param.p.kind === "number" ? Number(param.p.value).toFixed(param.p.decimals).replace(".", Qt.locale().decimalPoint) : ""
                                color: Theme.text
                                font.pixelSize: Theme.fontSmall + 1
                            }
                            IconButton {
                                size: 22
                                text: "‹"
                                display: AbstractButton.TextOnly
                                enabled: param.p.hasPrev === true
                                tip: qsTr("Keyframe anterior")
                                onClicked: root.project.jumpToKeyframe(root.clipId, false)
                            }
                            KeyframeButton {
                                keyHere: param.p.keyHere === true
                                animated: param.p.animated === true
                                interp: param.p.interp || "linear"
                                onKeyToggled: root.project.toggleClipEffectKeyframe(root.clipId, card.index, param.p.key)
                                onInterpolationChosen: (mode) => root.project.setClipEffectKeyInterpolation(root.clipId, card.index, param.p.key, mode)
                                onCurveRequested: root.project.requestKeyCurve({ kind: "effect", clipId: root.clipId, index: card.index,
                                                                                 key: param.p.key, interp: interp })
                            }
                            IconButton {
                                size: 22
                                text: "›"
                                display: AbstractButton.TextOnly
                                enabled: param.p.hasNext === true
                                tip: qsTr("Keyframe siguiente")
                                onClicked: root.project.jumpToKeyframe(root.clipId, true)
                            }
                        }
                        MxSlider {
                            visible: param.p.kind === "number"
                            Layout.fillWidth: true
                            Layout.preferredHeight: 22
                            from: param.p.min ?? 0
                            to: param.p.max ?? 1
                            value: param.p.kind === "number" ? param.p.value : 0
                            stepSize: param.p.decimals === 0 ? 1 : 0
                            onMoved: param.set(value)
                            onPressedChanged: if (!pressed) root.project.endInteraction()
                            TapHandler {
                                acceptedButtons: Qt.LeftButton
                                onDoubleTapped: {
                                    param.set(param.p.defaultValue)
                                    root.project.endInteraction()
                                }
                            }
                        }
                        RowLayout {
                            visible: param.p.kind === "color"
                            Layout.fillWidth: true
                            Text {
                                Layout.fillWidth: true
                                text: param.p.name ?? ""
                                color: Theme.textMuted
                                font.pixelSize: Theme.fontSmall + 1
                                elide: Text.ElideRight
                            }
                            Rectangle {
                                implicitWidth: 44
                                implicitHeight: 20
                                radius: 4
                                color: param.p.kind === "color" ? param.p.value : "transparent"
                                border.color: Theme.border
                                TapHandler {
                                    onTapped: {
                                        colorDialog.fxIndex = card.index
                                        colorDialog.key = param.p.key
                                        colorDialog.selectedColor = param.p.value
                                        colorDialog.open()
                                    }
                                }
                            }
                        }
                    }
                }
            }
        }
    }
}
