import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs
import QtQuick.Layouts
import MovixStudio

// Propiedades de una forma o de un sticker (pestaña «Clip»).
ColumnLayout {
    id: panel

    required property ProjectController project
    property var info: ({})
    property bool editingPoints: false // arrastrando los puntos del trazado en el visor
    signal editPointsToggled(bool on)

    readonly property var shape: info.shape ?? ({})
    readonly property var sticker: info.sticker ?? ({})
    // Tipos, en el orden de core::ShapeKind.
    readonly property int kind: shape.kind ?? 0
    readonly property bool isRectangle: kind === 0
    readonly property bool isRadial: kind === 2 || kind === 3 // polígono o estrella
    readonly property bool isLine: kind === 4
    readonly property bool isPath: kind === 8
    readonly property bool open: isLine || (isPath && shape.closed === false)

    spacing: 6

    function set(key, value) {
        const s = {}
        s[key] = value
        panel.project.setShapeStyle(panel.info.clipId, s)
    }
    function setSticker(key, value) {
        const s = {}
        s[key] = value
        panel.project.setStickerStyle(panel.info.clipId, s)
    }
    function pick(key, current) {
        colors.key = key
        colors.selectedColor = current || "#ff7c6cff"
        colors.open()
    }

    component Label: Text {
        color: Theme.textMuted
        font.pixelSize: Theme.fontSmall + 1
    }
    component Swatch: Rectangle {
        property string key
        property string value
        width: 44
        height: 22
        radius: 4
        color: value || "transparent"
        border.color: Theme.border
        MouseArea { anchors.fill: parent; onClicked: panel.pick(parent.key, parent.value) }
    }
    component Setting: SliderRow {
        property string key
        onMoved: (v) => panel.set(key, v)
        onReleased: panel.project.endInteraction()
    }

    ColorDialog {
        id: colors
        property string key
        options: ColorDialog.ShowAlphaChannel
        onAccepted: {
            const text = selectedColor.toString()
            panel.set(key, text.length === 7 ? "#ff" + text.substring(1) : text)
            panel.project.endInteraction()
        }
    }

    // ---- Forma ----
    ColumnLayout {
        Layout.fillWidth: true
        visible: panel.info.isShape === true
        spacing: 6

        ComboBox {
            Layout.fillWidth: true
            focusPolicy: Qt.NoFocus
            model: [qsTr("Rectángulo"), qsTr("Elipse"), qsTr("Polígono"), qsTr("Estrella"), qsTr("Línea"), qsTr("Flecha"),
                    qsTr("Bocadillo"), qsTr("Corazón"), qsTr("Trazado")]
            currentIndex: panel.kind
            onActivated: (i) => {
                panel.set("kind", i)
                panel.project.endInteraction()
            }
        }
        Button {
            Layout.fillWidth: true
            visible: panel.isPath
            checkable: true
            checked: panel.editingPoints
            highlighted: panel.editingPoints
            focusPolicy: Qt.NoFocus
            text: qsTr("Editar puntos en el visor")
            onToggled: panel.editPointsToggled(checked)
        }
        Label {
            Layout.fillWidth: true
            visible: panel.isPath && panel.editingPoints
            wrapMode: Text.WordWrap
            text: qsTr("Arrastra los puntos y sus tiradores. Doble clic: en un punto, lo suaviza o lo deja en esquina; fuera, añade uno. Clic derecho en un punto: lo quita.")
        }
        CheckBox {
            visible: panel.isPath
            text: qsTr("Contorno cerrado")
            checked: panel.shape.closed ?? true
            focusPolicy: Qt.NoFocus
            onToggled: {
                panel.set("closed", checked)
                panel.project.endInteraction()
            }
        }
        Setting { key: "width"; label: qsTr("Ancho"); from: 0.02; to: 2; defaultValue: 0.5; value: panel.shape.width ?? 0.5; suffix: "%" }
        Setting { visible: !panel.isLine; key: "height"; label: qsTr("Alto"); from: 0.02; to: 1.2; defaultValue: 0.3; value: panel.shape.height ?? 0.3; suffix: "%" }
        Setting { visible: panel.isRadial; key: "sides"; label: panel.kind === 3 ? qsTr("Puntas") : qsTr("Lados"); from: 3; to: 24; defaultValue: 5; displayScale: 1; value: panel.shape.sides ?? 5 }
        Setting {
            visible: panel.kind === 3 || panel.kind === 5 || panel.kind === 6
            key: "inner"
            label: panel.kind === 3 ? qsTr("Radio interior") : panel.kind === 5 ? qsTr("Largo de la punta") : qsTr("Alto del pico")
            from: 0.05; to: 0.95; defaultValue: 0.5; value: panel.shape.inner ?? 0.5; suffix: "%"
        }
        Setting {
            visible: panel.isRectangle || panel.isRadial || panel.kind === 5 || panel.kind === 6
            key: "radius"; label: qsTr("Redondeo"); from: 0; to: 1; defaultValue: 0; value: panel.shape.radius ?? 0; suffix: "%"
        }

        RowLayout {
            Layout.fillWidth: true
            visible: !panel.open
            CheckBox {
                text: qsTr("Relleno")
                checked: (panel.shape.fill ?? "") !== ""
                focusPolicy: Qt.NoFocus
                onToggled: {
                    panel.set("fill", checked ? "#ff7c6cff" : "")
                    panel.project.endInteraction()
                }
            }
            Item { Layout.fillWidth: true }
            Swatch { visible: (panel.shape.fill ?? "") !== ""; key: "fill"; value: panel.shape.fill ?? "" }
        }
        RowLayout {
            Layout.fillWidth: true
            visible: !panel.open && (panel.shape.fill ?? "") !== ""
            CheckBox {
                text: qsTr("Degradado")
                checked: (panel.shape.fill2 ?? "") !== ""
                focusPolicy: Qt.NoFocus
                onToggled: {
                    panel.set("fill2", checked ? "#ffff4f7b" : "")
                    panel.project.endInteraction()
                }
            }
            Item { Layout.fillWidth: true }
            Swatch { visible: (panel.shape.fill2 ?? "") !== ""; key: "fill2"; value: panel.shape.fill2 ?? "" }
        }
        Setting {
            visible: !panel.open && (panel.shape.fill2 ?? "") !== ""
            key: "gradientAngle"; label: qsTr("Dirección del degradado"); from: 0; to: 360; defaultValue: 90; displayScale: 1; suffix: "°"
            value: panel.shape.gradientAngle ?? 90
        }

        RowLayout {
            Layout.fillWidth: true
            spacing: 6
            Setting { key: "strokeWidth"; label: qsTr("Grosor del contorno"); from: 0; to: 0.08; defaultValue: 0; displayScale: 1000; value: panel.shape.strokeWidth ?? 0 }
            Swatch { Layout.alignment: Qt.AlignBottom; width: 22; key: "stroke"; value: panel.shape.stroke ?? "" }
        }
        Setting {
            visible: (panel.shape.strokeWidth ?? 0) > 0
            key: "dash"; label: qsTr("Guiones (0 = continuo)"); from: 0; to: 12; defaultValue: 0; displayScale: 1; decimals: 1
            value: panel.shape.dash ?? 0
        }
        Setting { key: "drawSeconds"; label: qsTr("Dibujar el trazo al empezar"); from: 0; to: 5; defaultValue: 0; displayScale: 1; decimals: 1; suffix: "s"; value: panel.shape.drawSeconds ?? 0 }
        RowLayout {
            Layout.fillWidth: true
            spacing: 6
            Setting { key: "glow"; label: qsTr("Brillo"); from: 0; to: 0.5; defaultValue: 0; displayScale: 200; suffix: "%"; value: panel.shape.glow ?? 0 }
            Swatch { Layout.alignment: Qt.AlignBottom; width: 22; key: "glowColor"; value: panel.shape.glowColor ?? "" }
        }
        CheckBox {
            text: qsTr("Sombra")
            checked: panel.shape.shadow ?? false
            focusPolicy: Qt.NoFocus
            onToggled: {
                panel.set("shadow", checked)
                panel.project.endInteraction()
            }
        }
    }

    // ---- Sticker ----
    ColumnLayout {
        Layout.fillWidth: true
        visible: panel.info.isSticker === true
        spacing: 6

        SliderRow {
            label: qsTr("Tamaño")
            from: 0.02; to: 1.5; defaultValue: 0.35; suffix: "%"
            value: panel.sticker.size ?? 0.35
            onMoved: (v) => panel.setSticker("size", v)
            onReleased: panel.project.endInteraction()
        }
        SliderRow {
            label: qsTr("Velocidad de la animación")
            from: 0.1; to: 4; defaultValue: 1; displayScale: 1; decimals: 2; suffix: "×"
            value: panel.sticker.speed ?? 1
            onMoved: (v) => panel.setSticker("speed", v)
            onReleased: panel.project.endInteraction()
        }
        CheckBox {
            text: qsTr("Repetir la animación")
            checked: panel.sticker.loop ?? true
            focusPolicy: Qt.NoFocus
            onToggled: {
                panel.setSticker("loop", checked)
                panel.project.endInteraction()
            }
        }
    }
}
