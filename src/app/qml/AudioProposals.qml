import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import MovixStudio

// Propuestas de audio recién creadas (música, efectos): escucharlas y añadir las que gusten.
ColumnLayout {
    id: list

    required property AiController ai
    required property ProjectController project
    property var tunes: []
    property string addedText: qsTr("Añadido")
    signal addRequested(int index)

    function clock(seconds) { return Math.floor(seconds / 60) + ":" + String(Math.floor(seconds % 60)).padStart(2, "0") }
    function stop() { preview.stop() }

    Layout.fillWidth: true
    visible: tunes.length > 0
    spacing: 10
    // Las propuestas nuevas sustituyen a las anteriores: se suelta el archivo para poder borrarlo.
    onTunesChanged: if (preview.source.toString() !== "" && !tunes.some(t => t.url.toString() === preview.source.toString())) preview.stop()

    AudioPreview { id: preview; onErrorOccurred: message => list.ai.errorOccurred(message) }

    Repeater {
        model: list.tunes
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
                            list.project.player.pause()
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
                Label { text: list.clock(tune.modelData.seconds); color: Theme.textMuted }
                Button {
                    text: tune.modelData.added ? list.addedText : qsTr("Añadir en el cabezal")
                    enabled: !tune.modelData.added
                    onClicked: list.addRequested(tune.index)
                }
            }
        }
    }
}
