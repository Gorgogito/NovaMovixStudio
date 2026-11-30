import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import MovixStudio

// Mezclador de audio: por cada pista que suena, medidor, volumen, balance y silencio; a la derecha,
// la mezcla completa. Los medidores muestran el pico de lo que se está oyendo.
Rectangle {
    id: mixer

    required property ProjectController project
    readonly property var tracks: project.mixerTracks
    property var levels: ({})
    // Ancho para que se vean todas las franjas sin desplazar (hasta un límite).
    readonly property int preferredWidth: Math.min(520, (tracks.length + 1) * 78 + 24)

    color: Theme.surface

    Timer {
        interval: 50
        repeat: true
        running: mixer.visible
        onTriggered: mixer.levels = mixer.project.audioLevels()
    }

    // Barra de un canal: de −60 a 0 dBFS, con caída suave; roja si llega a saturar.
    component Meter: Rectangle {
        id: meter
        property real peak: 0
        property real shown: 0
        property bool clipped: false
        onPeakChanged: if (peak >= 0.999) clipped = true
        implicitWidth: 6
        color: Theme.background
        radius: 2
        Timer {
            interval: 50
            repeat: true
            running: meter.visible
            onTriggered: {
                const target = meter.peak > 0 ? Math.max(0, 1 + 20 * Math.log(meter.peak) / Math.LN10 / 60) : 0
                meter.shown = Math.max(Math.min(1, target), meter.shown - 0.04)
            }
        }
        Rectangle {
            anchors.bottom: parent.bottom
            width: parent.width
            height: parent.height * meter.shown
            radius: 2
            color: meter.shown > 0.95 ? Theme.danger : meter.shown > 0.8 ? Theme.clipSelected : Theme.clipAudio
        }
        // Aviso de saturación: se queda encendido; clic para apagarlo.
        Rectangle {
            width: parent.width
            height: 4
            color: meter.clipped ? Theme.danger : Theme.border
            MouseArea { anchors.fill: parent; anchors.margins: -4; onClicked: meter.clipped = false }
        }
    }

    component Strip: ColumnLayout {
        id: strip
        property string name
        property real volume: 1
        property var peaks: [0, 0]
        property bool master: false
        property real pan: 0
        property bool muted: false
        signal volumeMoved(real value)
        signal panMoved(real value)
        signal muteToggled(bool value)

        function toDb(v) { return v <= 0 ? -60 : Math.max(-60, 20 * Math.log(v) / Math.LN10) }

        Layout.preferredWidth: 70
        Layout.maximumWidth: 70
        Layout.fillHeight: true
        spacing: 4

        Text {
            Layout.fillWidth: true
            text: strip.name
            color: strip.master ? Theme.accentHover : Theme.text
            font.pixelSize: Theme.fontSmall + 1
            font.bold: strip.master
            horizontalAlignment: Text.AlignHCenter
            elide: Text.ElideRight
        }
        RowLayout {
            Layout.alignment: Qt.AlignHCenter
            Layout.fillHeight: true
            spacing: 2
            Meter { Layout.fillHeight: true; peak: strip.peaks[0] ?? 0; opacity: strip.muted ? 0.4 : 1 }
            Meter { Layout.fillHeight: true; peak: strip.peaks[1] ?? 0; opacity: strip.muted ? 0.4 : 1 }
            Slider {
                id: fader
                Layout.fillHeight: true
                Layout.preferredWidth: 28
                orientation: Qt.Vertical
                focusPolicy: Qt.NoFocus
                from: -60
                to: 12
                value: strip.toDb(strip.volume)
                onMoved: strip.volumeMoved(value <= -60 ? 0 : Math.pow(10, value / 20))
                onPressedChanged: if (!pressed) mixer.project.endInteraction()
                ToolTip.visible: hovered
                ToolTip.delay: 600
                ToolTip.text: qsTr("Doble clic: 0 dB")
                TapHandler { onDoubleTapped: { strip.volumeMoved(1); mixer.project.endInteraction() } }
            }
        }
        Text {
            Layout.alignment: Qt.AlignHCenter
            text: strip.volume <= 0 ? qsTr("Silencio") : (strip.toDb(strip.volume) >= 0.05 ? "+" : "") + strip.toDb(strip.volume).toFixed(1) + " dB"
            color: Theme.textMuted
            font.pixelSize: Theme.fontSmall
        }
        // Balance y silencio: la mezcla no los tiene, pero reserva el hueco.
        MxSlider {
            Layout.fillWidth: true
            Layout.preferredHeight: 18
            opacity: strip.master ? 0 : 1
            enabled: !strip.master
            from: -1
            to: 1
            value: strip.pan
            onMoved: strip.panMoved(Math.abs(value) < 0.04 ? 0 : value)
            onPressedChanged: if (!pressed) mixer.project.endInteraction()
            TapHandler { onDoubleTapped: { strip.panMoved(0); mixer.project.endInteraction() } }
        }
        Text {
            Layout.alignment: Qt.AlignHCenter
            opacity: strip.master ? 0 : 1
            text: Math.abs(strip.pan) < 0.005 ? qsTr("Centro")
                  : (strip.pan < 0 ? qsTr("Izq. %1") : qsTr("Der. %1")).arg(Math.round(Math.abs(strip.pan) * 100))
            color: Theme.textMuted
            font.pixelSize: Theme.fontSmall
        }
        Button {
            Layout.alignment: Qt.AlignHCenter
            Layout.preferredWidth: 64
            Layout.preferredHeight: 24
            opacity: strip.master ? 0 : 1
            enabled: !strip.master
            focusPolicy: Qt.NoFocus
            checkable: true
            checked: strip.muted
            text: qsTr("Silenciar")
            font.pixelSize: Theme.fontSmall
            onClicked: strip.muteToggled(checked)
        }
    }

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 8
        spacing: 6

        Text {
            text: qsTr("Mezclador de audio")
            color: Theme.text
            font.pixelSize: Theme.fontNormal
            font.bold: true
        }
        RowLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            spacing: 8
            Flickable {
                Layout.fillWidth: true
                Layout.fillHeight: true
                contentWidth: strips.implicitWidth
                contentHeight: height
                boundsBehavior: Flickable.StopAtBounds
                flickableDirection: Flickable.HorizontalFlick
                interactive: contentWidth > width
                clip: true
                RowLayout {
                    id: strips
                    height: parent.height
                    spacing: 8
                    Repeater {
                        // Por cantidad: así las franjas no se recrean (ni se pierde el arrastre).
                        model: mixer.tracks.length
                        Strip {
                            required property int index
                            readonly property var track: mixer.tracks[index] ?? ({})
                            name: track.name ?? ""
                            volume: track.volume ?? 1
                            pan: track.pan ?? 0
                            muted: track.muted ?? false
                            peaks: mixer.levels[String(track.id)] ?? [0, 0]
                            onVolumeMoved: (v) => mixer.project.setTrackVolume(track.id, v)
                            onPanMoved: (v) => mixer.project.setTrackPan(track.id, v)
                            onMuteToggled: (v) => mixer.project.setTrackFlag(track.id, "muted", v)
                        }
                    }
                }
            }
            Rectangle { Layout.fillHeight: true; implicitWidth: 1; color: Theme.border }
            Strip {
                master: true
                name: qsTr("General")
                volume: mixer.project.masterVolume
                peaks: mixer.levels.master ?? [0, 0]
                onVolumeMoved: (v) => mixer.project.setMasterVolume(v)
            }
        }
    }
}
