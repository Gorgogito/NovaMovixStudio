import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs
import QtQuick.Layouts
import MovixStudio
import "Format.js" as Format

// Exportación: preajuste, formato, resolución, fotogramas/s, calidad y audio, al momento o en una
// cola; después, progreso y resultado.
Dialog {
    id: dlg

    required property ProjectController project
    signal done(string message, bool isError) // terminó una exportación o la cola
    readonly property var exporter: project.exporter

    property var codecs: []
    property url outputUrl
    property string state_: "settings" // settings | running | done
    property bool succeeded: false
    property string resultMessage: ""
    property url resultFile
    // Tipo de la salida elegida: "video", "gif", "images" o "audio".
    readonly property string kind: codecs[codecCombo.currentIndex]?.kind ?? "video"

    title: qsTr("Exportar video")
    modal: true
    anchors.centerIn: Overlay.overlay
    width: Math.min(600, parent ? parent.width - 40 : 600)
    closePolicy: state_ === "running" ? Popup.NoAutoClose : Popup.CloseOnEscape

    readonly property var resolutions: [
        { label: qsTr("Como el proyecto (%1 × %2)").arg(project.canvasWidth).arg(project.canvasHeight), shortSide: 0 },
        { label: "2160p (4K UHD)", shortSide: 2160 },
        { label: "1440p (QHD)", shortSide: 1440 },
        { label: "1080p (Full HD)", shortSide: 1080 },
        { label: "720p (HD)", shortSide: 720 },
        { label: "480p (SD)", shortSide: 480 },
        { label: qsTr("1080 × 1920 (vertical 9:16)"), size: [1080, 1920] },
        { label: qsTr("1080 × 1350 (4:5)"), size: [1080, 1350] },
        { label: qsTr("1080 × 1080 (cuadrado)"), size: [1080, 1080] }
    ]
    // Preajustes para publicar: video H.264 con una tasa de bits fija (un 50 % más por encima de
    // 30 fotogramas/s) y audio AAC.
    readonly property var presets: [
        { label: qsTr("Personalizado") },
        { label: qsTr("YouTube · 1080p"), shortSide: 1080, kbps: 8000, audio: 320 },
        { label: qsTr("YouTube · 4K"), shortSide: 2160, kbps: 40000, audio: 320 },
        { label: qsTr("TikTok, Reels y Shorts (vertical)"), size: [1080, 1920], kbps: 10000, audio: 192 },
        { label: qsTr("Instagram · publicación 4:5"), size: [1080, 1350], kbps: 8000, audio: 192 },
        { label: qsTr("Instagram · cuadrado"), size: [1080, 1080], kbps: 8000, audio: 192 },
        { label: qsTr("WhatsApp (archivo pequeño)"), shortSide: 720, kbps: 2500, audio: 128, maxFps: 30 }
    ]
    property int presetKbps: 0 // > 0: tasa de bits del preajuste en lugar de la calidad
    property string queueNotice: ""
    // Qué parte se exporta: todo, el tramo marcado o lo que ocupan los clips seleccionados.
    property var ranges: []
    readonly property var range: ranges[rangeCombo.currentIndex] ?? { start: 0, end: 0 }
    function loadRanges() {
        const r = project.exportRanges()
        const span = (a, b) => qsTr("de %1 a %2").arg(project.timecode(a)).arg(project.timecode(b))
        const list = [{ label: qsTr("Toda la línea de tiempo"), start: 0, end: r.duration }]
        if (r.markedEnd !== undefined)
            list.push({ label: qsTr("El tramo marcado: %1").arg(span(r.markedStart, r.markedEnd)), start: r.markedStart, end: r.markedEnd, marked: true })
        if (r.selectionEnd !== undefined)
            list.push({ label: qsTr("Los clips seleccionados: %1").arg(span(r.selectionStart, r.selectionEnd)), start: r.selectionStart, end: r.selectionEnd })
        ranges = list
        rangeCombo.currentIndex = Math.max(0, list.findIndex(o => o.marked === true))
    }
    // El trabajo de la cola en curso, si lo hay.
    readonly property var runningJob: exporter.queue.find(job => job.state === "running")
    readonly property string runningKind: exporter.queueRunning && runningJob ? runningJob.kind : kind
    readonly property var rates: [
        { label: qsTr("Como el proyecto (%1)").arg(project.frameRateText), num: project.frameRateNum, den: project.frameRateDen },
        { label: "10", num: 10, den: 1 }, { label: "15", num: 15, den: 1 },
        { label: "23.976", num: 24000, den: 1001 }, { label: "24", num: 24, den: 1 }, { label: "25", num: 25, den: 1 },
        { label: "29.97", num: 30000, den: 1001 }, { label: "30", num: 30, den: 1 }, { label: "50", num: 50, den: 1 },
        { label: "59.94", num: 60000, den: 1001 }, { label: "60", num: 60, den: 1 }
    ]

    function currentCodec() { return codecs[codecCombo.currentIndex] }
    function outputSize() {
        const w = project.canvasWidth, h = project.canvasHeight
        const chosen = resolutions[resolutionCombo.currentIndex]
        if (chosen.size)
            return chosen.size
        const s = chosen.shortSide
        if (!s)
            return [w & ~1, h & ~1]
        const f = s / Math.min(w, h)
        return [Math.round(w * f / 2) * 2, Math.round(h * f / 2) * 2]
    }
    function updateExtension() {
        const codec = currentCodec()
        if (!codec)
            return
        let path = outputUrl.toString()
        if (path === "")
            outputUrl = exporter.suggestedFile(project.projectName, codec.extension)
        else
            outputUrl = path.replace(/\.[^./\\]+$/, "." + codec.extension)
    }
    // Al elegir GIF se proponen 480p y 15 fps (un GIF grande pesa mucho); al salir, lo del proyecto.
    property string lastKind: "video"
    function formatChosen() {
        if (kind === "gif" && lastKind !== "gif") {
            resolutionCombo.currentIndex = 5
            rateCombo.currentIndex = 2
        } else if (kind !== "gif" && lastKind === "gif") {
            resolutionCombo.currentIndex = 0
            rateCombo.currentIndex = 0
        }
        lastKind = kind
        updateExtension()
    }
    function applyPreset(index) {
        const preset = presets[index]
        if (!preset.kbps) {
            presetKbps = 0
            return
        }
        const codec = project.colorMode === "sdr" ? "libx264" : "libx265"
        codecCombo.currentIndex = Math.max(0, codecs.findIndex(c => c.name === codec))
        formatChosen()
        resolutionCombo.currentIndex = resolutions.findIndex(r => preset.size ? String(r.size) === String(preset.size) : r.shortSide === preset.shortSide)
        const fps = project.frameRate
        rateCombo.currentIndex = preset.maxFps && fps > preset.maxFps + 0.5 ? rates.findIndex(r => r.num === 30 && r.den === 1) : 0
        audioRate.currentIndex = [128, 192, 256, 320].indexOf(preset.audio)
        audioCheck.checked = true
        const outputFps = rateCombo.currentIndex === 0 ? fps : rates[rateCombo.currentIndex].num
        presetKbps = Math.round(preset.kbps * (outputFps > 30.5 ? 1.5 : 1))
    }
    // Un cambio a mano deja de ser el preajuste.
    function customize() {
        presetCombo.currentIndex = 0
        presetKbps = 0
    }
    // La salida tiene otra proporción que el proyecto: se verían franjas.
    function otherShape() {
        const size = outputSize()
        const ratio = (size[0] / size[1]) / (project.canvasWidth / Math.max(1, project.canvasHeight))
        return Math.abs(ratio - 1) > 0.02
    }
    function currentSettings() {
        const size = outputSize()
        const rate = rates[rateCombo.currentIndex]
        return {
            path: outputUrl,
            rangeStart: range.start,
            rangeEnd: rangeCombo.currentIndex <= 0 ? -1 : range.end,
            bitRateKbps: kind === "video" ? presetKbps : 0,
            width: size[0],
            height: size[1],
            fpsNum: rate.num,
            fpsDen: rate.den,
            codec: currentCodec().name,
            quality: qualityHigh.checked ? "alta" : qualityMedium.checked ? "media" : "baja",
            includeAudio: audioCheck.checked,
            tenBit: tenBitCheck.checked || dlg.project.colorMode !== "sdr",
            audioKbps: [128, 192, 256, 320][audioRate.currentIndex]
        }
    }
    function startExport() {
        resultFile = ""
        exporter.start(currentSettings())
        state_ = "running"
    }
    function addToQueue() {
        const name = Format.fileName(outputUrl)
        if (!exporter.enqueue(currentSettings())) {
            queueNotice = qsTr("Otro trabajo pendiente ya usa ese archivo. Elige otro nombre.")
            return
        }
        queueNotice = qsTr("«%1» se añadió a la cola.").arg(name)
        outputUrl = exporter.suggestedFile(project.projectName, currentCodec().extension)
    }
    function startQueue() {
        resultFile = ""
        queueNotice = ""
        state_ = "running"
        exporter.startQueue()
    }

    onAboutToShow: {
        codecs = exporter.videoCodecs()
        if (codecCombo.currentIndex < 0 && codecs.length > 0)
            codecCombo.currentIndex = 0
        outputUrl = ""
        queueNotice = ""
        loadRanges()
        formatChosen()
        state_ = "settings"
    }

    Connections {
        target: dlg.exporter
        function onFinished(ok, message, file) {
            dlg.succeeded = ok
            dlg.resultFile = file
            dlg.resultMessage = !ok ? message
                              : dlg.kind === "images" ? qsTr("Las imágenes están en la carpeta de «%1».").arg(Format.fileName(file))
                              : qsTr("Se exportó «%1».").arg(Format.fileName(file))
            dlg.state_ = "done"
            dlg.done(dlg.resultMessage, !ok)
        }
        function onQueueFinished(done, failed, cancelled) {
            const errors = dlg.exporter.queue.filter(job => job.state === "failed").map(job => job.name + ": " + job.message)
            dlg.succeeded = failed === 0 && !cancelled
            dlg.resultMessage = [qsTr("Terminados: %1. Con error: %2.").arg(done).arg(failed)]
                                .concat(cancelled ? [qsTr("La cola se canceló; lo que faltaba sigue pendiente.")] : [], errors).join("\n")
            dlg.state_ = "done"
            dlg.done(dlg.resultMessage, failed > 0)
        }
    }

    FileDialog {
        id: saveDialog
        fileMode: FileDialog.SaveFile
        title: qsTr("Exportar como")
        currentFile: dlg.outputUrl
        readonly property string typeName: dlg.kind === "audio" ? qsTr("Audio") : dlg.kind === "images" ? qsTr("Imagen")
                                           : dlg.kind === "gif" ? "GIF" : qsTr("Video")
        nameFilters: dlg.codecs[codecCombo.currentIndex] ? [typeName + " (*." + dlg.codecs[codecCombo.currentIndex].extension + ")"] : []
        onAccepted: {
            dlg.outputUrl = selectedFile
            dlg.updateExtension()
        }
    }

    // Solo el bloque del estado actual es visible (la altura del diálogo se adapta a él).
    contentItem: ColumnLayout {
        // --- Ajustes ---
        GridLayout {
            visible: dlg.state_ === "settings"
            columns: 2
            columnSpacing: 14
            rowSpacing: 10

            Label { text: qsTr("Archivo") }
            RowLayout {
                Layout.fillWidth: true
                TextField {
                    Layout.fillWidth: true
                    readOnly: true
                    text: decodeURIComponent(dlg.outputUrl.toString().replace(/^file:\/\/\//, ""))
                }
                Button { text: qsTr("Cambiar…"); onClicked: saveDialog.open() }
            }

            Label { text: qsTr("Tramo") }
            ComboBox {
                id: rangeCombo
                Layout.fillWidth: true
                enabled: dlg.ranges.length > 1
                model: dlg.ranges
                textRole: "label"
            }

            Label { text: qsTr("Preajuste") }
            ComboBox {
                id: presetCombo
                Layout.fillWidth: true
                model: dlg.presets
                textRole: "label"
                onActivated: (i) => dlg.applyPreset(i)
            }

            Label { text: qsTr("Formato") }
            ComboBox {
                id: codecCombo
                Layout.fillWidth: true
                model: dlg.codecs
                textRole: "label"
                onActivated: { dlg.customize(); dlg.formatChosen() }
            }

            Label { text: qsTr("Resolución"); visible: dlg.kind !== "audio" }
            RowLayout {
                visible: dlg.kind !== "audio"
                ComboBox {
                    id: resolutionCombo
                    Layout.fillWidth: true
                    model: dlg.resolutions
                    textRole: "label"
                    onActivated: dlg.customize()
                }
                Label {
                    text: dlg.outputSize()[0] + " × " + dlg.outputSize()[1]
                    color: Theme.textMuted
                }
            }

            Label { text: qsTr("Fotogramas/s"); visible: dlg.kind !== "audio" }
            ComboBox {
                visible: dlg.kind !== "audio"
                id: rateCombo
                Layout.fillWidth: true
                model: dlg.rates
                textRole: "label"
                onActivated: dlg.customize()
            }

            // Calidad: la del códec de video o la de las imágenes JPEG.
            readonly property bool hasQuality: dlg.kind === "video" || dlg.codecs[codecCombo.currentIndex]?.name === "jpg-seq"
            id: grid
            Label { text: qsTr("Calidad"); visible: grid.hasQuality }
            RowLayout {
                visible: grid.hasQuality
                enabled: dlg.codecs[codecCombo.currentIndex]?.name !== "prores_ks"
                RadioButton { id: qualityHigh; visible: dlg.presetKbps === 0; text: qsTr("Alta"); checked: true }
                RadioButton { id: qualityMedium; visible: dlg.presetKbps === 0; text: qsTr("Media") }
                RadioButton { id: qualityLow; visible: dlg.presetKbps === 0; text: qsTr("Baja (archivo más pequeño)") }
                Label {
                    visible: dlg.presetKbps > 0
                    text: qsTr("%1 Mb/s, según el preajuste").arg((dlg.presetKbps / 1000).toLocaleString(Qt.locale(), "f", 1))
                    color: Theme.textMuted
                }
                Button { visible: dlg.presetKbps > 0; text: qsTr("Elegir calidad"); onClicked: dlg.customize() }
            }

            Label { text: qsTr("Profundidad"); visible: dlg.kind === "video" }
            CheckBox {
                visible: dlg.kind === "video"
                id: tenBitCheck
                text: dlg.project.colorMode !== "sdr" ? qsTr("10 bits (obligatorio en HDR)") : qsTr("10 bits (menos bandas en degradados)")
                checked: dlg.project.colorMode !== "sdr"
                enabled: dlg.project.colorMode === "sdr"
            }

            Label { text: qsTr("Audio"); visible: audioRow.wanted }
            RowLayout {
                id: audioRow
                readonly property bool bitRate: dlg.codecs[codecCombo.currentIndex]?.audioBitRate === true
                readonly property bool wanted: dlg.kind === "video" || (dlg.kind === "audio" && bitRate)
                visible: wanted
                CheckBox { id: audioCheck; text: qsTr("Incluir audio"); checked: true; visible: dlg.kind === "video" }
                ComboBox {
                    id: audioRate
                    enabled: (dlg.kind === "audio" || audioCheck.checked) && audioRow.bitRate
                    model: ["128 kb/s", "192 kb/s", "256 kb/s", "320 kb/s"]
                    currentIndex: 1
                    onActivated: dlg.customize()
                }
            }

            Label {
                Layout.columnSpan: 2
                Layout.fillWidth: true
                visible: dlg.kind !== "audio" && dlg.otherShape()
                wrapMode: Text.WordWrap
                color: Theme.danger
                font.pixelSize: Theme.fontSmall
                text: qsTr("La salida tiene otra proporción que el proyecto y se verán franjas negras. Para llenarla, usa antes IA → Montaje → Reencuadre automático.")
            }

            Label {
                Layout.columnSpan: 2
                Layout.fillWidth: true
                wrapMode: Text.WordWrap
                color: Theme.textMuted
                font.pixelSize: Theme.fontSmall
                text: dlg.project.durationFrames <= 0
                      ? qsTr("La línea de tiempo está vacía: añade clips antes de exportar.")
                      : qsTr("Duración: %1.").arg(dlg.project.timecode(dlg.range.end - dlg.range.start)) + " "
                        + (dlg.kind === "video" ? qsTr("Los códecs marcados como GPU usan el codificador por hardware de tu tarjeta gráfica.")
                         : dlg.kind === "gif" ? qsTr("El GIF no lleva audio y admite 256 colores por fotograma: conviene para clips cortos.")
                         : dlg.kind === "images" ? qsTr("Se creará una carpeta con una imagen por fotograma, sin audio.")
                         : qsTr("Se exporta la mezcla de todas las pistas."))
            }
        }

        // --- Cola ---
        ColumnLayout {
            visible: dlg.state_ === "settings" && (dlg.exporter.queue.length > 0 || dlg.queueNotice !== "")
            Layout.fillWidth: true
            spacing: 6
            Label {
                Layout.fillWidth: true
                visible: dlg.queueNotice !== ""
                text: dlg.queueNotice
                wrapMode: Text.WordWrap
                color: Theme.textMuted
            }
            Label { visible: dlg.exporter.queue.length > 0; text: qsTr("Cola de exportación"); font.bold: true }
            ListView {
                id: queueList
                Layout.fillWidth: true
                Layout.preferredHeight: Math.min(contentHeight, 130)
                clip: true
                model: dlg.exporter.queue
                ScrollBar.vertical: ScrollBar {}
                delegate: RowLayout {
                    id: jobRow
                    required property int index
                    required property var modelData
                    width: queueList.width
                    Label { Layout.fillWidth: true; text: jobRow.modelData.name; elide: Text.ElideMiddle }
                    Label {
                        text: jobRow.modelData.state === "done" ? qsTr("Terminado") : jobRow.modelData.state === "failed" ? qsTr("Con error")
                              : jobRow.modelData.state === "running" ? qsTr("Exportando") : qsTr("Pendiente")
                        color: jobRow.modelData.state === "failed" ? Theme.danger : Theme.textMuted
                    }
                    Button {
                        text: qsTr("Quitar")
                        enabled: jobRow.modelData.state !== "running"
                        onClicked: dlg.exporter.removeJob(jobRow.index)
                    }
                }
            }
            RowLayout {
                visible: dlg.exporter.queue.length > 0
                Button {
                    text: qsTr("Exportar la cola (%1)").arg(dlg.exporter.pending)
                    enabled: dlg.exporter.pending > 0
                    onClicked: dlg.startQueue()
                }
                Button {
                    text: qsTr("Quitar los terminados")
                    enabled: dlg.exporter.queue.some(job => job.state === "done" || job.state === "failed")
                    onClicked: dlg.exporter.clearFinishedJobs()
                }
                Label {
                    Layout.fillWidth: true
                    text: qsTr("Cada trabajo usa el proyecto tal como estaba al añadirlo.")
                    wrapMode: Text.WordWrap
                    color: Theme.textDisabled
                    font.pixelSize: Theme.fontSmall
                }
            }
        }

        // --- En curso ---
        ColumnLayout {
            visible: dlg.state_ === "running"
            spacing: 10
            Label { text: qsTr("Exportando…"); font.bold: true }
            Label {
                Layout.fillWidth: true
                visible: dlg.exporter.queueRunning && !!dlg.runningJob
                text: qsTr("Cola: «%1». Pendientes después: %2.").arg(dlg.runningJob?.name ?? "").arg(dlg.exporter.pending)
                wrapMode: Text.WordWrap
                color: Theme.textMuted
            }
            ProgressBar { Layout.fillWidth: true; from: 0; to: 1; value: dlg.exporter.progress }
            Label {
                text: dlg.runningKind === "audio"
                      ? qsTr("%1 % · quedan %2").arg(Math.floor(dlg.exporter.progress * 100)).arg(Format.duration(dlg.exporter.remaining))
                      : qsTr("%1 % · %2 fotogramas/s · quedan %3")
                        .arg(Math.floor(dlg.exporter.progress * 100))
                        .arg(dlg.exporter.speed.toFixed(0))
                        .arg(Format.duration(dlg.exporter.remaining))
                color: Theme.textMuted
            }
            Label {
                visible: dlg.exporter.bottleneck !== "" && dlg.runningKind !== "audio"
                text: qsTr("Etapa más lenta: %1").arg(dlg.exporter.bottleneck)
                color: Theme.textDisabled
                font.pixelSize: Theme.fontSmall
            }
        }

        // --- Resultado ---
        ColumnLayout {
            visible: dlg.state_ === "done"
            spacing: 10
            Label {
                text: dlg.succeeded ? qsTr("Exportación terminada") : qsTr("La exportación no se completó")
                font.bold: true
                color: dlg.succeeded ? Theme.text : Theme.danger
            }
            Label {
                Layout.fillWidth: true
                wrapMode: Text.WordWrap
                text: dlg.resultMessage
                color: Theme.textMuted
            }
        }
    }

    footer: DialogButtonBox {
        Button {
            visible: dlg.state_ === "settings"
            text: qsTr("Exportar")
            highlighted: true
            enabled: dlg.codecs.length > 0 && dlg.project.durationFrames > 0 && !dlg.exporter.running
            DialogButtonBox.buttonRole: DialogButtonBox.ActionRole
            onClicked: dlg.startExport()
        }
        Button {
            visible: dlg.state_ === "settings"
            text: qsTr("Añadir a la cola")
            enabled: dlg.codecs.length > 0 && dlg.project.durationFrames > 0
            DialogButtonBox.buttonRole: DialogButtonBox.ActionRole
            onClicked: dlg.addToQueue()
        }
        Button {
            visible: dlg.state_ === "done" && !dlg.succeeded || dlg.state_ === "done" && dlg.resultFile.toString() === ""
            text: qsTr("Volver")
            DialogButtonBox.buttonRole: DialogButtonBox.ActionRole
            onClicked: dlg.state_ = "settings"
        }
        Button {
            visible: dlg.state_ === "done" && dlg.succeeded && dlg.resultFile.toString() !== ""
            text: qsTr("Mostrar en la carpeta")
            DialogButtonBox.buttonRole: DialogButtonBox.ActionRole
            onClicked: dlg.exporter.revealInExplorer(dlg.resultFile)
        }
        Button {
            text: dlg.state_ === "running" ? qsTr("Cancelar exportación") : dlg.state_ === "done" ? qsTr("Cerrar") : qsTr("Cancelar")
            DialogButtonBox.buttonRole: DialogButtonBox.ActionRole
            onClicked: dlg.state_ === "running" ? dlg.exporter.cancel() : dlg.close()
        }
    }
}
