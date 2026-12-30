import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs
import QtQuick.Layouts
import MovixStudio
import "Format.js" as Format

// Propiedades del clip seleccionado o, sin selección, del proyecto. Los clips de video tienen hasta
// cinco pestañas: Clip (transformación, recorte, fusión, mate, fundidos, velocidad, transición, título…),
// Color, Efectos (con croma y máscara), Animación (no en las capas de ajuste) y Audio (si suena). Sus
// apartados se pliegan (Section) y se recuerda cuáles. Un clip de audio no tiene pestañas. Con varios
// clips seleccionados hay dos: sus propiedades comunes y Animación.
Rectangle {
    id: inspector

    required property ProjectController project
    property AiController ai: null
    signal settingsRequested()

    property var info: ({})
    readonly property int selectedCount: project.selection.length
    readonly property bool hasClip: info.clipId !== undefined
    readonly property var title: info.title ?? ({})
    readonly property bool videoClip: hasClip && info.isVideoTrack === true
    property int tab: 0
    property int animationSlot: 0 // entrada, salida o combinada (pestaña Animación)
    property int multiTab: 0      // con varios clips: propiedades comunes o animación
    readonly property bool adjustment: info.isAdjustment === true
    property bool pickingKey: false
    property bool erasing: false       // el clic sobre el objeto lo borrará en lugar de recortarlo
    property bool pickingObject: false // esperando el clic sobre el objeto que se recortará (SAM 2)
    property int maskIndex: 0
    property bool editingPoints: false // los puntos de un trazado, en el visor
    readonly property bool graphic: info.isShape === true || info.isSticker === true
    // Qué edita el recuadro del visor según la pestaña.
    readonly property string overlayMode: !videoClip ? "transform"
                                          : (tab === 0 && editingPoints && info.shape?.kind === 8) ? "shape"
                                          : adjustment && !(tab === 2 && maskIndex < (info.masks ?? []).length) ? "none"
                                          : pickingKey ? "pick"
                                          : pickingObject ? "pickObject"
                                          : (tab === 2 && maskIndex < (info.masks ?? []).length) ? "mask" : "transform"
    onInfoChanged: {
        if (!videoClip) {
            pickingKey = false
            pickingObject = false
        }
        maskIndex = Math.max(0, Math.min(maskIndex, (info.masks ?? []).length - 1))
        if (info.clipId !== editedClip) {
            editedClip = info.clipId
            editingPoints = false
        }
        if ((adjustment && tab === 3) || (videoClip && tab === 4 && info.hasAudio !== true))
            tab = 0
    }
    onTabChanged: {
        pickingKey = false
        pickingObject = false
    }

    property var editedClip // el del que se editaban los puntos

    function refresh() {
        info = selectedCount === 1 ? project.clipInfo(project.selection[0]) : ({})
    }
    function setTitle(key, value) {
        const s = {}
        s[key] = value
        project.setTitleStyle(info.clipId, s)
    }

    color: Theme.surface
    Component.onCompleted: refresh()

    Connections {
        target: inspector.project
        function onSelectionChanged() { inspector.refresh() }
        function onHistoryChanged() { inspector.refresh() }
    }

    component SectionTitle: Text {
        Layout.topMargin: 14
        Layout.fillWidth: true
        color: Theme.accentHover
        font.pixelSize: Theme.fontSmall
        font.bold: true
        font.letterSpacing: 0.8
        font.capitalization: Font.AllUppercase
    }
    component SmallLabel: Text {
        color: Theme.textMuted
        font.pixelSize: Theme.fontSmall + 1
    }
    // Campo de segundos (fundidos, transiciones).
    component SecondsField: SpinBox {
        id: secs
        property real seconds: 0
        signal edited(real value)
        from: 0
        to: 6000
        stepSize: 5
        editable: true
        value: Math.round(seconds * 100)
        focusPolicy: Qt.ClickFocus
        Layout.preferredWidth: 104
        textFromValue: (v, locale) => Number(v / 100).toLocaleString(locale, "f", 2) + " s"
        valueFromText: (t, locale) => Math.round(Number.fromLocaleString(locale, t.replace(" s", "")) * 100)
        onValueModified: edited(value / 100)
    }

    ColorDialog {
        id: colorDialog
        property string key
        onAccepted: inspector.setTitle(key, selectedColor.toString().length === 7 ? "#ff" + selectedColor.toString().substring(1) : selectedColor.toString())
    }

    ScrollView {
        anchors.fill: parent
        anchors.margins: 12
        contentWidth: availableWidth
        clip: true

        ColumnLayout {
            width: parent.width
            spacing: 6

            Text {
                text: qsTr("Propiedades")
                color: Theme.text
                font.pixelSize: Theme.fontNormal + 1
                font.bold: true
            }
            TabBar {
                id: tabs
                Layout.fillWidth: true
                visible: inspector.videoClip
                currentIndex: inspector.tab
                onCurrentIndexChanged: inspector.tab = currentIndex
                // Cada pestaña mide lo que su texto y el sitio que sobra se reparte entre las que se ven
                // (el ancho sale del panel: el de la barra depende de ellas).
                readonly property var shown: [clipTab, colorTab, effectsTab, animationTab, audioTab].filter(t => t.shown)
                readonly property real spare: (inspector.width - 26 - shown.reduce((sum, t) => sum + t.implicitWidth, 0)) / shown.length
                component PropertyTab: TabButton {
                    property bool shown: true
                    property real spare: 0
                    visible: shown
                    width: shown ? implicitWidth + spare : 0
                    leftPadding: 3
                    rightPadding: 3
                    font.pixelSize: Theme.fontSmall + 1
                    focusPolicy: Qt.NoFocus
                }
                PropertyTab { id: clipTab; spare: tabs.spare; text: qsTr("Clip") }
                PropertyTab { id: colorTab; spare: tabs.spare; text: inspector.info.colorActive ? qsTr("Color") + " •" : qsTr("Color") }
                PropertyTab {
                    id: effectsTab
                    spare: tabs.spare
                    text: (inspector.info.effectCount > 0 || inspector.info.chromaKey?.enabled || (inspector.info.masks ?? []).length > 0)
                          ? qsTr("Efectos") + " •" : qsTr("Efectos")
                }
                PropertyTab {
                    id: animationTab
                    spare: tabs.spare
                    shown: !inspector.adjustment
                    text: inspector.info.animated ? qsTr("Animación") + " •" : qsTr("Animación")
                }
                PropertyTab { id: audioTab; spare: tabs.spare; shown: inspector.info.hasAudio === true; text: qsTr("Audio") }
            }

            ColorPanel {
                visible: inspector.videoClip && inspector.tab === 1
                project: inspector.project
                clipId: inspector.info.clipId
            }
            EffectsPanel {
                visible: inspector.videoClip && inspector.tab === 2
                project: inspector.project
                ai: inspector.ai
                info: inspector.info
                pickingObject: inspector.pickingObject
                erasing: inspector.erasing
                onPickObjectToggled: (on) => { inspector.erasing = false; inspector.pickingObject = on }
                onEraseToggled: (on) => { inspector.erasing = on; inspector.pickingObject = on }
                picking: inspector.pickingKey
                onPickToggled: (on) => inspector.pickingKey = on
                maskIndex: inspector.maskIndex
                onMaskSelected: (i) => inspector.maskIndex = i
            }
            Loader { // las miniaturas solo se calculan al abrir la pestaña
                Layout.fillWidth: true
                active: inspector.videoClip && inspector.tab === 3
                visible: active
                sourceComponent: AnimationPanel {
                    project: inspector.project
                    info: inspector.info
                    slot: inspector.animationSlot
                    onSlotPicked: (i) => inspector.animationSlot = i
                    listHeight: Math.max(300, inspector.height - 200)
                }
            }

            // ======== Un clip seleccionado ========
            ColumnLayout {
                Layout.fillWidth: true
                visible: inspector.hasClip && (!inspector.videoClip || inspector.tab === 0)
                spacing: 6

                SectionTitle {
                    text: inspector.info.isTitle ? qsTr("Título") : inspector.adjustment ? qsTr("Capa de ajuste")
                          : inspector.info.isShape ? qsTr("Forma") : inspector.info.isSticker ? qsTr("Sticker") : qsTr("Clip")
                }
                Text {
                    Layout.fillWidth: true
                    visible: inspector.adjustment
                    wrapMode: Text.WordWrap
                    color: Theme.textMuted
                    font.pixelSize: Theme.fontSmall
                    text: qsTr("Su color, sus efectos y sus máscaras se aplican a todo lo que hay en las pistas de debajo. La opacidad gradúa cuánto.")
                }
                InfoRow {
                    label: inspector.info.isGenerator ? qsTr("Generador") : inspector.info.isCompound ? qsTr("Secuencia") : qsTr("Medio")
                    value: inspector.info.name ?? ""
                    visible: !inspector.info.isTitle && !inspector.adjustment && !inspector.graphic
                }
                InfoRow {
                    visible: inspector.info.isSticker === true
                    label: qsTr("Nombre")
                    value: inspector.info.name ?? ""
                }
                Button {
                    visible: inspector.info.isCompound === true
                    text: inspector.info.isMulticam ? qsTr("Abrir para ajustar la sincronía") : qsTr("Abrir clip compuesto")
                    focusPolicy: Qt.NoFocus
                    onClicked: inspector.project.openCompound(inspector.info.clipId)
                }
                RowLayout {
                    Layout.fillWidth: true
                    visible: inspector.info.isMulticam === true
                    SmallLabel { text: qsTr("Ángulo"); Layout.preferredWidth: 60 }
                    ComboBox {
                        Layout.fillWidth: true
                        focusPolicy: Qt.NoFocus
                        model: inspector.info.multicam?.angles ?? []
                        currentIndex: inspector.info.multicam?.angle ?? 0
                        onActivated: (i) => inspector.project.setMulticamAngle(inspector.info.clipId, i)
                    }
                }
                RowLayout {
                    Layout.fillWidth: true
                    visible: inspector.info.isMulticam === true
                    SmallLabel { text: qsTr("Audio"); Layout.preferredWidth: 60 }
                    ComboBox {
                        Layout.fillWidth: true
                        focusPolicy: Qt.NoFocus
                        model: [qsTr("El del ángulo que se ve")].concat(inspector.info.multicam?.audioSources ?? [])
                        currentIndex: (inspector.info.multicam?.audioAngle ?? -1) + 1
                        onActivated: (i) => inspector.project.setMulticamAudio(inspector.info.clipId, i - 1)
                    }
                }
                InfoRow { label: qsTr("Pista"); value: inspector.info.track ?? "" }
                InfoRow { label: qsTr("Inicio"); value: inspector.project.timecode(inspector.info.start ?? 0) }
                InfoRow { label: qsTr("Duración"); value: inspector.project.timecode(inspector.info.duration ?? 0) }
                InfoRow { visible: inspector.info.freeze === true; label: qsTr("Imagen"); value: qsTr("Fotograma congelado") }
                RowLayout {
                    Layout.fillWidth: true
                    SmallLabel { text: qsTr("Clip activo"); Layout.fillWidth: true }
                    Switch {
                        focusPolicy: Qt.NoFocus
                        checked: inspector.info.enabled ?? true
                        onToggled: inspector.project.setClipEnabled(inspector.info.clipId, checked)
                    }
                }

                // ---- Parámetros del generador OpenFX ----
                OfxEffects {
                    kind: "generator"
                    visible: inspector.info.isGenerator === true
                    project: inspector.project
                    info: inspector.info
                }

                // ---- Caras pixeladas ----
                FacesPanel {
                    Layout.fillWidth: true
                    visible: inspector.info.faces !== undefined
                    project: inspector.project
                    ai: inspector.ai
                    info: inspector.info
                }

                // ---- Forma o sticker ----
                GraphicPanel {
                    Layout.fillWidth: true
                    visible: inspector.graphic
                    project: inspector.project
                    info: inspector.info
                    editingPoints: inspector.editingPoints
                    onEditPointsToggled: (on) => inspector.editingPoints = on
                }

                // ---- Texto del título ----
                ColumnLayout {
                    Layout.fillWidth: true
                    visible: inspector.info.isTitle === true
                    spacing: 6
                    Button {
                        text: qsTr("Guardar como plantilla…")
                        focusPolicy: Qt.NoFocus
                        onClicked: titleTemplateDialog.open()
                    }
                    NameDialog {
                        id: titleTemplateDialog
                        title: qsTr("Guardar plantilla de título")
                        label: qsTr("Nombre de la plantilla (con el mismo nombre se sustituye)")
                        initialName: (inspector.title.text ?? "").split("\n")[0]
                        onNamed: (name) => inspector.project.saveTitleTemplate(inspector.info.clipId, name)
                    }
                    TextArea {
                        Layout.fillWidth: true
                        Layout.preferredHeight: 64
                        wrapMode: TextEdit.Wrap
                        text: inspector.title.text ?? ""
                        placeholderText: qsTr("Escribe el texto del título")
                        onTextChanged: if (activeFocus && text !== inspector.title.text) inspector.setTitle("text", text)
                        onActiveFocusChanged: if (!activeFocus) inspector.project.endInteraction()
                    }
                    ComboBox {
                        Layout.fillWidth: true
                        Layout.preferredWidth: 1 // que no imponga el ancho del nombre de fuente más largo
                        model: Qt.fontFamilies()
                        currentIndex: Math.max(0, model.indexOf(inspector.title.font ?? ""))
                        onActivated: inspector.setTitle("font", currentText)
                    }
                    RowLayout {
                        SmallLabel { text: qsTr("Tamaño") }
                        MxSlider {
                            Layout.fillWidth: true
                            from: 0.02
                            to: 0.3
                            value: inspector.title.size ?? 0.09
                            onMoved: inspector.setTitle("size", value)
                            onPressedChanged: if (!pressed) inspector.project.endInteraction()
                        }
                    }
                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 4
                        Button {
                            text: qsTr("Negrita")
                            font.bold: true
                            checkable: true
                            checked: inspector.title.bold ?? false
                            focusPolicy: Qt.NoFocus
                            Layout.fillWidth: true
                            onToggled: inspector.setTitle("bold", checked)
                        }
                        Button {
                            text: qsTr("Cursiva")
                            font.italic: true
                            checkable: true
                            checked: inspector.title.italic ?? false
                            focusPolicy: Qt.NoFocus
                            Layout.fillWidth: true
                            onToggled: inspector.setTitle("italic", checked)
                        }
                    }
                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 4
                        Repeater {
                            model: [qsTr("Izquierda"), qsTr("Centro"), qsTr("Derecha")]
                            Button {
                                required property int index
                                required property string modelData
                                text: modelData
                                checkable: true
                                checked: (inspector.title.align ?? 1) === index
                                focusPolicy: Qt.NoFocus
                                Layout.fillWidth: true
                                Layout.preferredWidth: 1
                                onClicked: inspector.setTitle("align", index)
                            }
                        }
                    }
                    RowLayout {
                        SmallLabel { text: qsTr("Color"); Layout.fillWidth: true }
                        Rectangle {
                            width: 44; height: 22; radius: 4
                            color: inspector.title.color ?? "white"
                            border.color: Theme.border
                            MouseArea { anchors.fill: parent; onClicked: { colorDialog.key = "color"; colorDialog.selectedColor = parent.color; colorDialog.open() } }
                        }
                    }
                    RowLayout {
                        SmallLabel { text: qsTr("Contorno") }
                        MxSlider {
                            Layout.fillWidth: true
                            from: 0
                            to: 0.25
                            value: inspector.title.outline ?? 0
                            onMoved: inspector.setTitle("outline", value)
                            onPressedChanged: if (!pressed) inspector.project.endInteraction()
                        }
                        Rectangle {
                            width: 22; height: 22; radius: 4
                            color: inspector.title.outlineColor ?? "black"
                            border.color: Theme.border
                            MouseArea { anchors.fill: parent; onClicked: { colorDialog.key = "outlineColor"; colorDialog.selectedColor = parent.color; colorDialog.open() } }
                        }
                    }
                    // ---- Degradado, brillo, curva y separación ----
                    RowLayout {
                        Layout.fillWidth: true
                        CheckBox {
                            text: qsTr("Degradado")
                            checked: (inspector.title.color2 ?? "") !== ""
                            focusPolicy: Qt.NoFocus
                            onToggled: {
                                inspector.setTitle("color2", checked ? "#ff7c6cff" : "")
                                inspector.project.endInteraction()
                            }
                        }
                        Item { Layout.fillWidth: true }
                        SmallLabel { visible: (inspector.title.color2 ?? "") !== ""; text: qsTr("Segundo color") }
                        Rectangle {
                            visible: (inspector.title.color2 ?? "") !== ""
                            width: 44; height: 22; radius: 4
                            color: inspector.title.color2 || "transparent"
                            border.color: Theme.border
                            MouseArea { anchors.fill: parent; onClicked: { colorDialog.key = "color2"; colorDialog.selectedColor = parent.color; colorDialog.open() } }
                        }
                    }
                    SliderRow {
                        visible: (inspector.title.color2 ?? "") !== ""
                        label: qsTr("Dirección del degradado")
                        from: 0; to: 360; defaultValue: 90; displayScale: 1; suffix: "°"
                        value: inspector.title.gradientAngle ?? 90
                        onMoved: (v) => inspector.setTitle("gradientAngle", Math.round(v))
                        onReleased: inspector.project.endInteraction()
                    }
                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 6
                        SliderRow {
                            label: qsTr("Brillo")
                            from: 0; to: 1; defaultValue: 0; suffix: "%"
                            value: inspector.title.glow ?? 0
                            onMoved: (v) => inspector.setTitle("glow", v)
                            onReleased: inspector.project.endInteraction()
                        }
                        Rectangle {
                            Layout.alignment: Qt.AlignBottom
                            width: 22; height: 22; radius: 4
                            color: inspector.title.glowColor || "transparent"
                            border.color: Theme.border
                            MouseArea { anchors.fill: parent; onClicked: { colorDialog.key = "glowColor"; colorDialog.selectedColor = parent.color; colorDialog.open() } }
                        }
                    }
                    SliderRow {
                        label: qsTr("Texto en curva")
                        from: -360; to: 360; defaultValue: 0; displayScale: 1; suffix: "°"
                        value: inspector.title.curve ?? 0
                        onMoved: (v) => inspector.setTitle("curve", Math.round(v))
                        onReleased: inspector.project.endInteraction()
                    }
                    SliderRow {
                        label: qsTr("Separación de letras")
                        from: -0.05; to: 0.6; defaultValue: 0; suffix: "%"
                        value: inspector.title.spacing ?? 0
                        onMoved: (v) => inspector.setTitle("spacing", v)
                        onReleased: inspector.project.endInteraction()
                    }
                    // Subtítulos dinámicos.
                    RowLayout {
                        Layout.fillWidth: true
                        SmallLabel { text: qsTr("Resaltar palabras") }
                        ComboBox {
                            Layout.fillWidth: true
                            Layout.preferredWidth: 1
                            focusPolicy: Qt.NoFocus
                            model: [qsTr("No"), qsTr("Color"), qsTr("Recuadro"), qsTr("Karaoke"), qsTr("Aparecen"), qsTr("Agrandar")]
                            currentIndex: inspector.title.wordEffect ?? 0
                            onActivated: (i) => inspector.setTitle("wordEffect", i)
                        }
                        Rectangle {
                            visible: (inspector.title.wordEffect ?? 0) !== 0 && (inspector.title.wordEffect ?? 0) !== 4
                            width: 22; height: 22; radius: 4
                            color: inspector.title.highlightColor || "transparent"
                            border.color: Theme.border
                            MouseArea { anchors.fill: parent; onClicked: { colorDialog.key = "highlightColor"; colorDialog.selectedColor = parent.color; colorDialog.open() } }
                        }
                    }
                    Button {
                        Layout.fillWidth: true
                        text: qsTr("Aplicar esta apariencia a toda la pista")
                        focusPolicy: Qt.NoFocus
                        onClicked: inspector.project.applyTitleStyleToTrack(inspector.info.clipId)
                    }
                    // Animaciones de entrada y salida.
                    GridLayout {
                        Layout.fillWidth: true
                        columns: 2
                        columnSpacing: 8
                        rowSpacing: 4
                        readonly property var animations: [qsTr("Ninguna"), qsTr("Fundido"), qsTr("Deslizar desde abajo"), qsTr("Deslizar desde arriba"),
                                                           qsTr("Deslizar desde la derecha"), qsTr("Deslizar desde la izquierda"), qsTr("Zoom"),
                                                           qsTr("Máquina de escribir")]
                        SmallLabel { text: qsTr("Entrada") }
                        ComboBox {
                            Layout.fillWidth: true
                            focusPolicy: Qt.NoFocus
                            model: parent.animations
                            currentIndex: inspector.title.animIn ?? 0
                            onActivated: (i) => inspector.setTitle("animIn", i)
                        }
                        SmallLabel { text: qsTr("Salida") }
                        ComboBox {
                            Layout.fillWidth: true
                            focusPolicy: Qt.NoFocus
                            model: parent.animations
                            currentIndex: inspector.title.animOut ?? 0
                            onActivated: (i) => inspector.setTitle("animOut", i)
                        }
                        SmallLabel { text: qsTr("Duración") }
                        SpinBox {
                            Layout.fillWidth: true
                            focusPolicy: Qt.NoFocus
                            from: 1
                            to: 50
                            value: Math.round((inspector.title.animSeconds ?? 0.6) * 10)
                            textFromValue: (v) => (v / 10).toLocaleString(Qt.locale(), "f", 1) + " s"
                            valueFromText: (t) => Math.round(Number.fromLocaleString(Qt.locale(), t.replace(" s", "")) * 10)
                            enabled: (inspector.title.animIn ?? 0) !== 0 || (inspector.title.animOut ?? 0) !== 0
                            onValueModified: inspector.setTitle("animSeconds", value / 10)
                        }
                    }
                    RowLayout {
                        CheckBox { text: qsTr("Sombra"); checked: inspector.title.shadow ?? false; focusPolicy: Qt.NoFocus; onToggled: inspector.setTitle("shadow", checked) }
                        Item { Layout.fillWidth: true }
                        CheckBox {
                            text: qsTr("Fondo")
                            checked: (inspector.title.background ?? "") !== ""
                            focusPolicy: Qt.NoFocus
                            onToggled: inspector.setTitle("background", checked ? "#b0101420" : "")
                        }
                        Rectangle {
                            visible: (inspector.title.background ?? "") !== ""
                            width: 22; height: 22; radius: 4
                            color: inspector.title.background || "transparent"
                            border.color: Theme.border
                            MouseArea { anchors.fill: parent; onClicked: { colorDialog.key = "background"; colorDialog.selectedColor = parent.color; colorDialog.open() } }
                        }
                    }
                }

                // ---- Transformación (pistas de video) ----
                Section {
                    key: "transformacion"
                    title: inspector.adjustment ? qsTr("Mezcla") : qsTr("Transformación")
                    visible: inspector.info.isVideoTrack === true
                    PropertyRow { visible: !inspector.adjustment; project: inspector.project; clipId: inspector.info.clipId; prop: "x"; label: qsTr("Posición X"); from: -1; to: 1; displayScale: 100; suffix: "%" }
                    PropertyRow { visible: !inspector.adjustment; project: inspector.project; clipId: inspector.info.clipId; prop: "y"; label: qsTr("Posición Y"); from: -1; to: 1; displayScale: 100; suffix: "%" }
                    PropertyRow { visible: !inspector.adjustment; project: inspector.project; clipId: inspector.info.clipId; prop: "scale"; label: qsTr("Escala"); from: 0.05; to: 4; displayScale: 100; suffix: "%" }
                    PropertyRow { visible: !inspector.adjustment; project: inspector.project; clipId: inspector.info.clipId; prop: "rotation"; label: qsTr("Rotación"); from: -180; to: 180; suffix: "°" }
                    PropertyRow { project: inspector.project; clipId: inspector.info.clipId; prop: "opacity"; label: qsTr("Opacidad"); from: 0; to: 1; displayScale: 100; suffix: "%" }
                    PropertyRow { visible: !inspector.adjustment; project: inspector.project; clipId: inspector.info.clipId; prop: "anchorX"; label: qsTr("Anclaje X"); from: 0; to: 1; displayScale: 100; suffix: "%" }
                    PropertyRow { visible: !inspector.adjustment; project: inspector.project; clipId: inspector.info.clipId; prop: "anchorY"; label: qsTr("Anclaje Y"); from: 0; to: 1; displayScale: 100; suffix: "%" }
                    RowLayout {
                        Layout.fillWidth: true
                        visible: !inspector.adjustment
                        spacing: 4
                        Button {
                            text: qsTr("Voltear horizontal")
                            checkable: true
                            checked: inspector.info.flipX ?? false
                            focusPolicy: Qt.NoFocus
                            Layout.fillWidth: true
                            Layout.preferredWidth: 1
                            onClicked: inspector.project.setClipFlip(inspector.info.clipId, checked, inspector.info.flipY)
                        }
                        Button {
                            text: qsTr("Voltear vertical")
                            checkable: true
                            checked: inspector.info.flipY ?? false
                            focusPolicy: Qt.NoFocus
                            Layout.fillWidth: true
                            Layout.preferredWidth: 1
                            onClicked: inspector.project.setClipFlip(inspector.info.clipId, inspector.info.flipX, checked)
                        }
                    }
                    // ---- Desenfoque de movimiento ----
                    SliderRow {
                        visible: !inspector.adjustment
                        label: qsTr("Desenfoque de movimiento")
                        from: 0; to: 360; defaultValue: 0; displayScale: 1; suffix: "°"
                        value: inspector.info.motionBlur ?? 0
                        onMoved: (v) => inspector.project.setMotionBlur(inspector.info.clipId, Math.round(v))
                        onReleased: inspector.project.endInteraction()
                    }
                    Text {
                        Layout.fillWidth: true
                        visible: !inspector.adjustment && (inspector.info.motionBlur ?? 0) > 0
                        wrapMode: Text.WordWrap
                        color: Theme.textDisabled
                        font.pixelSize: Theme.fontSmall
                        text: qsTr("Se nota cuando el clip se mueve, gira o cambia de tamaño (con keyframes o animaciones). Cuanto mayor el ángulo, más estela; 180° es lo habitual en cine.")
                    }
                    RowLayout {
                        Layout.fillWidth: true
                        SmallLabel { text: qsTr("Fusión"); Layout.fillWidth: true }
                        ComboBox {
                            Layout.preferredWidth: 150
                            readonly property var modes: ["normal", "multiply", "screen", "overlay", "darken", "lighten", "colorDodge",
                                                          "colorBurn", "hardLight", "softLight", "difference", "exclusion", "add", "subtract"]
                            model: [qsTr("Normal"), qsTr("Multiplicar"), qsTr("Trama"), qsTr("Superponer"), qsTr("Oscurecer"),
                                    qsTr("Aclarar"), qsTr("Sobreexponer color"), qsTr("Subexponer color"), qsTr("Luz fuerte"),
                                    qsTr("Luz suave"), qsTr("Diferencia"), qsTr("Exclusión"), qsTr("Sumar"), qsTr("Restar")]
                            currentIndex: Math.max(0, modes.indexOf(inspector.info.blend ?? "normal"))
                            onActivated: (i) => inspector.project.setBlendMode(inspector.info.clipId, modes[i])
                        }
                    }

                    // ---- Mate de pista ----
                    ColumnLayout {
                        Layout.fillWidth: true
                        visible: !inspector.adjustment
                        spacing: 4
                        RowLayout {
                            Layout.fillWidth: true
                            SmallLabel { text: qsTr("Mate de pista"); Layout.fillWidth: true }
                            ComboBox {
                                Layout.preferredWidth: 150
                                focusPolicy: Qt.NoFocus
                                enabled: (inspector.info.matteTrack ?? "") !== "" || (inspector.info.trackMatte ?? 0) > 0
                                model: [qsTr("Ninguno"), qsTr("Forma (alfa)"), qsTr("Forma invertida"), qsTr("Luminancia"),
                                        qsTr("Luminancia invertida")]
                                currentIndex: inspector.info.trackMatte ?? 0
                                onActivated: (i) => inspector.project.setTrackMatte(inspector.info.clipId, i)
                            }
                        }
                        Text {
                            Layout.fillWidth: true
                            wrapMode: Text.WordWrap
                            color: Theme.textDisabled
                            font.pixelSize: Theme.fontSmall
                            text: (inspector.info.matteTrack ?? "") === ""
                                  ? qsTr("Pon en una pista de video encima de este clip lo que servirá de recorte (un título, una imagen o un video).")
                                  : (inspector.info.trackMatte ?? 0) === 0
                                    ? qsTr("Recorta este clip con lo que haya en la pista %1.").arg(inspector.info.matteTrack)
                                    : qsTr("La pista %1 recorta este clip y no se dibuja mientras tanto. Donde esté vacía cuenta como transparente.")
                                      .arg(inspector.info.matteTrack)
                        }
                    }
                }

                // ---- Recorte y fundidos ----
                Section {
                    key: "recorte"
                    title: qsTr("Recorte")
                    visible: inspector.info.isVideoTrack === true && !inspector.adjustment
                    PropertyRow { project: inspector.project; clipId: inspector.info.clipId; prop: "cropLeft"; label: qsTr("Izquierda"); from: 0; to: 0.9; displayScale: 100; suffix: "%" }
                    PropertyRow { project: inspector.project; clipId: inspector.info.clipId; prop: "cropRight"; label: qsTr("Derecha"); from: 0; to: 0.9; displayScale: 100; suffix: "%" }
                    PropertyRow { project: inspector.project; clipId: inspector.info.clipId; prop: "cropTop"; label: qsTr("Arriba"); from: 0; to: 0.9; displayScale: 100; suffix: "%" }
                    PropertyRow { project: inspector.project; clipId: inspector.info.clipId; prop: "cropBottom"; label: qsTr("Abajo"); from: 0; to: 0.9; displayScale: 100; suffix: "%" }
                }
                Section {
                    key: "fundidos"
                    title: qsTr("Fundidos")
                    visible: inspector.info.isVideoTrack === true
                    RowLayout {
                        SmallLabel { text: qsTr("Entrada"); Layout.fillWidth: true }
                        SecondsField {
                            seconds: inspector.info.fadeIn ?? 0
                            onEdited: (v) => inspector.project.setFades(inspector.info.clipId, v, inspector.info.fadeOut, false)
                        }
                    }
                    RowLayout {
                        SmallLabel { text: qsTr("Salida"); Layout.fillWidth: true }
                        SecondsField {
                            seconds: inspector.info.fadeOut ?? 0
                            onEdited: (v) => inspector.project.setFades(inspector.info.clipId, inspector.info.fadeIn, v, false)
                        }
                    }
                }

                // ---- Velocidad ----
                Section {
                    key: "velocidad"
                    title: qsTr("Velocidad")
                    visible: !inspector.info.isTitle && !inspector.info.isGenerator && !inspector.adjustment && !inspector.info.isStill
                             && !inspector.graphic
                             && !inspector.info.freeze
                    RowLayout {
                        SmallLabel { text: qsTr("Velocidad"); Layout.fillWidth: true }
                        ComboBox {
                            id: speedCombo
                            readonly property var speeds: [0.25, 0.5, 0.75, 1, 1.25, 1.5, 2, 3, 4, 8]
                            model: speeds.map(s => s + "×")
                            currentIndex: Math.max(0, speeds.indexOf(inspector.info.speed ?? 1))
                            displayText: (inspector.info.speed ?? 1).toLocaleString(Qt.locale(), "f", 2).replace(/\.?0+$/, "") + "×"
                            onActivated: (i) => inspector.project.setClipSpeed(inspector.info.clipId, speeds[i])
                        }
                    }
                    // Velocidad variable: keyframes de velocidad (rampas); la fija de arriba las quita.
                    PropertyRow {
                        visible: inspector.info.canRamp === true
                        project: inspector.project
                        clipId: inspector.info.clipId
                        prop: "speed"
                        label: qsTr("Velocidad variable")
                        from: 0.1
                        to: 4
                        displayScale: 100
                        suffix: "%"
                    }
                    RowLayout {
                        visible: inspector.info.canRamp === true
                        SmallLabel { text: qsTr("Al revés"); Layout.fillWidth: true }
                        Switch {
                            focusPolicy: Qt.NoFocus
                            checked: inspector.info.reverse ?? false
                            onToggled: inspector.project.setReverse(inspector.info.clipId, checked)
                        }
                    }
                    SmallLabel {
                        Layout.fillWidth: true
                        wrapMode: Text.WordWrap
                        font.pixelSize: Theme.fontSmall
                        color: Theme.textDisabled
                        text: inspector.info.speedRamp || inspector.info.reverse
                              ? qsTr("Con velocidad variable o al revés, el audio cambia de tono (como una cinta).")
                              : qsTr("El audio conserva el tono a cualquier velocidad. Añade keyframes a la velocidad variable para hacer rampas.")
                    }
                }

                // ---- Transición de entrada ----
                Section {
                    key: "transicion"
                    title: qsTr("Transición de entrada")
                    visible: inspector.info.hasCut === true
                    ComboBox {
                        id: transitionCombo
                        Layout.fillWidth: true
                        // Las propias y, detrás, las de los plugins OpenFX («ofx:<plugin>»).
                        readonly property var plugins: inspector.project.ofxTransitions
                        readonly property var builtIn: inspector.project.transitionCatalog
                        readonly property var types: ["none"].concat(builtIn.map(t => t.type), plugins.map(p => "ofx:" + p.id))
                        model: [qsTr("Ninguna")].concat(builtIn.map(t => t.category + " › " + t.name), plugins.map(p => "OpenFX › " + p.label))
                        readonly property string current: inspector.info.transition === "ofx" ? "ofx:" + inspector.info.transitionPlugin
                                                                                              : inspector.info.transition ?? "none"
                        currentIndex: Math.max(0, types.indexOf(current))
                        displayText: types.indexOf(current) >= 0 ? currentText
                                     : current.startsWith("ofx:") ? qsTr("%1 (no instalada)").arg(inspector.info.transitionLabel)
                                                                  : qsTr("%1 (de una versión más nueva)").arg(inspector.info.transitionLabel)
                        onActivated: (i) => inspector.project.setTransition(inspector.info.clipId, types[i], inspector.info.transitionSeconds > 0 ? inspector.info.transitionSeconds : 1.0)
                    }
                    RowLayout {
                        visible: (inspector.info.transition ?? "none") !== "none"
                        SmallLabel { text: qsTr("Duración"); Layout.fillWidth: true }
                        SecondsField {
                            seconds: inspector.info.transitionSeconds ?? 0
                            onEdited: (v) => inspector.project.setTransition(inspector.info.clipId, inspector.info.transition, v)
                        }
                    }
                    OfxEffects {
                        kind: "transition"
                        visible: inspector.info.transition === "ofx"
                        project: inspector.project
                        info: inspector.info
                    }
                }

                // ---- Reparar video ----
                Section {
                    id: repair
                    key: "reparar"
                    title: qsTr("Reparar video")
                    startOpen: false
                    active: analyzing || fix.denoise > 0 || fix.lens !== 0 || fix.stabilize > 0 || fix.deflicker > 0
                    visible: inspector.info.canRepair === true
                    readonly property var fix: inspector.info.fix ?? ({ denoise: 0, lens: 0, stabilize: 0, deflicker: 0, zoom: 1 })
                    readonly property bool moving: inspector.info.isStill !== true
                    readonly property bool analyzing: inspector.project.analysisProgress >= 0
                    function set(change) { inspector.project.repairVideo(inspector.info.clipId, change) }

                    RowLayout {
                        visible: repair.moving
                        SmallLabel { text: qsTr("Estabilizar"); Layout.fillWidth: true }
                        Switch {
                            focusPolicy: Qt.NoFocus
                            enabled: !repair.analyzing
                            checked: repair.fix.stabilize > 0
                            onClicked: repair.set({ stabilize: checked ? 1.0 : 0 })
                        }
                    }
                    SliderRow {
                        visible: repair.moving && repair.fix.stabilize > 0
                        label: qsTr("Suavizado")
                        from: 0.2; to: 3; defaultValue: 1; displayScale: 1; decimals: 1; suffix: "s"
                        value: repair.fix.stabilize
                        onMoved: (v) => repair.set({ stabilize: Math.round(v * 10) / 10 })
                        onReleased: inspector.project.endInteraction()
                    }
                    SmallLabel {
                        visible: repair.moving && repair.fix.stabilize > 0
                        font.pixelSize: Theme.fontSmall
                        color: Theme.textDisabled
                        text: qsTr("Se acerca un %1 % para tapar los bordes.").arg(Math.round((repair.fix.zoom - 1) * 100))
                    }
                    SliderRow {
                        visible: repair.moving
                        enabled: !repair.analyzing
                        label: qsTr("Reducir parpadeo")
                        from: 0; to: 1; suffix: "%"
                        value: repair.fix.deflicker
                        onMoved: (v) => repair.set({ deflicker: v })
                        onReleased: inspector.project.endInteraction()
                    }
                    SliderRow {
                        label: qsTr("Reducir ruido")
                        from: 0; to: 1; suffix: "%"
                        value: repair.fix.denoise
                        onMoved: (v) => repair.set({ denoise: v })
                        onReleased: inspector.project.endInteraction()
                    }
                    SliderRow {
                        label: qsTr("Corregir lente")
                        from: -0.5; to: 0.5; displayScale: 200
                        value: repair.fix.lens
                        onMoved: (v) => repair.set({ lens: v })
                        onReleased: inspector.project.endInteraction()
                    }
                    RowLayout {
                        Layout.fillWidth: true
                        visible: repair.analyzing
                        ProgressBar { Layout.fillWidth: true; from: 0; to: 1; value: Math.max(0, inspector.project.analysisProgress) }
                        Button { text: qsTr("Cancelar"); focusPolicy: Qt.NoFocus; onClicked: inspector.project.cancelAnalysis() }
                    }
                    Button {
                        visible: !repair.analyzing && repair.fix.outdated === true
                        Layout.fillWidth: true
                        text: qsTr("Analizar el tramo que falta")
                        focusPolicy: Qt.NoFocus
                        onClicked: repair.set({})
                    }
                }

                // ---- Seguimiento de plano y reiluminación ----
                Section {
                    key: "plano"
                    title: qsTr("Pegar a un plano")
                    startOpen: false
                    active: inspector.info.pin?.tracked === true
                    visible: inspector.info.isVideoTrack === true && (inspector.info.isStill === true || inspector.info.canRamp === true)
                    PinPanel { Layout.fillWidth: true; project: inspector.project; ai: inspector.ai; info: inspector.info }
                }
                Section {
                    key: "luz"
                    title: qsTr("Reiluminar")
                    startOpen: false
                    active: inspector.info.relight?.analyzed === true
                    visible: inspector.info.isVideoTrack === true && (inspector.info.isStill === true || inspector.info.canRamp === true)
                    RelightPanel { Layout.fillWidth: true; project: inspector.project; ai: inspector.ai; info: inspector.info }
                }
            }

            // ======== Audio: en su pestaña si el clip tiene imagen ========
            ColumnLayout {
                Layout.fillWidth: true
                visible: inspector.hasClip && (!inspector.videoClip || inspector.tab === 4)
                spacing: 6

                Section {
                    key: "audio"
                    title: qsTr("Audio")
                    visible: inspector.info.hasAudio === true
                    PropertyRow { project: inspector.project; clipId: inspector.info.clipId; prop: "volume"; label: qsTr("Volumen"); from: 0; to: 2; displayScale: 100; suffix: "%" }
                    RowLayout {
                        SmallLabel { text: qsTr("Fundido de entrada"); Layout.fillWidth: true }
                        SecondsField {
                            seconds: inspector.info.audioFadeIn ?? 0
                            onEdited: (v) => inspector.project.setFades(inspector.info.clipId, v, inspector.info.audioFadeOut, true)
                        }
                    }
                    RowLayout {
                        SmallLabel { text: qsTr("Fundido de salida"); Layout.fillWidth: true }
                        SecondsField {
                            seconds: inspector.info.audioFadeOut ?? 0
                            onEdited: (v) => inspector.project.setFades(inspector.info.clipId, inspector.info.audioFadeIn, v, true)
                        }
                    }
                    SliderRow {
                        label: qsTr("Reducción de ruido")
                        from: 0
                        to: 1
                        suffix: " %"
                        value: inspector.info.denoise ?? 0
                        enabled: inspector.ai && inspector.ai.denoiseAvailable
                        onMoved: (v) => inspector.project.setDenoise(inspector.info.clipId, v)
                        onReleased: inspector.project.endInteraction()
                    }
                    Button {
                        visible: inspector.ai !== null && !inspector.ai.denoiseAvailable
                        enabled: !inspector.ai || !inspector.ai.busy
                        Layout.fillWidth: true
                        text: qsTr("Descargar el modelo de reducción de ruido (0,3 MB)")
                        focusPolicy: Qt.NoFocus
                        onClicked: inspector.ai.downloadModel("rnnoise-speech")
                    }
                    // Atenuación automática bajo la voz.
                    RowLayout {
                        Layout.fillWidth: true
                        visible: inspector.info.ducked === true
                        SmallLabel { text: qsTr("Se atenúa bajo la voz"); Layout.fillWidth: true }
                        Button {
                            text: qsTr("Quitar")
                            focusPolicy: Qt.NoFocus
                            onClicked: inspector.project.removeDucking([inspector.info.clipId])
                        }
                    }
                }

                // Ecualizador, compresor y normalización (clips de un medio).
                ColumnLayout {
                    id: effects
                    Layout.fillWidth: true
                    visible: inspector.info.hasAudio === true && inspector.info.canAudioFx === true
                    spacing: 6
                    readonly property var fx: inspector.info.audioFx ?? ({ eq: [0, 0, 0, 0, 0], threshold: -18, ratio: 1, gainDb: 0 })
                    readonly property var presets: [
                        { name: qsTr("Plano"), eq: [0, 0, 0, 0, 0] },
                        { name: qsTr("Voz clara"), eq: [-6, -2, 0, 4, 2] },
                        { name: qsTr("Pódcast"), eq: [-4, -1, 0, 2, 2] },
                        { name: qsTr("Más graves"), eq: [6, 3, 0, 0, 0] },
                        { name: qsTr("Más agudos"), eq: [0, 0, 0, 3, 6] },
                        { name: qsTr("Teléfono"), eq: [-12, -6, 4, 2, -12] }
                    ]
                    function set(change) { inspector.project.setAudioEffects(inspector.info.clipId, change) }

                    Button {
                        Layout.fillWidth: true
                        text: inspector.project.normalizing ? qsTr("Midiendo…") : qsTr("Mejorar la voz")
                        enabled: !inspector.project.normalizing
                        focusPolicy: Qt.NoFocus
                        ToolTip.visible: hovered
                        ToolTip.delay: 600
                        ToolTip.text: qsTr("Reduce el ruido, ecualiza para la voz, comprime un poco y lleva la sonoridad a −16 LUFS. Cambia el ruido, el ecualizador, el compresor y la sonoridad de este clip.")
                        onClicked: inspector.project.enhanceVoice(inspector.info.clipId)
                    }

                    Section {
                        key: "ecualizador"
                        title: qsTr("Ecualizador")
                        active: effects.fx.eq.some(g => g !== 0)
                        ComboBox {
                            Layout.fillWidth: true
                            focusPolicy: Qt.NoFocus
                            model: effects.presets.map(p => p.name)
                            currentIndex: effects.presets.findIndex(p => String(p.eq) === String(effects.fx.eq))
                            displayText: currentIndex < 0 ? qsTr("Personalizado") : currentText
                            onActivated: (i) => {
                                effects.set({ eq: effects.presets[i].eq })
                                inspector.project.endInteraction()
                            }
                        }
                        Repeater {
                            model: [qsTr("Graves (80 Hz)"), qsTr("Medios graves (250 Hz)"), qsTr("Medios (1 kHz)"),
                                    qsTr("Medios agudos (4 kHz)"), qsTr("Agudos (12 kHz)")]
                            SliderRow {
                                required property int index
                                required property string modelData
                                label: modelData
                                from: -12; to: 12; displayScale: 1; decimals: 1; suffix: "dB"
                                value: effects.fx.eq[index] ?? 0
                                onMoved: (v) => {
                                    const eq = Array.from(effects.fx.eq)
                                    eq[index] = Math.round(v * 2) / 2
                                    effects.set({ eq: eq })
                                }
                                onReleased: inspector.project.endInteraction()
                            }
                        }
                    }
                    Section {
                        key: "compresor"
                        title: qsTr("Compresor")
                        active: effects.fx.ratio > 1
                        SliderRow {
                            label: qsTr("Razón (1 = apagado)")
                            from: 1; to: 10; defaultValue: 1; displayScale: 1; decimals: 1; suffix: ":1"
                            value: effects.fx.ratio
                            onMoved: (v) => effects.set({ ratio: Math.round(v * 2) / 2 })
                            onReleased: inspector.project.endInteraction()
                        }
                        SliderRow {
                            enabled: effects.fx.ratio > 1
                            label: qsTr("Umbral")
                            from: -50; to: 0; defaultValue: -18; displayScale: 1; suffix: "dB"
                            value: effects.fx.threshold
                            onMoved: (v) => effects.set({ threshold: Math.round(v) })
                            onReleased: inspector.project.endInteraction()
                        }
                    }
                    Section {
                        key: "sonoridad"
                        title: qsTr("Sonoridad")
                        active: effects.fx.gainDb !== 0
                        RowLayout {
                            Layout.fillWidth: true
                            ComboBox {
                                id: loudnessTarget
                                Layout.fillWidth: true
                                Layout.preferredWidth: 1
                                focusPolicy: Qt.NoFocus
                                readonly property var targets: [-14, -16, -23]
                                model: [qsTr("Redes (−14 LUFS)"), qsTr("Pódcast (−16 LUFS)"), qsTr("Televisión (−23 LUFS)")]
                            }
                            Button {
                                text: inspector.project.normalizing ? qsTr("Midiendo…") : qsTr("Normalizar")
                                enabled: !inspector.project.normalizing
                                focusPolicy: Qt.NoFocus
                                onClicked: inspector.project.normalizeLoudness(inspector.info.clipId, loudnessTarget.targets[loudnessTarget.currentIndex])
                            }
                        }
                        RowLayout {
                            Layout.fillWidth: true
                            visible: effects.fx.gainDb !== 0
                            SmallLabel {
                                Layout.fillWidth: true
                                text: qsTr("Ganancia de normalización: %1 dB").arg(effects.fx.gainDb.toLocaleString(Qt.locale(), "f", 1))
                            }
                            Button {
                                text: qsTr("Quitar")
                                focusPolicy: Qt.NoFocus
                                onClicked: effects.set({ gainDb: 0 })
                            }
                        }
                    }
                }

                Section {
                    key: "pista"
                    title: qsTr("Pista")
                    visible: inspector.info.hasAudio === true
                    RowLayout {
                        SmallLabel { text: qsTr("Volumen de la pista %1").arg(inspector.info.track ?? ""); Layout.fillWidth: true }
                        Text { text: Math.round((inspector.info.trackVolume ?? 1) * 100) + " %"; color: Theme.text; font.pixelSize: Theme.fontSmall + 1 }
                    }
                    MxSlider {
                        Layout.fillWidth: true
                        from: 0
                        to: 2
                        value: inspector.info.trackVolume ?? 1
                        onMoved: inspector.project.setTrackVolume(inspector.info.trackId, value)
                        onPressedChanged: if (!pressed) inspector.project.endInteraction()
                    }
                }
                Button {
                    visible: inspector.info.canDetachAudio === true
                    text: qsTr("Separar el audio a una pista")
                    focusPolicy: Qt.NoFocus
                    onClicked: inspector.project.detachAudio(inspector.info.clipId)
                }
            }

            // ======== Varios clips: lo que cambie aquí se aplica a todos ========
            TabBar {
                Layout.fillWidth: true
                visible: inspector.selectedCount > 1 && (multiColumn.summary.animatable ?? 0) > 0
                currentIndex: inspector.multiTab
                onCurrentIndexChanged: inspector.multiTab = currentIndex
                TabButton { text: qsTr("Clips"); focusPolicy: Qt.NoFocus }
                TabButton { text: qsTr("Animación"); focusPolicy: Qt.NoFocus }
            }
            Loader { // las miniaturas solo se calculan al abrir la pestaña
                Layout.fillWidth: true
                active: inspector.selectedCount > 1 && inspector.multiTab === 1 && (multiColumn.summary.animatable ?? 0) > 0
                visible: active
                sourceComponent: AnimationPanel {
                    project: inspector.project
                    multi: true
                    info: ({ duration: multiColumn.summary.animationDuration ?? 0 })
                    slot: inspector.animationSlot
                    onSlotPicked: (i) => inspector.animationSlot = i
                    listHeight: Math.max(300, inspector.height - 200)
                }
            }
            ColumnLayout {
                id: multiColumn
                Layout.fillWidth: true
                visible: inspector.selectedCount > 1 && (inspector.multiTab === 0 || (summary.animatable ?? 0) === 0)
                spacing: 6
                property var summary: ({})
                function refresh() { summary = inspector.selectedCount > 1 ? inspector.project.selectionSummary() : ({}) }
                Connections {
                    target: inspector.project
                    function onSelectionChanged() { multiColumn.refresh() }
                    function onHistoryChanged() { multiColumn.refresh() }
                }
                Component.onCompleted: refresh()

                SectionTitle { text: qsTr("%n clips seleccionados", "", inspector.selectedCount) }
                Text {
                    Layout.fillWidth: true
                    wrapMode: Text.WordWrap
                    color: Theme.textMuted
                    font.pixelSize: Theme.fontSmall
                    text: qsTr("Los cambios se aplican a todos (los valores mostrados son los del primero). Arrastra en una zona vacía de la línea de tiempo para seleccionar con un recuadro.")
                }
                RowLayout {
                    SmallLabel { text: qsTr("Clips activos"); Layout.fillWidth: true }
                    Switch {
                        focusPolicy: Qt.NoFocus
                        checked: multiColumn.summary.enabled ?? true
                        onToggled: inspector.project.editSelection("enabled", checked)
                    }
                }
                SliderRow {
                    visible: (multiColumn.summary.video ?? 0) > 0
                    label: qsTr("Opacidad")
                    from: 0; to: 1; defaultValue: 1; suffix: "%"
                    value: multiColumn.summary.opacity ?? 1
                    onMoved: (v) => inspector.project.editSelection("opacity", v)
                    onReleased: inspector.project.endInteraction()
                }
                SliderRow {
                    visible: (multiColumn.summary.video ?? 0) > 0
                    label: qsTr("Escala")
                    from: 0.05; to: 4; defaultValue: 1; suffix: "%"
                    value: multiColumn.summary.scale ?? 1
                    onMoved: (v) => inspector.project.editSelection("scale", v)
                    onReleased: inspector.project.endInteraction()
                }
                SliderRow {
                    label: qsTr("Volumen")
                    from: 0; to: 2; defaultValue: 1; suffix: "%"
                    value: multiColumn.summary.volume ?? 1
                    onMoved: (v) => inspector.project.editSelection("volume", v)
                    onReleased: inspector.project.endInteraction()
                }
                RowLayout {
                    SmallLabel { text: qsTr("Velocidad"); Layout.fillWidth: true }
                    ComboBox {
                        readonly property var speeds: [0.25, 0.5, 0.75, 1, 1.25, 1.5, 2, 3, 4, 8]
                        focusPolicy: Qt.NoFocus
                        model: speeds.map(s => s + "×")
                        currentIndex: Math.max(0, speeds.indexOf(multiColumn.summary.speed ?? 1))
                        onActivated: (i) => inspector.project.editSelection("speed", speeds[i])
                    }
                }
                RowLayout {
                    SmallLabel { text: qsTr("Al revés"); Layout.fillWidth: true }
                    Switch {
                        focusPolicy: Qt.NoFocus
                        checked: multiColumn.summary.reverse ?? false
                        onToggled: inspector.project.editSelection("reverse", checked)
                    }
                }
                RowLayout {
                    visible: (multiColumn.summary.video ?? 0) > 0
                    SmallLabel { text: qsTr("Fundido de entrada"); Layout.fillWidth: true }
                    SecondsField { seconds: multiColumn.summary.fadeIn ?? 0; onEdited: (v) => inspector.project.editSelection("fadeIn", v) }
                }
                RowLayout {
                    visible: (multiColumn.summary.video ?? 0) > 0
                    SmallLabel { text: qsTr("Fundido de salida"); Layout.fillWidth: true }
                    SecondsField { seconds: multiColumn.summary.fadeOut ?? 0; onEdited: (v) => inspector.project.editSelection("fadeOut", v) }
                }
                RowLayout {
                    SmallLabel { text: qsTr("Audio: entrada"); Layout.fillWidth: true }
                    SecondsField { seconds: multiColumn.summary.audioFadeIn ?? 0; onEdited: (v) => inspector.project.editSelection("audioFadeIn", v) }
                }
                RowLayout {
                    SmallLabel { text: qsTr("Audio: salida"); Layout.fillWidth: true }
                    SecondsField { seconds: multiColumn.summary.audioFadeOut ?? 0; onEdited: (v) => inspector.project.editSelection("audioFadeOut", v) }
                }
                Button {
                    Layout.topMargin: 4
                    text: qsTr("Pegar el color copiado en todos")
                    focusPolicy: Qt.NoFocus
                    visible: (multiColumn.summary.video ?? 0) > 0
                    onClicked: inspector.project.pasteColor()
                }
            }

            // ======== Sin selección: proyecto ========
            ColumnLayout {
                Layout.fillWidth: true
                visible: inspector.selectedCount === 0
                spacing: 6
                SectionTitle { text: qsTr("Proyecto") }
                InfoRow { label: qsTr("Nombre"); value: inspector.project.projectName }
                InfoRow { label: qsTr("Resolución"); value: inspector.project.canvasWidth + " × " + inspector.project.canvasHeight }
                InfoRow { label: qsTr("Fotogramas/s"); value: inspector.project.frameRateText }
                InfoRow { label: qsTr("Duración"); value: inspector.project.timecode(inspector.project.durationFrames) }
                Button {
                    Layout.topMargin: 8
                    text: qsTr("Configuración del proyecto…")
                    icon.source: "qrc:/qt/qml/MovixStudio/icons/settings.svg"
                    focusPolicy: Qt.NoFocus
                    onClicked: inspector.settingsRequested()
                }
                Text {
                    Layout.fillWidth: true
                    Layout.topMargin: 10
                    wrapMode: Text.WordWrap
                    color: Theme.textDisabled
                    font.pixelSize: Theme.fontSmall
                    text: qsTr("Selecciona un clip de la línea de tiempo para ver y cambiar sus propiedades.")
                }
            }
        }
    }
}
