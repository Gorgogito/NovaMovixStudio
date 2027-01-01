import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs
import QtQuick.Layouts
import MovixStudio
import "Format.js" as Format

ApplicationWindow {
    id: window

    property url initialFile
    property bool closeConfirmed: false
    readonly property AiController aiRef: ai           // para componentes con una propiedad del mismo nombre
    readonly property ProjectController projectRef: project
    property var pendingAction: null // acción que espera a resolver los cambios sin guardar

    width: 1440
    height: 900
    minimumWidth: 1100
    minimumHeight: 680
    visible: true
    color: Theme.background
    title: (project.modified ? "• " : "") + project.projectName + " — Nova MovixStudio"

    palette {
        window: Theme.background
        windowText: Theme.text
        base: Theme.surfaceRaised
        alternateBase: Theme.surface
        text: Theme.text
        button: Theme.surfaceRaised
        buttonText: Theme.text
        highlight: Theme.accent
        highlightedText: "#FFFFFF"
        toolTipBase: Theme.surfaceRaised
        toolTipText: Theme.text
        placeholderText: Theme.textMuted
        mid: Theme.border
        dark: Theme.background
        light: Theme.surfaceHover
    }

    ProjectController {
        id: project
        onErrorOccurred: (message) => window.showError(message)
        onNotice: (message) => window.tell(message, false)
        onRecoveryAvailable: (when, name) => {
            recoveryDialog.when = when
            recoveryDialog.name = name
            recoveryDialog.open()
        }
        onMissingFilesFound: missingDialog.open()
    }

    AiController {
        id: ai
        project: project
        property bool wasBusy: false
        onStateChanged: {
            if (wasBusy && !busy)
                window.callUser()
            wasBusy = busy
        }
        onErrorOccurred: (message) => window.showError(message)
        onNotice: (message) => window.tell(message, false)
    }

    UpdateController {
        id: updates
        onErrorOccurred: (message) => window.showError(message)
        onNotice: (message) => window.tell(message, false)
    }

    readonly property TimelinePlayer activePlayer: viewer.activePlayer

    Component.onCompleted: {
        Workspace.restoreWindow(window)
        restoreWorkspace()
        project.checkRecovery()
        updates.checkAtStartup()
        if (initialFile.toString() === "")
            return
        // Con una copia por recuperar, se decide antes de abrir el archivo: recuperarla lo sustituiría.
        if (recoveryDialog.visible)
            recoveryDialog.pendingFile = initialFile
        else
            project.importFiles([initialFile])
    }

    function showError(message) {
        console.warn(message) // queda en el registro aunque el aviso se cierre
        tell(message, true)
    }
    function tell(message, isError) {
        notices.add(message, isError)
        banner.show(message, isError)
        callUser()
    }
    // Con la ventana detrás de otra, su botón de la barra de tareas parpadea.
    function callUser() {
        if (!window.active)
            window.alert(0)
    }

    // --- Espacio de trabajo ---
    function restoreWorkspace() {
        library.SplitView.preferredWidth = Workspace.value("biblioteca", 320)
        inspector.SplitView.preferredWidth = Workspace.value("inspector", 320)
        bottomArea.SplitView.preferredHeight = Workspace.value("lineaDeTiempo", 320)
        library.current = Math.max(0, Math.min(5, Workspace.value("pestana", 0)))
        mixerPanel.visible = Workspace.value("mezclador", false)
        timeline.trackHeight = Math.max(42, Math.min(88, Workspace.value("alturaPista", 58)))
        timeline.snapping = Workspace.value("iman", true)
    }
    function saveWorkspace() {
        Workspace.saveWindow()
        Workspace.set("biblioteca", Math.round(library.width))
        Workspace.set("inspector", Math.round(inspector.width))
        Workspace.set("lineaDeTiempo", Math.round(bottomArea.height))
        Workspace.set("pestana", library.current)
        Workspace.set("mezclador", mixerPanel.visible)
        Workspace.set("alturaPista", timeline.trackHeight)
        Workspace.set("iman", timeline.snapping)
    }
    function saveFrameAs() {
        if (project.durationFrames <= 0)
            return
        viewer.showTimeline()
        frameDialog.selectedFile = project.suggestedFrameFile()
        frameDialog.open()
    }

    // --- Cambios sin guardar ---
    function guard(action) {
        if (!project.modified) {
            action()
            return
        }
        pendingAction = action
        unsavedDialog.open()
    }
    function runPending() {
        const action = pendingAction
        pendingAction = null
        if (action)
            action()
    }
    function saveProject(after) {
        if (project.fileUrl.toString() === "") {
            saveDialog.after = after
            saveDialog.open()
        } else if (project.save() && after) {
            after()
        }
    }

    onClosing: (close) => {
        if (closeConfirmed || !project.modified) {
            saveWorkspace()
            hdrMonitor.close() // si no, su ventana mantendría viva la aplicación
            project.shutdown()
            return
        }
        close.accepted = false
        guard(() => {
            closeConfirmed = true
            window.close()
        })
    }

    // --- Atajos de teclado (configurables: Editar → Atajos de teclado) ---
    ShortcutController { id: keys }
    HdrMonitor { id: hdrMonitor }
    Shortcut { sequences: keys.keys.new; onActivated: window.guard(() => project.newProject()) }
    Shortcut { sequences: keys.keys.open; onActivated: window.guard(() => openDialog.open()) }
    Shortcut { sequences: keys.keys.save; onActivated: window.saveProject(null) }
    Shortcut { sequences: keys.keys.saveAs; onActivated: saveDialog.open() }
    Shortcut { sequences: keys.keys["import"]; onActivated: importDialog.open() }
    Shortcut { sequences: keys.keys.compound; onActivated: project.createCompound() }
    Shortcut {
        sequences: keys.keys.breakCompound
        onActivated: if (project.selection.length === 1) project.breakCompound(project.selection[0])
    }
    Shortcut { sequences: keys.keys["export"]; onActivated: exportDialog.open() }
    Shortcut { sequences: keys.keys.undo; onActivated: project.undo() }
    Shortcut { sequences: keys.keys.redo; onActivated: project.redo() }
    Shortcut { sequences: keys.keys.split; onActivated: { viewer.showTimeline(); project.splitAtPlayhead() } }
    Shortcut { sequences: keys.keys["delete"]; onActivated: library.wordSelectionActive ? library.deleteWordSelection() : project.deleteSelection(false) }
    Shortcut { sequences: keys.keys.rippleDelete; onActivated: project.deleteSelection(true) }
    Shortcut { sequences: keys.keys.selectAll; onActivated: project.selectAll() }
    Shortcut { sequences: keys.keys.copy; onActivated: project.copySelection() }
    Shortcut { sequences: keys.keys.cut; onActivated: project.cutSelection() }
    Shortcut { sequences: keys.keys.paste; onActivated: { viewer.showTimeline(); project.paste() } }
    Shortcut { sequences: keys.keys.title; onActivated: { viewer.showTimeline(); project.addTitle(0) } }
    Shortcut { sequences: keys.keys.deselect; onActivated: project.clearSelection() }
    Shortcut { sequences: keys.keys.voiceover; onActivated: { viewer.showTimeline(); voiceoverDialog.open() } }
    Shortcut { sequences: keys.keys.record; onActivated: if (project.recorder.state === "idle") recordDialog.open() }
    Shortcut { sequences: keys.keys.marker; onActivated: project.addMarker() }
    Shortcut { sequences: keys.keys.freeze; onActivated: { viewer.showTimeline(); project.freezeFrame() } }
    Shortcut { sequences: keys.keys.saveFrame; onActivated: window.saveFrameAs() }
    Shortcut { sequences: keys.keys.nextMarker; onActivated: project.jumpToMarker(true) }
    Shortcut { sequences: keys.keys.prevMarker; onActivated: project.jumpToMarker(false) }
    Shortcut { sequences: keys.keys.playPause; onActivated: window.activePlayer.togglePlayPause() }
    Shortcut { sequences: keys.keys.pause; onActivated: window.activePlayer.pause() }
    Shortcut { sequences: keys.keys.play; autoRepeat: false; onActivated: window.activePlayer.shuttle(1) }
    Shortcut { sequences: keys.keys.reverse; autoRepeat: false; onActivated: window.activePlayer.shuttle(-1) }
    Shortcut { sequences: keys.keys.rangeIn; onActivated: { viewer.showTimeline(); project.markRange(true) } }
    Shortcut { sequences: keys.keys.rangeOut; onActivated: { viewer.showTimeline(); project.markRange(false) } }
    Shortcut { sequences: keys.keys.rangeClear; onActivated: project.clearRange() }
    Shortcut { sequences: keys.keys.goRangeIn; onActivated: { viewer.showTimeline(); project.jumpToRange(true) } }
    Shortcut { sequences: keys.keys.goRangeOut; onActivated: { viewer.showTimeline(); project.jumpToRange(false) } }
    Shortcut { sequences: keys.keys.link; onActivated: project.toggleLink() }
    Shortcut { sequences: keys.keys.toolSelect; onActivated: timeline.tool = "select" }
    Shortcut { sequences: keys.keys.toolRipple; onActivated: timeline.tool = "ripple" }
    Shortcut { sequences: keys.keys.toolRoll; onActivated: timeline.tool = "roll" }
    Shortcut { sequences: keys.keys.toolSlip; onActivated: timeline.tool = "slip" }
    Shortcut { sequences: keys.keys.stepBack; autoRepeat: true; onActivated: window.activePlayer.stepFrames(-1) }
    Shortcut { sequences: keys.keys.stepForward; autoRepeat: true; onActivated: window.activePlayer.stepFrames(1) }
    Shortcut { sequences: keys.keys.back1s; autoRepeat: true; onActivated: window.activePlayer.seek(window.activePlayer.position - 1) }
    Shortcut { sequences: keys.keys.forward1s; autoRepeat: true; onActivated: window.activePlayer.seek(window.activePlayer.position + 1) }
    Shortcut { sequences: keys.keys.home; onActivated: window.activePlayer.seek(0) }
    Shortcut { sequences: keys.keys.end; onActivated: window.activePlayer.seek(window.activePlayer.duration) }
    Shortcut { sequences: keys.keys.mute; onActivated: window.activePlayer.muted = !window.activePlayer.muted }
    Shortcut { sequences: keys.keys.zoomIn; onActivated: timeline.zoomBy(1.5) }
    Shortcut { sequences: keys.keys.zoomOut; onActivated: timeline.zoomBy(1 / 1.5) }
    Shortcut { sequences: keys.keys.fitAll; onActivated: timeline.fitAll() }
    Shortcut { sequences: keys.keys.snapping; onActivated: timeline.snapping = !timeline.snapping }
    Shortcut { sequences: keys.keys.mixer; onActivated: mixerPanel.visible = !mixerPanel.visible }
    // Multicámara: 1–9 cortan al ángulo en el cabezal (también reproduciendo).
    Instantiator {
        model: 9
        delegate: Shortcut {
            required property int index
            sequence: String(index + 1)
            enabled: project.multicamView
            onActivated: { viewer.showTimeline(); project.switchAngle(index) }
        }
    }

    menuBar: MenuBar {
        id: menuBar
        IconButton {
            id: bell
            parent: menuBar
            anchors.right: parent.right
            anchors.rightMargin: 6
            anchors.verticalCenter: parent.verticalCenter
            size: 26
            iconName: "bell"
            tip: notices.unread > 0 ? qsTr("Avisos (%1 sin ver)").arg(notices.unread) : qsTr("Avisos")
            onClicked: notices.opened ? notices.close() : notices.open()
            Rectangle {
                visible: notices.unread > 0
                anchors.right: parent.right
                anchors.top: parent.top
                anchors.margins: 3
                width: 8
                height: 8
                radius: 4
                color: notices.unreadError ? Theme.danger : Theme.accent
            }
        }
        Menu {
            title: qsTr("&Archivo")
            width: 340 // cabe el atajo a la derecha de cada acción
            MenuItem { text: qsTr("&Nuevo proyecto") + "\t" + keys.text("new"); onTriggered: window.guard(() => project.newProject()) }
            MenuItem { text: qsTr("&Abrir proyecto…") + "\t" + keys.text("open"); onTriggered: window.guard(() => openDialog.open()) }
            Menu {
                id: recentMenu
                title: qsTr("Abrir &reciente")
                width: 420
                enabled: project.recentProjects.length > 0
                Instantiator {
                    model: project.recentProjects
                    delegate: MenuItem {
                        required property var modelData
                        text: modelData.name
                        ToolTip.visible: hovered
                        ToolTip.delay: 500
                        ToolTip.text: modelData.folder
                        onTriggered: {
                            const url = modelData.url // la lista cambia al abrirlo
                            window.guard(() => project.openProject(url))
                        }
                    }
                    onObjectAdded: (index, object) => recentMenu.insertItem(index, object)
                    onObjectRemoved: (index, object) => recentMenu.removeItem(object)
                }
                MenuSeparator {}
                MenuItem { text: qsTr("Vaciar la lista"); onTriggered: project.clearRecentProjects() }
            }
            Menu {
                id: versionsMenu
                property var versions: []
                title: qsTr("Abrir una versión an&terior")
                width: 300
                enabled: project.fileUrl.toString() !== ""
                onAboutToShow: versions = project.projectVersions()
                Instantiator {
                    model: versionsMenu.versions
                    delegate: MenuItem {
                        required property var modelData
                        text: modelData.when
                        onTriggered: {
                            const file = modelData.file
                            window.guard(() => project.openVersion(file))
                        }
                    }
                    onObjectAdded: (index, object) => versionsMenu.insertItem(index, object)
                    onObjectRemoved: (index, object) => versionsMenu.removeItem(object)
                }
                MenuItem {
                    enabled: false
                    text: versionsMenu.versions.length > 0 ? qsTr("Fecha en que se guardó cada una") : qsTr("Todavía no hay: se crean al guardar")
                }
            }
            Menu {
                id: newFromTemplateMenu
                title: qsTr("Nuevo desde p&lantilla")
                enabled: project.projectTemplates.length > 0
                Instantiator {
                    model: project.projectTemplates
                    delegate: MenuItem {
                        required property string modelData
                        text: modelData
                        onTriggered: window.guard(() => project.newFromTemplate(modelData))
                    }
                    onObjectAdded: (index, object) => newFromTemplateMenu.insertItem(index, object)
                    onObjectRemoved: (index, object) => newFromTemplateMenu.removeItem(object)
                }
            }
            MenuItem { text: qsTr("&Guardar") + "\t" + keys.text("save"); onTriggered: window.saveProject(null) }
            MenuItem { text: qsTr("Guardar &como…") + "\t" + keys.text("saveAs"); onTriggered: saveDialog.open() }
            MenuItem { text: qsTr("Guardar como plan&tilla…"); onTriggered: projectTemplateDialog.open() }
            Menu {
                id: removeTemplateMenu
                title: qsTr("Eliminar plantilla de proyecto")
                enabled: project.projectTemplates.length > 0
                Instantiator {
                    model: project.projectTemplates
                    delegate: MenuItem {
                        required property string modelData
                        text: modelData
                        onTriggered: project.removeProjectTemplate(modelData)
                    }
                    onObjectAdded: (index, object) => removeTemplateMenu.insertItem(index, object)
                    onObjectRemoved: (index, object) => removeTemplateMenu.removeItem(object)
                }
            }
            MenuSeparator {}
            MenuItem { text: qsTr("&Importar medios…") + "\t" + keys.text("import"); onTriggered: importDialog.open() }
            MenuItem {
                text: qsTr("Archivos que &faltan…")
                enabled: project.missingFiles.length > 0
                onTriggered: missingDialog.open()
            }
            MenuItem { text: qsTr("&Exportar video…") + "\t" + keys.text("export"); onTriggered: exportDialog.open() }
            MenuItem {
                text: qsTr("Guardar &fotograma como imagen…") + "\t" + keys.text("saveFrame")
                enabled: project.durationFrames > 0
                onTriggered: window.saveFrameAs()
            }
            MenuItem { text: qsTr("Crear miniatura de porta&da…"); onTriggered: coverDialog.open() }
            MenuItem { text: qsTr("Importar línea de tiempo (&OTIO)…"); onTriggered: window.guard(() => otioImportDialog.open()) }
            MenuItem { text: qsTr("Exportar línea de tiempo (O&TIO)…"); onTriggered: otioExportDialog.open() }
            MenuSeparator {}
            MenuItem { text: qsTr("Configuración del &proyecto…"); onTriggered: settingsDialog.open() }
            MenuSeparator {}
            MenuItem { text: qsTr("&Salir"); onTriggered: window.close() }
        }
        Menu {
            title: qsTr("&Editar")
            width: 340
            MenuItem {
                text: (project.canUndo ? qsTr("&Deshacer: %1").arg(project.undoText) : qsTr("&Deshacer")) + "\t" + keys.text("undo")
                enabled: project.canUndo
                onTriggered: project.undo()
            }
            MenuItem {
                text: (project.canRedo ? qsTr("&Rehacer: %1").arg(project.redoText) : qsTr("&Rehacer")) + "\t" + keys.text("redo")
                enabled: project.canRedo
                onTriggered: project.redo()
            }
            MenuSeparator {}
            MenuItem { text: qsTr("&Dividir en el cabezal") + "\t" + keys.text("split"); onTriggered: project.splitAtPlayhead() }
            MenuItem { text: qsTr("&Eliminar") + "\t" + keys.text("delete"); enabled: project.selection.length > 0; onTriggered: project.deleteSelection(false) }
            MenuItem { text: qsTr("Eliminar y &cerrar hueco") + "\t" + keys.text("rippleDelete"); enabled: project.selection.length > 0; onTriggered: project.deleteSelection(true) }
            MenuSeparator {}
            MenuItem { text: qsTr("Co&piar") + "\t" + keys.text("copy"); enabled: project.selection.length > 0; onTriggered: project.copySelection() }
            MenuItem { text: qsTr("Cor&tar") + "\t" + keys.text("cut"); enabled: project.selection.length > 0; onTriggered: project.cutSelection() }
            MenuItem { text: qsTr("Pe&gar en el cabezal") + "\t" + keys.text("paste"); enabled: project.canPaste; onTriggered: project.paste() }
            MenuItem {
                text: (project.selection.length > 0 && project.selectionLinked() ? qsTr("Des&vincular clips") : qsTr("&Vincular clips")) + "\t" + keys.text("link")
                enabled: project.selection.length > 0
                onTriggered: project.toggleLink()
            }
            MenuItem {
                text: qsTr("Editar juntos los clips vinculados")
                checkable: true
                checked: project.linkedEditing
                onTriggered: project.linkedEditing = checked
            }
            MenuItem { text: qsTr("Modo &inserción"); checkable: true; checked: project.insertMode; onTriggered: project.insertMode = checked }
            MenuSeparator {}
            MenuItem { text: qsTr("Añadir tít&ulo") + "\t" + keys.text("title"); onTriggered: project.addTitle(0) }
            MenuItem { text: qsTr("Añadir capa de a&juste"); onTriggered: { viewer.showTimeline(); project.addAdjustmentLayer() } }
            MenuItem {
                text: qsTr("Con&gelar fotograma") + "\t" + keys.text("freeze")
                enabled: project.durationFrames > 0
                onTriggered: { viewer.showTimeline(); project.freezeFrame() }
            }
            MenuSeparator {}
            MenuItem {
                text: qsTr("Crear clip c&ompuesto") + "\t" + keys.text("compound")
                enabled: project.selection.length > 0
                onTriggered: project.createCompound()
            }
            MenuItem {
                text: qsTr("Volver a la secuencia anterior")
                enabled: project.inCompound
                onTriggered: project.openSequenceLevel(project.sequencePath.length - 2)
            }
            MenuItem { text: qsTr("Seleccionar &todo") + "\t" + keys.text("selectAll"); onTriggered: project.selectAll() }
            MenuItem { text: qsTr("Añadir pista de &video"); onTriggered: project.addTrack("video") }
            MenuItem { text: qsTr("Añadir pista de &audio"); onTriggered: project.addTrack("audio") }
            MenuSeparator {}
            MenuItem { text: qsTr("Grabar &voz en off…") + "\t" + keys.text("voiceover"); onTriggered: { viewer.showTimeline(); voiceoverDialog.open() } }
            MenuItem {
                text: qsTr("&Grabar pantalla o cámara…") + "\t" + keys.text("record")
                enabled: project.recorder.state === "idle"
                onTriggered: recordDialog.open()
            }
            MenuItem { text: qsTr("Tele&prompter…"); onTriggered: teleprompter.open() }
            MenuItem { text: qsTr("Anotar en la pantalla"); onTriggered: annotations.toggle() }
            MenuItem { text: qsTr("Añadir &marcador") + "\t" + keys.text("marker"); onTriggered: project.addMarker() }
            Menu {
                id: rangeMenu
                readonly property bool marked: project.markedRange.in >= 0 || project.markedRange.out >= 0
                title: qsTr("Tra&mo para exportar")
                width: 340
                MenuItem { text: qsTr("Marcar el &principio") + "\t" + keys.text("rangeIn"); onTriggered: { viewer.showTimeline(); project.markRange(true) } }
                MenuItem { text: qsTr("Marcar el &final") + "\t" + keys.text("rangeOut"); onTriggered: { viewer.showTimeline(); project.markRange(false) } }
                MenuItem { text: qsTr("&Quitar el tramo") + "\t" + keys.text("rangeClear"); enabled: rangeMenu.marked; onTriggered: project.clearRange() }
            }
            MenuItem { text: qsTr("Quitar los marcadores"); enabled: project.markers.length > 0; onTriggered: project.clearMarkers() }
            MenuSeparator {}
            MenuItem { text: qsTr("Atajos de &teclado…"); onTriggered: shortcutsDialog.open() }
        }
        Menu {
            title: qsTr("&Reproducción")
            width: 300
            MenuItem {
                text: (window.activePlayer.playing ? qsTr("&Pausar") : qsTr("&Reproducir")) + "\t" + keys.text("playPause")
                onTriggered: window.activePlayer.togglePlayPause()
            }
            MenuItem { text: qsTr("&Detener"); onTriggered: window.activePlayer.stop() }
            MenuItem { text: qsTr("Hacia adelante, más &rápido") + "\t" + keys.text("play"); onTriggered: window.activePlayer.shuttle(1) }
            MenuItem { text: qsTr("Hacia a&trás") + "\t" + keys.text("reverse"); onTriggered: window.activePlayer.shuttle(-1) }
            MenuSeparator {}
            MenuItem { text: qsTr("Fotograma &anterior") + "\t" + keys.text("stepBack"); onTriggered: window.activePlayer.stepFrames(-1) }
            MenuItem { text: qsTr("Fotograma &siguiente") + "\t" + keys.text("stepForward"); onTriggered: window.activePlayer.stepFrames(1) }
            MenuItem { text: qsTr("Ir al &inicio") + "\t" + keys.text("home"); onTriggered: window.activePlayer.seek(0) }
            MenuItem { text: qsTr("Ir al &final") + "\t" + keys.text("end"); onTriggered: window.activePlayer.seek(window.activePlayer.duration) }
            MenuSeparator {}
            MenuItem { text: qsTr("Si&lenciar") + "\t" + keys.text("mute"); checkable: true; checked: window.activePlayer.muted; onTriggered: window.activePlayer.muted = checked }
        }
        Menu {
            title: qsTr("&Ver")
            width: 340
            MenuItem { text: qsTr("&Acercar la línea de tiempo") + "\t" + keys.text("zoomIn"); onTriggered: timeline.zoomBy(1.5) }
            MenuItem { text: qsTr("A&lejar la línea de tiempo") + "\t" + keys.text("zoomOut"); onTriggered: timeline.zoomBy(1 / 1.5) }
            MenuItem { text: qsTr("Ajustar &todo") + "\t" + keys.text("fitAll"); onTriggered: timeline.fitAll() }
            MenuItem { text: qsTr("&Imán") + "\t" + keys.text("snapping"); checkable: true; checked: timeline.snapping; onTriggered: timeline.snapping = checked }
            MenuItem { text: qsTr("&Usar proxies en la vista previa"); checkable: true; checked: project.useProxies; onTriggered: project.useProxies = checked }
            MenuItem { text: qsTr("&Mezclador de audio") + "\t" + keys.text("mixer"); checkable: true; checked: mixerPanel.visible; onTriggered: mixerPanel.visible = checked }
            Menu {
                title: qsTr("Altura de las &pistas")
                Repeater {
                    model: [{ name: qsTr("&Baja"), size: 42 }, { name: qsTr("&Normal"), size: 58 }, { name: qsTr("&Alta"), size: 88 }]
                    delegate: MenuItem {
                        required property var modelData
                        text: modelData.name
                        checkable: true
                        checked: timeline.trackHeight === modelData.size
                        onTriggered: {
                            timeline.trackHeight = modelData.size
                            checked = Qt.binding(() => timeline.trackHeight === modelData.size)
                        }
                    }
                }
            }
            MenuItem { text: qsTr("A&visos de esta sesión"); onTriggered: notices.open() }
            MenuItem {
                text: qsTr("&Restablecer los paneles")
                onTriggered: { Workspace.reset(); window.restoreWorkspace() }
            }
            MenuSeparator {}
            Menu {
                id: hdrMonitorMenu
                title: qsTr("&Monitor HDR")
                enabled: hdrMonitor.available
                width: 340
                MenuItem { text: qsTr("En una &ventana"); onTriggered: hdrMonitor.showWindowed() }
                Instantiator {
                    model: hdrMonitor.screens
                    delegate: MenuItem {
                        required property int index
                        required property string modelData
                        text: qsTr("Pantalla completa en %1").arg(modelData)
                        onTriggered: hdrMonitor.showFullScreen(index)
                    }
                    onObjectAdded: (index, object) => hdrMonitorMenu.insertItem(index + 1, object)
                    onObjectRemoved: (index, object) => hdrMonitorMenu.removeItem(object)
                }
                MenuSeparator {}
                MenuItem { text: qsTr("&Cerrar el monitor"); enabled: hdrMonitor.open; onTriggered: hdrMonitor.close() }
                MenuItem {
                    enabled: false
                    text: !hdrMonitor.open ? qsTr("Doble clic o F11: pantalla completa; Esc: salir")
                        : hdrMonitor.hdrActive ? qsTr("HDR activo: pico de %1 nits, blanco SDR de %2 nits").arg(Math.round(hdrMonitor.peakNits)).arg(Math.round(hdrMonitor.sdrWhiteNits))
                        : qsTr("Pantalla sin HDR: se muestra convertido a SDR")
                }
            }
        }
        Menu {
            title: qsTr("&IA")
            MenuItem { text: qsTr("&Asistente…"); onTriggered: assistantPanel.start() }
            MenuSeparator {}
            Menu {
                title: qsTr("&Texto y subtítulos")
                AiMenuItem { ai: window.aiRef; project: window.projectRef; label: qsTr("Generar &subtítulos…"); needsContent: true; onTriggered: { subtitlesDialog.createTrack = true; subtitlesDialog.open() } }
                AiMenuItem { ai: window.aiRef; project: window.projectRef; label: qsTr("&Transcribir para editar por texto…"); needsContent: true; onTriggered: { subtitlesDialog.createTrack = false; subtitlesDialog.open() } }
                AiMenuItem { ai: window.aiRef; project: window.projectRef; label: qsTr("T&raducir subtítulos…"); needsContent: true; onTriggered: translateDialog.open() }
                AiMenuItem { ai: window.aiRef; project: window.projectRef; label: qsTr("Revisar la &ortografía…"); onTriggered: spellingDialog.open() }
                MenuSeparator {}
                MenuItem { text: qsTr("&Importar subtítulos (SRT)…"); onTriggered: srtImportDialog.open() }
                MenuItem { text: qsTr("&Exportar subtítulos (SRT)…"); enabled: project.durationFrames > 0 && ai.hasSubtitleTrack(); onTriggered: srtExportDialog.open() }
            }
            Menu {
                title: qsTr("&Voz y sonido")
                AiMenuItem { ai: window.aiRef; project: window.projectRef; label: qsTr("Te&xto a voz…"); onTriggered: ttsDialog.open() }
                AiMenuItem { ai: window.aiRef; project: window.projectRef; label: qsTr("Crear &música…"); onTriggered: musicDialog.open() }
                AiMenuItem { ai: window.aiRef; project: window.projectRef; label: qsTr("Crear &efecto de sonido…"); onTriggered: soundDialog.open() }
                AiMenuItem { ai: window.aiRef; project: window.projectRef; label: qsTr("Eliminar si&lencios…"); needsContent: true; onTriggered: silenceDialog.open() }
                AiMenuItem { ai: window.aiRef; project: window.projectRef; label: qsTr("Separar &voz y música"); needsClip: true; onTriggered: ai.separateVoice() }
                AiMenuItem { ai: window.aiRef; project: window.projectRef; label: qsTr("Ate&nuar la música bajo la voz…"); needsClip: true; onTriggered: duckDialog.open() }
            }
            Menu {
                title: qsTr("&Montaje")
                AiMenuItem { ai: window.aiRef; project: window.projectRef; label: qsTr("&Guion a video…"); onTriggered: storyDialog.open() }
                AiMenuItem { ai: window.aiRef; project: window.projectRef; label: qsTr("Marcar los &pulsos de la música"); needsClip: true; onTriggered: ai.markBeats() }
                AiMenuItem { ai: window.aiRef; project: window.projectRef; label: qsTr("Montaje al ri&tmo…"); onTriggered: montageDialog.open() }
                AiMenuItem { ai: window.aiRef; project: window.projectRef; label: qsTr("Clips cortos auto&máticos…"); needsClip: true; onTriggered: shortsDialog.open() }
                AiMenuItem { ai: window.aiRef; project: window.projectRef; label: qsTr("Dividir en &escenas"); needsClip: true; onTriggered: ai.splitScenes() }
                Menu {
                    title: qsTr("&Reencuadre automático")
                    AiMenuItem { ai: window.aiRef; project: window.projectRef; label: qsTr("Vertical 9:16"); needsClip: true; onTriggered: ai.autoReframe("9:16", reframeZoom.checked) }
                    AiMenuItem { ai: window.aiRef; project: window.projectRef; label: qsTr("Cuadrado 1:1"); needsClip: true; onTriggered: ai.autoReframe("1:1", reframeZoom.checked) }
                    AiMenuItem { ai: window.aiRef; project: window.projectRef; label: qsTr("Retrato 4:5"); needsClip: true; onTriggered: ai.autoReframe("4:5", reframeZoom.checked) }
                    AiMenuItem { ai: window.aiRef; project: window.projectRef; label: qsTr("Horizontal 16:9"); needsClip: true; onTriggered: ai.autoReframe("16:9", reframeZoom.checked) }
                    MenuSeparator {}
                    MenuItem { id: reframeZoom; text: qsTr("Acercar al sujeto si ocupa poco"); checkable: true }
                }
                MenuSeparator {}
                AiMenuItem { ai: window.aiRef; project: window.projectRef; label: qsTr("Etiquetar los medios por su &contenido"); onTriggered: ai.tagByContent() }
            }
            Menu {
                title: qsTr("&Imagen")
                AiMenuItem { ai: window.aiRef; project: window.projectRef; label: qsTr("Crear imá&genes…"); onTriggered: imagesDialog.openFor(false) }
                AiMenuItem { ai: window.aiRef; project: window.projectRef; label: qsTr("&Variar el fotograma actual…"); needsContent: true; onTriggered: imagesDialog.openFor(true) }
                MenuSeparator {}
                AiMenuItem { ai: window.aiRef; project: window.projectRef; label: qsTr("Quitar el fondo (&personas)"); needsClip: true; onTriggered: ai.removeBackground("portrait") }
                AiMenuItem { ai: window.aiRef; project: window.projectRef; label: qsTr("Quitar el fondo (cualquier &sujeto)"); needsClip: true; onTriggered: ai.removeBackground("general") }
                Menu {
                    title: qsTr("Color l&ocal")
                    AiMenuItem { ai: window.aiRef; project: window.projectRef; label: qsTr("Solo en las personas"); needsClip: true; onTriggered: ai.localColor("portrait", false) }
                    AiMenuItem { ai: window.aiRef; project: window.projectRef; label: qsTr("Solo en el fondo (detrás de las personas)"); needsClip: true; onTriggered: ai.localColor("portrait", true) }
                    AiMenuItem { ai: window.aiRef; project: window.projectRef; label: qsTr("Solo en el sujeto (cualquier cosa)"); needsClip: true; onTriggered: ai.localColor("general", false) }
                    AiMenuItem { ai: window.aiRef; project: window.projectRef; label: qsTr("Solo en el fondo (detrás del sujeto)"); needsClip: true; onTriggered: ai.localColor("general", true) }
                }
                AiMenuItem { ai: window.aiRef; project: window.projectRef; label: qsTr("Re&iluminar con una luz virtual"); needsClip: true; onTriggered: ai.relight() }
                MenuSeparator {}
                AiMenuItem { ai: window.aiRef; project: window.projectRef; label: qsTr("Pixelar &caras"); needsClip: true; onTriggered: ai.pixelateFaces() }
                AiMenuItem { ai: window.aiRef; project: window.projectRef; label: qsTr("&Retocar la piel de las caras"); needsClip: true; onTriggered: ai.retouchFaces() }
                MenuSeparator {}
                AiMenuItem { ai: window.aiRef; project: window.projectRef; label: qsTr("Aumentar la resolución ×&2"); needsClip: true; onTriggered: ai.upscale(2) }
                AiMenuItem { ai: window.aiRef; project: window.projectRef; label: qsTr("Aumentar la resolución ×&4"); needsClip: true; onTriggered: ai.upscale(4) }
            }
            Menu {
                title: qsTr("M&ovimiento")
                AiMenuItem { ai: window.aiRef; project: window.projectRef; label: qsTr("Cámara lenta suave ×&2"); needsClip: true; onTriggered: ai.slowMotion(2) }
                AiMenuItem { ai: window.aiRef; project: window.projectRef; label: qsTr("Cámara lenta suave ×&4"); needsClip: true; onTriggered: ai.slowMotion(4) }
                MenuSeparator {}
                AiMenuItem { ai: window.aiRef; project: window.projectRef; label: qsTr("Seguir el &movimiento de la máscara"); needsClip: true; onTriggered: ai.trackMotion(false) }
                AiMenuItem { ai: window.aiRef; project: window.projectRef; label: qsTr("Seguir el movimiento con escala y &giro"); needsClip: true; onTriggered: ai.trackMotion(true) }
                AiMenuItem { ai: window.aiRef; project: window.projectRef; label: qsTr("Pegar a un &plano que se mueve"); needsClip: true; onTriggered: ai.trackPlane() }
            }
            MenuSeparator {}
            MenuItem { text: qsTr("Mo&delos de IA…"); onTriggered: modelsDialog.open() }
        }
        Menu {
            id: scriptsMenu
            title: qsTr("&Scripts")
            onAboutToShow: project.reloadScripts() // recoge los que se añadan a la carpeta
            Instantiator {
                model: project.scripts
                delegate: MenuItem {
                    required property var modelData
                    text: modelData.name
                    ToolTip.visible: hovered && modelData.description !== ""
                    ToolTip.delay: 500
                    ToolTip.text: modelData.description
                    onTriggered: { viewer.showTimeline(); project.runScript(modelData.path) }
                }
                onObjectAdded: (index, object) => scriptsMenu.insertItem(index, object)
                onObjectRemoved: (index, object) => scriptsMenu.removeItem(object)
            }
            MenuSeparator {}
            MenuItem { text: qsTr("Abrir la carpeta de &scripts"); onTriggered: project.openScriptsFolder() }
        }
        Menu {
            title: qsTr("Ay&uda")
            MenuItem { text: qsTr("&Buscar actualizaciones"); enabled: updates.enabled && !updates.checking; onTriggered: updates.check() }
            MenuItem {
                text: qsTr("Buscar actualizaciones al &iniciar")
                enabled: updates.enabled
                checkable: true
                checked: updates.autoCheck
                onTriggered: updates.autoCheck = checked
            }
            MenuSeparator {}
            MenuItem { text: qsTr("Abrir la carpeta de &registros"); onTriggered: project.openLogsFolder() }
            MenuItem { text: qsTr("&Acerca de Nova MovixStudio"); onTriggered: aboutDialog.open() }
        }
    }

    SplitView {
        anchors.fill: parent
        orientation: Qt.Vertical

        SplitView {
            SplitView.fillHeight: true
            SplitView.minimumHeight: 300
            orientation: Qt.Horizontal

            LibraryPanel {
                id: library
                SplitView.preferredWidth: 320
                SplitView.minimumWidth: 220
                project: project
                ai: ai
                onTranscribeRequested: {
                    subtitlesDialog.createTrack = false
                    subtitlesDialog.open()
                }
                onTimelineRequested: viewer.showTimeline()
                onImportRequested: importDialog.open()
                onMissingRequested: missingDialog.open()
                onDrawRequested: (tool) => viewer.startDrawing(tool)
                onStickerImportRequested: stickerDialog.open()
                onPreviewRequested: (mediaId) => {
                    project.previewMedia(mediaId)
                    viewer.showSource()
                }
            }
            ViewerPanel {
                id: viewer
                SplitView.fillWidth: true
                SplitView.minimumWidth: 400
                project: project
                monitor: hdrMonitor
                overlayMode: inspector.overlayMode
                overlayMaskIndex: inspector.maskIndex
                onKeyPicked: inspector.pickingKey = false
                onObjectPicked: (u, v) => {
                    inspector.pickingObject = false
                    if (inspector.erasing)
                        ai.eraseObject(u, v)
                    else
                        ai.segmentObject(u, v)
                    inspector.erasing = false
                }
            }
            Inspector {
                id: inspector
                SplitView.preferredWidth: 320
                SplitView.minimumWidth: 260
                project: project
                ai: ai
                onSettingsRequested: settingsDialog.open()
            }
        }

        SplitView {
            id: bottomArea
            SplitView.preferredHeight: 320
            SplitView.minimumHeight: 200
            orientation: Qt.Horizontal

            Timeline {
                id: timeline
                keyText: (id) => keys.text(id)
                SplitView.fillWidth: true
                SplitView.minimumWidth: 400
                project: project
                onActivated: {
                    viewer.showTimeline()
                    timeline.forceActiveFocus() // un cuadro de texto deja de recibir las teclas de los atajos
                }
            }
            MixerPanel {
                id: mixerPanel
                visible: false
                SplitView.preferredWidth: preferredWidth
                SplitView.minimumWidth: 170
                project: project
            }
        }
    }

    // Archivos arrastrados desde el explorador: se importan (o se abre el proyecto).
    DropArea {
        anchors.fill: parent
        keys: ["text/uri-list"]
        onDropped: (drop) => {
            if (drop.hasUrls) {
                project.importFiles(drop.urls)
                drop.accept()
            }
        }
    }

    NoticesPanel {
        id: notices
        x: parent.width - width - 8
        y: 4
        closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside
    }
    Banner { id: banner; anchors.top: parent.top; anchors.horizontalCenter: parent.horizontalCenter; anchors.topMargin: 12 }
    UpdateBanner {
        updates: updates
        anchors.top: parent.top
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.topMargin: banner.visible ? banner.height + 20 : 12
        // Cerrar con los cambios resueltos y abrir el instalador (que sustituye esta versión).
        onInstallRequested: window.guard(() => {
            if (updates.launchInstaller()) {
                window.closeConfirmed = true
                window.close()
            }
        })
    }

    // --- Diálogos ---
    FileDialog {
        id: importDialog
        title: qsTr("Importar medios")
        fileMode: FileDialog.OpenFiles
        nameFilters: [
            qsTr("Medios compatibles") + " (*.mp4 *.mov *.m4v *.mkv *.webm *.avi *.wmv *.flv *.mts *.m2ts *.ts *.mxf *.mpg *.mpeg *.3gp *.mp3 *.wav *.flac *.aac *.m4a *.ogg *.opus *.wma *.png *.jpg *.jpeg *.webp *.bmp *.tif *.tiff)",
            qsTr("Todos los archivos") + " (*)"
        ]
        onAccepted: project.importFiles(selectedFiles)
    }
    FileDialog {
        id: stickerDialog
        title: qsTr("Importar sticker")
        nameFilters: [qsTr("Animaciones Lottie") + " (*.json *.lot)", qsTr("Todos los archivos") + " (*)"]
        onAccepted: project.importSticker(selectedFile)
    }
    FileDialog {
        id: openDialog
        title: qsTr("Abrir proyecto")
        nameFilters: [qsTr("Proyectos de Nova MovixStudio") + " (*.mxproj)"]
        onAccepted: project.openProject(selectedFile)
    }
    FileDialog {
        id: saveDialog
        property var after: null
        title: qsTr("Guardar proyecto")
        fileMode: FileDialog.SaveFile
        defaultSuffix: "mxproj"
        nameFilters: [qsTr("Proyectos de Nova MovixStudio") + " (*.mxproj)"]
        onAccepted: {
            const next = after
            after = null
            if (project.saveAs(selectedFile) && next)
                next()
        }
        onRejected: after = null
    }

    Dialog {
        id: unsavedDialog
        title: qsTr("Cambios sin guardar")
        modal: true
        anchors.centerIn: parent
        width: 460
        Label {
            width: parent.width
            wrapMode: Text.WordWrap
            text: qsTr("¿Quieres guardar los cambios de «%1»?").arg(project.projectName)
        }
        footer: DialogButtonBox {
            Button {
                text: qsTr("Guardar")
                highlighted: true
                onClicked: {
                    unsavedDialog.close()
                    window.saveProject(() => window.runPending())
                }
            }
            Button {
                text: qsTr("No guardar")
                onClicked: {
                    unsavedDialog.close()
                    window.runPending()
                }
            }
            Button {
                text: qsTr("Cancelar")
                onClicked: {
                    window.pendingAction = null
                    unsavedDialog.close()
                }
            }
        }
    }

    Dialog {
        id: recoveryDialog
        property string when
        property string name
        property url pendingFile // archivo con el que se abrió la aplicación, a la espera de la decisión
        readonly property string pendingName: pendingFile.toString() === ""
                                              ? "" : decodeURIComponent(pendingFile.toString().split("/").pop())
        title: qsTr("Recuperar proyecto")
        modal: true
        anchors.centerIn: parent
        width: 480
        Label {
            width: parent.width
            wrapMode: Text.WordWrap
            text: recoveryDialog.pendingName === ""
                  ? qsTr("Nova MovixStudio no se cerró correctamente. Hay una copia automática de «%1» (%2).\n¿Quieres recuperarla?").arg(recoveryDialog.name).arg(recoveryDialog.when)
                  : qsTr("Nova MovixStudio no se cerró correctamente. Hay una copia automática de «%1» (%2).\n¿Quieres recuperarla en lugar de abrir «%3»?").arg(recoveryDialog.name).arg(recoveryDialog.when).arg(recoveryDialog.pendingName)
        }
        footer: DialogButtonBox {
            Button {
                text: qsTr("Recuperar")
                highlighted: true
                onClicked: {
                    recoveryDialog.pendingFile = ""
                    recoveryDialog.close()
                    project.recoverAutosave()
                }
            }
            Button {
                text: recoveryDialog.pendingName === "" ? qsTr("Descartar") : qsTr("Descartar y abrir «%1»").arg(recoveryDialog.pendingName)
                onClicked: {
                    project.discardRecovery()
                    if (!project.checkRecovery()) // puede haber más de un cierre inesperado
                        recoveryDialog.close()
                }
            }
        }
        // Al descartar (o al cerrar con Esc, que conserva la copia para la próxima vez) se abre el archivo.
        onClosed: {
            if (pendingFile.toString() === "")
                return
            const file = pendingFile
            pendingFile = ""
            project.importFiles([file])
        }
    }

    ExportDialog {
        id: exportDialog
        project: project
        onDone: (message, isError) => {
            notices.add(message, isError)
            window.callUser()
        }
    }
    MissingFilesDialog { id: missingDialog; project: project }
    ProjectSettingsDialog { id: settingsDialog; project: project }
    EasingDialog { id: easingDialog; project: project }
    Connections {
        target: project
        function onKeyCurveRequested(target) { easingDialog.open_(target) }
    }
    SubtitlesDialog { id: subtitlesDialog; ai: ai }
    ModelsDialog { id: modelsDialog; ai: ai }
    SilenceDialog { id: silenceDialog; ai: ai }
    DuckDialog { id: duckDialog; ai: ai }
    VoiceoverDialog { id: voiceoverDialog; project: project }
    MontageDialog { id: montageDialog; project: project; ai: ai }
    ShortsDialog { id: shortsDialog; project: project; ai: ai }
    RecordDialog {
        id: recordDialog
        project: project
        onRegionRequested: (monitor) => {
            recordDialog.visible = false
            window.hide()
            regionPicker.choose(monitor)
        }
    }
    RegionPicker {
        id: regionPicker
        onPicked: (region) => recordDialog.pickedRegion = region
        onDone: {
            window.show()
            recordDialog.reopen()
        }
    }
    RecordBar {
        project: project
        onAnnotateRequested: annotations.toggle()
        onTeleprompterRequested: teleprompter.open()
    }
    AnnotationTools { id: annotations; project: project }
    Teleprompter {
        id: teleprompter
        recorder: project.recorder
        visible: false
        // El atajo global solo mientras está abierto.
        onVisibleChanged: project.recorder.setTeleprompterHotkey(visible)
    }
    Connections {
        target: project.recorder
        function onTeleprompterRequested() { if (teleprompter.visible) teleprompter.toggle() }
    }
    Connections {
        target: project.recorder
        // Minimizada mientras se graba, y de vuelta al terminar.
        property bool minimized: false
        function onStateChanged() {
            if (project.recorder.state === "countdown" || project.recorder.state === "preparing") {
                if (recordDialog.minimizeWhileRecording && !minimized) {
                    minimized = true
                    window.showMinimized()
                }
            } else if (project.recorder.state === "idle" && minimized) {
                minimized = false
                window.showNormal()
                window.requestActivate()
            }
        }
    }
    TtsDialog { id: ttsDialog; ai: ai }
    Connections { target: ai; function onVoiceLearned(id) { ttsDialog.chooseVoice(id); ttsDialog.open() } }
    ImagesDialog { id: imagesDialog; ai: ai; project: project }
    MusicDialog { id: musicDialog; ai: ai; project: project }
    SoundDialog { id: soundDialog; ai: ai; project: project }
    AssistantController {
        id: assistant
        project: project
        ai: ai
        onSubtitlesRequested: { subtitlesDialog.createTrack = true; subtitlesDialog.open() }
    }
    StoryController { id: story; project: project; ai: ai }
    StoryDialog { id: storyDialog; story: story; ai: ai; project: project }
    CoverController {
        id: cover
        project: project
        onErrorOccurred: (message) => window.showError(message)
        onSaved: (path) => window.tell(qsTr("Miniatura guardada en «%1».").arg(path.replace(/\//g, "\\")), false)
    }
    CoverDialog {
        id: coverDialog
        cover: cover
        project: project
        suggestedText: story.title !== "" ? story.title : String(project.fileUrl) !== "" ? project.projectName : ""
        onImagesRequested: imagesDialog.openFor(false)
    }
    AssistantPanel { id: assistantPanel; assistant: assistant; project: project }
    TranslateDialog { id: translateDialog; ai: ai }
    SpellingDialog { id: spellingDialog; ai: ai }
    FileDialog {
        id: srtImportDialog
        title: qsTr("Importar subtítulos")
        nameFilters: [qsTr("Subtítulos SubRip") + " (*.srt)", qsTr("Todos los archivos") + " (*)"]
        onAccepted: ai.importSrt(selectedFile)
    }
    ShortcutsDialog {
        id: shortcutsDialog
        keys: keys
    }
    NameDialog {
        id: projectTemplateDialog
        title: qsTr("Guardar como plantilla de proyecto")
        label: qsTr("Nombre de la plantilla. Guarda la configuración, las pistas, los títulos, los marcadores y los medios del proyecto (con el mismo nombre se sustituye).")
        initialName: project.projectName
        onNamed: (name) => project.saveProjectTemplate(name)
    }
    FileDialog {
        id: frameDialog
        title: qsTr("Guardar fotograma como imagen")
        fileMode: FileDialog.SaveFile
        defaultSuffix: "png"
        nameFilters: [qsTr("Imagen PNG") + " (*.png)", qsTr("Imagen JPEG") + " (*.jpg *.jpeg)"]
        onAccepted: project.saveFrame(selectedFile)
    }
    FileDialog {
        id: otioImportDialog
        title: qsTr("Importar línea de tiempo")
        nameFilters: [qsTr("OpenTimelineIO") + " (*.otio)"]
        onAccepted: project.importOtio(selectedFile)
    }
    FileDialog {
        id: otioExportDialog
        title: qsTr("Exportar línea de tiempo")
        fileMode: FileDialog.SaveFile
        defaultSuffix: "otio"
        nameFilters: [qsTr("OpenTimelineIO") + " (*.otio)"]
        onAccepted: project.exportOtio(selectedFile)
    }
    FileDialog {
        id: srtExportDialog
        title: qsTr("Exportar subtítulos")
        fileMode: FileDialog.SaveFile
        defaultSuffix: "srt"
        nameFilters: [qsTr("Subtítulos SubRip") + " (*.srt)"]
        onAccepted: ai.exportSrt(selectedFile)
    }

    AiStatus {
        ai: ai
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        anchors.margins: 16
    }

    Dialog {
        id: aboutDialog
        title: qsTr("Acerca de Nova MovixStudio")
        modal: true
        anchors.centerIn: parent
        width: 480
        standardButtons: Dialog.Close

        ColumnLayout {
            anchors.fill: parent
            spacing: 10
            RowLayout {
                spacing: 14
                Image { source: "qrc:/qt/qml/MovixStudio/icons/logo.svg"; sourceSize: Qt.size(48, 48) }
                ColumnLayout {
                    spacing: 2
                    Text { text: "Nova MovixStudio"; color: Theme.text; font.pixelSize: 20; font.bold: true }
                    Text { text: qsTr("Versión %1").arg(Qt.application.version); color: Theme.textMuted }
                }
            }
            Text {
                Layout.fillWidth: true
                wrapMode: Text.WordWrap
                color: Theme.text
                text: qsTr("Editor de video libre y de código abierto, sin suscripciones ni marcas de agua: edición multipista con keyframes, títulos, transiciones, corrección de color, composición, efectos OpenFX e IA local de audio, texto y video.")
            }
            Text {
                Layout.fillWidth: true
                wrapMode: Text.WordWrap
                color: Theme.textMuted
                font.pixelSize: Theme.fontSmall + 1
                text: qsTr("Distribuido bajo la Licencia Pública General de GNU, versión 3 o posterior. Usa Qt (LGPLv3), FFmpeg (GPL), miniaudio (dominio público), OpenColorIO (BSD), whisper.cpp (MIT), ONNX Runtime (MIT), eSpeak NG (GPLv3) y SentencePiece (Apache 2.0). Los modelos de IA se descargan aparte, cada uno con su licencia.")
            }
            AceMusicLink { phrase: qsTr("Crear música usa el modelo ACE Music v1 Flash, de %1.") }
        }
    }
}
