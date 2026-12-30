import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import MovixStudio

// Crear música instrumental de fondo. Las propuestas se escuchan aquí y solo las que se añaden se
// guardan junto al proyecto.
Dialog {
    id: dlg

    required property AiController ai
    required property ProjectController project

    // Las descripciones van en inglés porque el modelo casi no entiende otros idiomas.
    readonly property var styles: [
        { name: qsTr("Viaje alegre"), prompt: "Upbeat happy travel vlog background music, bright acoustic guitar strumming, light percussion, claps, ukulele, warm bass, sunny and optimistic" },
        { name: qsTr("Fondo tranquilo para hablar encima"), prompt: "Calm soft background music for a voice-over, gentle piano, warm pads, subtle ambient textures, minimal, slow and unobtrusive, no drums" },
        { name: qsTr("Corporativa y optimista"), prompt: "Clean uplifting corporate background music, muted electric guitar, light piano, soft claps, steady beat, confident and positive" },
        { name: qsTr("Tutorial o tecnología"), prompt: "Modern minimal tech background music, soft synth plucks, light electronic beat, clean and focused, unobtrusive" },
        { name: qsTr("Lo-fi relajado"), prompt: "Relaxed lo-fi hip hop beat, mellow electric piano chords, vinyl texture, soft drums, warm bass, cozy and nostalgic" },
        { name: qsTr("Electrónica con energía"), prompt: "Energetic electronic dance music, punchy four-on-the-floor kick, driving synth bass, bright synth lead, build-up and drop" },
        { name: qsTr("Cinematográfica"), prompt: "Epic cinematic orchestral music, strings, brass, big percussion, emotional build-up to a powerful climax, film trailer" },
        { name: qsTr("Emotiva"), prompt: "Emotional heartfelt background music, intimate piano, warm strings, slow build, touching and hopeful" },
        { name: qsTr("Suspenso"), prompt: "Dark suspenseful background music, low drones, pulsing synth bass, sparse percussion, tense and mysterious" },
        { name: qsTr("Rock"), prompt: "Energetic rock music, distorted electric guitar riffs, driving drums, solid bass, powerful and confident" },
        { name: qsTr("Cumbia"), prompt: "Happy Peruvian cumbia, electric guitar melody, timbales, congas, güiro, lively bass, festive and danceable" },
        { name: qsTr("Andina"), prompt: "Andean folk music, quena flute melody, charango strumming, bombo drum, zampoña, warm and evocative" },
        { name: qsTr("Solo mi descripción"), prompt: "" }
    ]
    readonly property string prompt: styles[styleCombo.currentIndex].prompt
    readonly property double projectSeconds: { project.durationFrames; return project.durationFrames / Math.max(1, project.frameRate) }
    readonly property double downloadMB: {
        ai.models // se recalcula al instalar o quitar modelos
        return ai.pendingDownloadMB("ace-music-v1-flash") + (detailsArea.text.trim() !== "" ? ai.pendingDownloadMB("opus-mt-es-en") : 0)
    }
    readonly property double estimate: 20 + 0.75 * secondsBox.value * (1 + 0.6 * (countBox.value - 1)) // medido en una RTX 3050

    function clock(seconds) { return Math.floor(seconds / 60) + ":" + String(Math.floor(seconds % 60)).padStart(2, "0") }

    title: qsTr("Crear música")
    modal: true
    anchors.centerIn: Overlay.overlay
    width: Math.min(760, parent ? parent.width - 40 : 760)
    closePolicy: Popup.CloseOnEscape
    onAboutToShow: if (ai.generatedMusic.length === 0 && projectSeconds >= secondsBox.from) secondsBox.value = Math.min(secondsBox.to, Math.ceil(projectSeconds))
    onClosed: preview.stop()

    AudioPreview { id: preview; onErrorOccurred: message => dlg.ai.errorOccurred(message) }
    Connections {
        target: dlg.ai
        function onGeneratedMusicChanged() {
            if (preview.source.toString() !== "" && !dlg.ai.generatedMusic.some(t => t.url.toString() === preview.source.toString()))
                preview.stop()
        }
    }

    footer: DialogButtonBox {
        Button {
            text: dlg.downloadMB > 0 ? qsTr("Descargar y crear") : qsTr("Crear")
            highlighted: true
            enabled: !dlg.ai.busy && (dlg.prompt !== "" || detailsArea.text.trim() !== "")
            DialogButtonBox.buttonRole: DialogButtonBox.ActionRole
            onClicked: {
                preview.stop()
                dlg.ai.createMusic({ style: dlg.prompt, details: detailsArea.text, seconds: secondsBox.value, count: countBox.value })
            }
        }
        Button { text: qsTr("Cerrar"); DialogButtonBox.buttonRole: DialogButtonBox.RejectRole }
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 10

        GridLayout {
            Layout.fillWidth: true
            columns: 2
            columnSpacing: 12
            rowSpacing: 8
            Label { text: qsTr("Estilo") }
            ComboBox { id: styleCombo; Layout.fillWidth: true; model: dlg.styles; textRole: "name" }
            Label { text: dlg.prompt === "" ? qsTr("Descripción") : qsTr("Detalles (opcional)"); Layout.alignment: Qt.AlignTop }
            ScrollView {
                Layout.fillWidth: true
                Layout.preferredHeight: 64
                TextArea {
                    id: detailsArea
                    wrapMode: TextArea.Wrap
                    placeholderText: qsTr("Con flauta, más lenta, sin batería…")
                    background: Rectangle { color: Theme.surface; border.color: detailsArea.activeFocus ? Theme.accent : Theme.border; radius: 3 }
                }
            }
            Label { text: qsTr("Duración (segundos)") }
            RowLayout {
                spacing: 12
                SpinBox { id: secondsBox; from: 10; to: 300; value: 60; stepSize: 5; editable: true }
                Button {
                    text: qsTr("La del proyecto (%1)").arg(dlg.clock(dlg.projectSeconds))
                    visible: dlg.projectSeconds >= secondsBox.from
                    onClicked: secondsBox.value = Math.min(secondsBox.to, Math.ceil(dlg.projectSeconds))
                }
                Item { Layout.fillWidth: true }
                Label { text: qsTr("Propuestas") }
                SpinBox { id: countBox; from: 1; to: 3; value: 2 }
            }
        }
        Label {
            Layout.fillWidth: true
            wrapMode: Text.WordWrap
            color: Theme.textMuted
            font.pixelSize: Theme.fontSmall
            text: qsTr("Se crea en esta computadora, sin voz cantada. Usa hasta 3,8 GB de la tarjeta gráfica y con una RTX 3050 tarda cerca de %1 segundos. No siempre respeta todos los detalles.")
                      .arg(Math.round(dlg.estimate / 10) * 10)
        }
        Text {
            Layout.fillWidth: true
            visible: dlg.downloadMB > 0
            wrapMode: Text.WordWrap
            textFormat: Text.StyledText
            color: Theme.text
            linkColor: Theme.accentHover
            font.pixelSize: Theme.fontSmall + 1
            text: qsTr("Se descargarán modelos (%1 MB). Al usar el de música aceptas su <a href=\"%2\">licencia</a>: gratis, también para uso comercial, hasta 500 000 dólares de ingresos al año; prohíbe imitar a artistas reales sin su permiso y entrenar otros modelos con el resultado.")
                      .arg(Math.round(dlg.downloadMB)).arg("https://huggingface.co/ACE-Music/ACE-Music-V1-Flash/blob/main/LICENSE")
            onLinkActivated: url => Qt.openUrlExternally(url)
        }

        RowLayout {
            Layout.fillWidth: true
            visible: dlg.ai.busy
            Label { text: dlg.ai.status; elide: Text.ElideRight; Layout.maximumWidth: 320 }
            ProgressBar { Layout.fillWidth: true; value: Math.max(0, dlg.ai.progress); indeterminate: dlg.ai.progress < 0 }
            Button { text: qsTr("Cancelar"); flat: true; onClicked: dlg.ai.cancel() }
        }

        Repeater {
            model: dlg.ai.generatedMusic
            delegate: Rectangle {
                id: tune
                required property int index
                required property var modelData
                readonly property bool playing: preview.source.toString() === modelData.url.toString()
                Layout.fillWidth: true
                implicitHeight: 52
                radius: Theme.radius
                color: Theme.surfaceRaised
                border.color: playing ? Theme.accent : Theme.border
                RowLayout {
                    anchors.fill: parent
                    anchors.margins: 8
                    spacing: 10
                    IconButton {
                        iconName: tune.playing ? "pause" : "play"
                        tip: tune.playing ? qsTr("Parar") : qsTr("Escuchar")
                        onClicked: {
                            if (tune.playing) {
                                preview.stop()
                            } else {
                                dlg.project.player.pause()
                                preview.play(tune.modelData.url)
                            }
                        }
                    }
                    Label { text: qsTr("Propuesta %1").arg(tune.index + 1) }
                    Slider {
                        Layout.fillWidth: true
                        enabled: tune.playing
                        value: tune.playing ? preview.position : 0
                        onMoved: preview.seek(value)
                        Accessible.name: qsTr("Posición")
                    }
                    Label { text: dlg.clock(tune.modelData.seconds); color: Theme.textMuted }
                    Button {
                        text: tune.modelData.added ? qsTr("Añadida") : qsTr("Añadir en el cabezal")
                        enabled: !tune.modelData.added
                        onClicked: dlg.ai.addGeneratedMusic(tune.index)
                    }
                }
            }
        }

        AceMusicLink { phrase: qsTr("Música creada con %1 v1 Flash.") }
    }
}
