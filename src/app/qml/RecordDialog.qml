import QtCore
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import MovixStudio

// Elegir qué grabar: pantalla (entera, una región o una ventana), cámara, micrófono y audio del
// sistema. Abrirlo no enciende la cámara ni el micrófono.
Dialog {
    id: dlg

    required property ProjectController project
    readonly property var recorder: project.recorder
    property var sources: ({ monitors: [], windows: [], cameras: [], microphones: [], outputs: [] })
    property var region: [] // [x, y, ancho, alto] en fracciones de la pantalla; vacía = entera
    property var pickedRegion: [] // la elegida al volver del selector
    property bool resuming: false
    readonly property bool recordsWindow: screenSource.currentIndex >= sources.monitors.length
    readonly property bool minimizeWhileRecording: minimize.checked
    signal regionRequested(var monitor)

    title: qsTr("Grabar")
    modal: true
    width: 480
    anchors.centerIn: parent
    standardButtons: Dialog.NoButton

    // Lo elegido se recuerda; la cámara y el micrófono empiezan apagados la primera vez.
    Settings {
        id: saved
        category: "grabacion"
        property bool screen: true
        property bool cursor: true
        property bool system: false
        property bool microphone: false
        property string microphoneName
        property string systemName
        property string camera
        property int fps: 30
        property bool countdown: true
        property bool minimize: true
    }

    // Vuelve a abrirse tras elegir la región, como estaba.
    function reopen() {
        resuming = true
        open()
        resuming = false
        if (pickedRegion.length)
            region = pickedRegion
        pickedRegion = []
    }

    function refresh() {
        sources = recorder.sources()
        screenSource.currentIndex = Math.max(0, sources.monitors.findIndex(m => m.primary))
        camera.currentIndex = Math.max(0, sources.cameras.findIndex(c => c.id === saved.camera) + 1)
        microphone.currentIndex = Math.max(0, sources.microphones.indexOf(saved.microphoneName))
        output.currentIndex = Math.max(0, sources.outputs.indexOf(saved.systemName))
        region = []
    }
    onAboutToShow: if (!resuming) refresh()
    onRecordsWindowChanged: region = []

    function options() {
        const monitors = sources.monitors.length
        const window = recordsWindow ? sources.windows[screenSource.currentIndex - monitors] : null
        return {
            screen: screen.checked,
            monitor: recordsWindow ? 0 : screenSource.currentIndex,
            window: window ? window.id : "",
            region: region,
            cursor: cursor.checked,
            camera: camera.currentIndex > 0 ? sources.cameras[camera.currentIndex - 1].id : "",
            microphone: useMicrophone.checked,
            microphoneName: microphone.currentIndex >= 0 ? microphone.currentText : "",
            system: useSystem.checked,
            systemName: output.currentIndex >= 0 ? output.currentText : "",
            fps: rate.values[rate.currentIndex],
            countdown: delay.checked ? 3 : 0
        }
    }

    function record() {
        saved.screen = screen.checked
        saved.cursor = cursor.checked
        saved.system = useSystem.checked
        saved.microphone = useMicrophone.checked
        saved.microphoneName = microphone.currentText
        saved.systemName = output.currentText
        saved.camera = camera.currentIndex > 0 ? sources.cameras[camera.currentIndex - 1].id : ""
        saved.fps = rate.values[rate.currentIndex]
        saved.countdown = delay.checked
        saved.minimize = minimize.checked
        if (recorder.start(options()))
            close()
    }

    component Label: Text {
        color: Theme.textMuted
        font.pixelSize: Theme.fontSmall + 1
    }
    component Choice: ComboBox {
        Layout.fillWidth: true
        Layout.preferredWidth: 1 // que no imponga el ancho del nombre más largo
        focusPolicy: Qt.NoFocus
    }

    contentItem: ColumnLayout {
        spacing: 8

        CheckBox {
            id: screen
            text: qsTr("Pantalla o ventana")
            checked: saved.screen
            focusPolicy: Qt.NoFocus
        }
        RowLayout {
            Layout.fillWidth: true
            Layout.leftMargin: 28
            enabled: screen.checked
            Choice {
                id: screenSource
                model: dlg.sources.monitors.map(m => m.name).concat(dlg.sources.windows.map(w => qsTr("Ventana: %1").arg(w.title)))
            }
            Button {
                text: qsTr("Actualizar")
                focusPolicy: Qt.NoFocus
                onClicked: dlg.refresh()
            }
        }
        RowLayout {
            Layout.fillWidth: true
            Layout.leftMargin: 28
            enabled: screen.checked
            Button {
                visible: !dlg.recordsWindow
                text: dlg.region.length ? qsTr("Cambiar región…") : qsTr("Elegir región…")
                focusPolicy: Qt.NoFocus
                onClicked: dlg.regionRequested(dlg.sources.monitors[screenSource.currentIndex])
            }
            Button {
                visible: !dlg.recordsWindow && dlg.region.length > 0
                text: qsTr("Pantalla entera")
                focusPolicy: Qt.NoFocus
                onClicked: dlg.region = []
            }
            Label {
                visible: !dlg.recordsWindow && dlg.region.length > 0
                text: {
                    const m = dlg.sources.monitors[screenSource.currentIndex]
                    return m && dlg.region.length ? Math.round(dlg.region[2] * m.width) + " × " + Math.round(dlg.region[3] * m.height) : ""
                }
            }
            Item { Layout.fillWidth: true }
            CheckBox {
                id: cursor
                text: qsTr("Mostrar el cursor")
                checked: saved.cursor
                focusPolicy: Qt.NoFocus
            }
        }

        Label { text: qsTr("Cámara") }
        Choice {
            id: camera
            model: [qsTr("No grabar")].concat(dlg.sources.cameras.map(c => c.name))
        }

        CheckBox {
            id: useMicrophone
            text: qsTr("Micrófono")
            checked: saved.microphone
            enabled: dlg.sources.microphones.length > 0
            focusPolicy: Qt.NoFocus
        }
        Choice {
            id: microphone
            Layout.leftMargin: 28
            enabled: useMicrophone.checked
            model: dlg.sources.microphones
        }
        CheckBox {
            id: useSystem
            text: qsTr("Audio del sistema (lo que suena)")
            checked: saved.system
            enabled: dlg.sources.outputs.length > 0
            focusPolicy: Qt.NoFocus
        }
        Choice {
            id: output
            Layout.leftMargin: 28
            enabled: useSystem.checked
            model: dlg.sources.outputs
        }

        RowLayout {
            Layout.fillWidth: true
            Label { text: qsTr("Fotogramas por segundo") }
            ComboBox {
                id: rate
                readonly property var values: [24, 30, 60]
                model: values
                currentIndex: Math.max(0, values.indexOf(saved.fps))
                focusPolicy: Qt.NoFocus
            }
        }
        CheckBox {
            id: delay
            text: qsTr("Cuenta regresiva de 3 segundos")
            checked: saved.countdown
            focusPolicy: Qt.NoFocus
        }
        CheckBox {
            id: minimize
            text: qsTr("Minimizar Nova MovixStudio mientras grabo")
            checked: saved.minimize
            focusPolicy: Qt.NoFocus
        }
        Text {
            Layout.fillWidth: true
            Layout.preferredWidth: 1
            wrapMode: Text.WordWrap
            color: Theme.textMuted
            font.pixelSize: Theme.fontSmall
            text: qsTr("Cada fuente se guarda en su archivo en «%1». Durante la grabación: Ctrl+Mayús+F9 detiene y Ctrl+Mayús+F10 pone un marcador.")
                      .arg(dlg.visible ? dlg.recorder.recordingsFolder() : "")
        }
    }

    footer: DialogButtonBox {
        Button {
            text: qsTr("Grabar")
            highlighted: true
            enabled: screen.checked || camera.currentIndex > 0 || useMicrophone.checked || useSystem.checked
            DialogButtonBox.buttonRole: DialogButtonBox.ActionRole
            onClicked: dlg.record()
        }
        Button {
            text: qsTr("Cancelar")
            DialogButtonBox.buttonRole: DialogButtonBox.ActionRole
            onClicked: dlg.close()
        }
    }
}
