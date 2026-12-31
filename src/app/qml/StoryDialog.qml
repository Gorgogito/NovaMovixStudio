import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import MovixStudio

// Guion a video: un tema o un texto propio → escenas que se revisan → un montaje editable.
Dialog {
    id: dlg

    required property StoryController story
    required property AiController ai
    required property ProjectController project

    readonly property bool review: story.scenes.length > 0
    readonly property bool ready: story.serverState === "ready"
    // El guion es en español: sin las voces en inglés.
    readonly property var voices: ai.voices.filter(v => v.id !== "af_heart" && v.id !== "am_michael")
    readonly property var voice: voices[voiceCombo.currentIndex] ?? { id: "", own: false, model: "", installed: true }
    readonly property bool missingVoice: voice.own && !voice.installed
    property var media: []
    readonly property var images: ai.imageServer
    readonly property bool canDraw: images.state === "ready"
    readonly property var pictureStyles: story.pictureStyles()
    readonly property var kinds: story.kinds()
    property string imageModel: "" // "" = el cargado
    property var music: []
    readonly property var chosenMusic: music[musicCombo.currentIndex] ?? { prompt: "", id: 0 }
    readonly property var subtitleStyles: [{ id: "", name: qsTr("Sencillo") }].concat(ai.subtitleStyles().filter(s => s.id !== ""))
    readonly property double downloadMB: {
        ai.models // se recalcula al instalar o quitar modelos
        return ai.pendingDownloadMB("whisper-base") + (voice.model && !voice.own ? ai.pendingDownloadMB(voice.model) : 0)
               + (chosenMusic.prompt !== "" ? ai.pendingDownloadMB("ace-music-v1-flash") : 0)
    }

    function clock(seconds) { return Math.floor(seconds / 60) + ":" + String(Math.round(seconds % 60)).padStart(2, "0") }
    function draw(scene) {
        story.createPictures({ scene: scene, style: pictureStyles[styleCombo.currentIndex].id, model: imageModel,
                               megapixels: sizeCombo.currentIndex === 0 ? 0.55 : 1.0 })
    }
    // «carpeta\\modelo.safetensors [hash]» → «modelo»
    function shortName(title) { return title.replace(/^.*[\\/]/, "").replace(/\.\w+( \[\w+\])?$/, "") }
    function refreshLists() {
        media = [{ id: 0, name: qsTr("Solo texto"), path: "" }].concat(story.mediaList("video"))
        const current = chosenMusic.name
        music = [{ name: qsTr("Sin música"), prompt: "", id: 0 }].concat(musicStyles.list.map(s => ({ name: s.name, prompt: s.prompt, id: 0 })))
                    .concat(story.mediaList("audio").map(m => ({ name: qsTr("De tus medios: %1").arg(m.name), prompt: "", id: m.id })))
        const same = music.findIndex(m => m.name === current)
        musicCombo.currentIndex = same >= 0 ? same : 2 // fondo tranquilo para hablar encima
    }

    title: qsTr("Guion a video")
    modal: true
    anchors.centerIn: Overlay.overlay
    width: Math.min(860, parent ? parent.width - 40 : 860)
    height: Math.min(780, parent ? parent.height - 40 : 780)
    closePolicy: Popup.CloseOnEscape
    onAboutToShow: { refreshLists(); story.checkServer(); ai.checkImageServer() }

    MusicStyles { id: musicStyles }
    Connections {
        target: dlg.story
        function onCreated() { dlg.close() }
    }
    Dialog {
        id: discardDialog
        anchors.centerIn: Overlay.overlay
        modal: true
        width: 400
        title: qsTr("Empezar otro guion")
        standardButtons: Dialog.Yes | Dialog.Cancel
        onAccepted: dlg.story.clear()
        Label { width: parent.width; wrapMode: Text.WordWrap; text: qsTr("Se perderán estas escenas. Lo que ya está en la línea de tiempo no cambia.") }
    }

    footer: DialogButtonBox {
        Button {
            visible: dlg.review
            text: dlg.downloadMB > 0 ? qsTr("Descargar y crear") : qsTr("Crear el video")
            highlighted: true
            enabled: dlg.story.ready && !dlg.ai.busy && !dlg.missingVoice
            DialogButtonBox.buttonRole: DialogButtonBox.ActionRole
            onClicked: dlg.story.create({
                voice: dlg.voice.id, speed: speedSlider.value,
                musicStyle: dlg.chosenMusic.prompt, musicMedia: dlg.chosenMusic.id,
                subtitles: subtitlesCheck.checked, subtitleStyle: dlg.subtitleStyles[subtitleCombo.currentIndex].id
            })
        }
        Button { text: qsTr("Cerrar"); DialogButtonBox.buttonRole: DialogButtonBox.RejectRole }
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 10

        // 1. De dónde sale el guion.
        ColumnLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            visible: !dlg.review
            enabled: !dlg.story.busy
            spacing: 8

            Label { text: qsTr("Desde un tema"); font.bold: true }
            RowLayout {
                Layout.fillWidth: true
                spacing: 8
                TextField {
                    id: topicField
                    Layout.fillWidth: true
                    maximumLength: 500
                    placeholderText: qsTr("Por ejemplo: %1").arg(dlg.kinds[kindCombo.currentIndex]?.hint ?? "")
                    Accessible.name: qsTr("Tema del video")
                    onAccepted: if (writeButton.enabled) writeButton.clicked()
                }
                ComboBox {
                    id: kindCombo
                    Layout.preferredWidth: 170
                    model: dlg.kinds
                    textRole: "name"
                    Accessible.name: qsTr("Tipo de video")
                }
                Label { text: qsTr("Segundos") }
                SpinBox { id: secondsBox; from: 15; to: 180; stepSize: 15; value: 60; editable: true }
                Button {
                    id: writeButton
                    text: qsTr("Escribir guion")
                    highlighted: true
                    enabled: dlg.ready && !dlg.ai.busy && topicField.text.trim() !== ""
                    onClicked: dlg.story.write(topicField.text, secondsBox.value, dlg.kinds[kindCombo.currentIndex].id)
                }
            }
            RowLayout {
                Layout.fillWidth: true
                Label {
                    Layout.fillWidth: true
                    wrapMode: Text.WordWrap
                    color: Theme.textMuted
                    font.pixelSize: Theme.fontSmall + 1
                    text: dlg.ready ? qsTr("Lo escribe un modelo de Ollama en esta computadora. Es un borrador: a veces inventa datos, así que revísalo antes de publicarlo.")
                          : dlg.story.serverState === "checking" ? qsTr("Buscando Ollama…") : dlg.story.serverMessage
                }
                ComboBox {
                    visible: dlg.ready && dlg.story.models.length > 1
                    Layout.preferredWidth: 210
                    model: dlg.story.models
                    currentIndex: Math.max(0, dlg.story.models.indexOf(dlg.story.model))
                    Accessible.name: qsTr("Modelo")
                    onActivated: dlg.story.model = currentText
                }
                Button { visible: dlg.story.serverState === "off"; text: qsTr("Comprobar"); onClicked: dlg.story.checkServer() }
            }

            Label { text: qsTr("Desde tu propio texto"); font.bold: true; Layout.topMargin: 10 }
            ScrollView {
                Layout.fillWidth: true
                Layout.fillHeight: true
                TextArea {
                    id: ownText
                    wrapMode: TextArea.Wrap
                    textFormat: TextEdit.PlainText
                    placeholderText: qsTr("Pega aquí lo que quieres que se narre. Se reparte en escenas sin cambiar ni una palabra; una línea en blanco empieza otra escena.")
                    background: Rectangle { color: Theme.surface; border.color: ownText.activeFocus ? Theme.accent : Theme.border; radius: 3 }
                }
            }
            Button {
                Layout.alignment: Qt.AlignRight
                text: qsTr("Repartir en escenas")
                enabled: ownText.text.trim() !== ""
                onClicked: dlg.story.useText(ownText.text)
            }
        }

        // 2. La revisión.
        ColumnLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            visible: dlg.review
            enabled: !dlg.story.busy
            spacing: 8

            RowLayout {
                Layout.fillWidth: true
                TextField {
                    Layout.fillWidth: true
                    text: dlg.story.title
                    maximumLength: 100
                    placeholderText: qsTr("Título")
                    Accessible.name: placeholderText
                    onTextEdited: dlg.story.title = text
                }
                Label { text: qsTr("%n escenas", "", dlg.story.scenes.length) + " · " + qsTr("unos %1").arg(dlg.clock(dlg.story.seconds)); color: Theme.textMuted }
                Button {
                    text: qsTr("Buscar en mis medios")
                    ToolTip.visible: hovered
                    ToolTip.delay: 600
                    ToolTip.text: qsTr("Propone un medio para las escenas que solo tienen texto, por su nombre y sus etiquetas")
                    onClicked: searchResult.found = dlg.story.suggestMedia()
                }
                Button { text: qsTr("Otro guion…"); onClicked: discardDialog.open() }
            }
            Label {
                id: searchResult
                property int found: -1
                Layout.fillWidth: true
                visible: found === 0
                wrapMode: Text.WordWrap
                color: Theme.textMuted
                font.pixelSize: Theme.fontSmall + 1
                text: qsTr("Ningún medio coincide. Ayuda ponerles etiquetas o usar «IA → Imagen y movimiento → Etiquetar los medios por su contenido».")
                Timer { running: searchResult.found === 0; interval: 8000; onTriggered: searchResult.found = -1 }
            }
            Label {
                Layout.fillWidth: true
                visible: dlg.story.written
                wrapMode: Text.WordWrap
                color: Theme.clipSelected
                font.pixelSize: Theme.fontSmall + 1
                text: qsTr("Lo escribió una IA y puede tener errores, aunque suene seguro. Lee todo y comprueba sobre todo las cifras y los nombres marcados.")
            }
            ListView {
                id: sceneList
                Layout.fillWidth: true
                Layout.fillHeight: true
                clip: true
                spacing: 8
                cacheBuffer: 4000
                // Al mover o quitar una escena la lista se rehace: se queda donde estaba.
                Connections {
                    target: dlg.story
                    function onScenesChanged() {
                        const y = sceneList.contentY
                        sceneList.model = dlg.story.scenes
                        sceneList.forceLayout()
                        sceneList.contentY = Math.max(0, Math.min(y, sceneList.contentHeight - sceneList.height))
                    }
                }
                model: dlg.story.scenes
                ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }
                delegate: StoryScene {
                    width: sceneList.width - 14
                    story: dlg.story
                    media: dlg.media
                    count: sceneList.count
                    canDraw: dlg.canDraw && !dlg.ai.busy
                    onDrawRequested: dlg.draw(index)
                }
            }

            RowLayout {
                Layout.fillWidth: true
                spacing: 8
                visible: dlg.canDraw
                Label { text: qsTr("Imágenes") }
                ComboBox { id: styleCombo; Layout.preferredWidth: 150; model: dlg.pictureStyles; textRole: "name"; Accessible.name: qsTr("Estilo de las imágenes") }
                ComboBox {
                    id: imageModelCombo
                    Layout.fillWidth: true
                    model: [dlg.images.current ? qsTr("Modelo cargado: %1").arg(dlg.shortName(dlg.images.current)) : qsTr("Modelo cargado")]
                           .concat((dlg.images.models ?? []).map(dlg.shortName))
                    Accessible.name: qsTr("Modelo de imágenes")
                    onActivated: dlg.imageModel = currentIndex > 0 ? dlg.images.models[currentIndex - 1] : ""
                    onModelChanged: Qt.callLater(restore)
                    function restore() { currentIndex = dlg.imageModel === "" ? 0 : (dlg.images.models ?? []).indexOf(dlg.imageModel) + 1 }
                }
                ComboBox { id: sizeCombo; Layout.preferredWidth: 170; model: [qsTr("Pequeñas (rápido)"), qsTr("Normales")]; Accessible.name: qsTr("Tamaño de las imágenes") }
                Button {
                    text: dlg.story.undrawn === 1 ? qsTr("Crear 1 imagen") : qsTr("Crear %1 imágenes").arg(dlg.story.undrawn)
                    visible: dlg.story.undrawn > 0
                    enabled: !dlg.ai.busy
                    ToolTip.visible: hovered
                    ToolTip.delay: 600
                    ToolTip.text: qsTr("Una para cada escena que solo tiene texto. Cada una puede tardar más de un minuto.")
                    onClicked: dlg.draw(-1)
                }
            }
            RowLayout {
                Layout.fillWidth: true
                visible: dlg.images.state === "off"
                Label {
                    Layout.fillWidth: true
                    wrapMode: Text.WordWrap
                    color: Theme.textMuted
                    font.pixelSize: Theme.fontSmall + 1
                    text: qsTr("Para crear una imagen por escena, abre Stable Diffusion. La dirección se cambia en «Crear imágenes».")
                }
                Button { text: qsTr("Comprobar"); onClicked: dlg.ai.checkImageServer() }
            }

            GridLayout {
                Layout.fillWidth: true
                columns: 4
                columnSpacing: 10
                rowSpacing: 6
                Label { text: qsTr("Voz") }
                ComboBox { id: voiceCombo; Layout.fillWidth: true; model: dlg.voices; textRole: "name"; Accessible.name: qsTr("Voz") }
                Label { text: qsTr("Velocidad"); visible: !dlg.voice.own }
                RowLayout {
                    visible: !dlg.voice.own
                    Slider { id: speedSlider; Layout.fillWidth: true; from: 0.7; to: 1.4; stepSize: 0.05; value: 1.0; Accessible.name: qsTr("Velocidad") }
                    Label { text: speedSlider.value.toLocaleString(Qt.locale(), "f", 2) + "×"; Layout.minimumWidth: 40 }
                }
                Item { visible: dlg.voice.own; Layout.columnSpan: 2; Layout.fillWidth: true }
                Label { text: qsTr("Música") }
                ComboBox { id: musicCombo; Layout.fillWidth: true; model: dlg.music; textRole: "name"; Accessible.name: qsTr("Música") }
                CheckBox { id: subtitlesCheck; text: qsTr("Subtítulos"); checked: true }
                ComboBox { id: subtitleCombo; Layout.fillWidth: true; enabled: subtitlesCheck.checked; model: dlg.subtitleStyles; textRole: "name"; Accessible.name: qsTr("Estilo de los subtítulos") }
            }
            Label {
                Layout.fillWidth: true
                wrapMode: Text.WordWrap
                color: dlg.missingVoice ? Theme.danger : Theme.textMuted
                font.pixelSize: Theme.fontSmall + 1
                text: dlg.missingVoice
                      ? qsTr("Falta el modelo de la voz propia («Chatterbox LatAm»). Elige otra voz o prepáralo con scripts/preparar-voz-imitada.ps1.")
                      : (dlg.project.durationFrames > 0
                         ? qsTr("La línea de tiempo ya tiene contenido: el video irá al final, en un clip compuesto, sin tocar lo demás.")
                         : qsTr("El video se montará en la línea de tiempo, con cada parte en su pista."))
                        + (dlg.voice.own ? " " + qsTr("Avisa a tu público si la voz es generada.") : "")
                        + (dlg.downloadMB > 0 ? " " + qsTr("Se descargarán modelos (%1 MB).").arg(Math.round(dlg.downloadMB)) : "")
            }
            AceMusicLink { visible: dlg.chosenMusic.prompt !== ""; phrase: qsTr("La música se crea con %1 v1 Flash.") }
        }

        Label {
            Layout.fillWidth: true
            visible: text !== ""
            wrapMode: Text.WordWrap
            textFormat: Text.PlainText
            color: Theme.danger
            text: dlg.story.busy ? "" : dlg.story.error
        }
        RowLayout {
            Layout.fillWidth: true
            visible: dlg.story.busy
            Label { text: dlg.story.status; elide: Text.ElideRight; Layout.maximumWidth: 420 }
            ProgressBar { Layout.fillWidth: true; value: Math.max(0, dlg.story.progress); indeterminate: dlg.story.progress < 0 }
            Button { text: qsTr("Cancelar"); flat: true; onClicked: dlg.story.cancel() }
        }
    }
}
