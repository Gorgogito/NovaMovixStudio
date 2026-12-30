import QtQuick
import QtQuick.Controls
import MovixStudio

// Entrada del menú IA. Si no se puede usar ahora, dice por qué a la derecha (donde van los atajos).
MenuItem {
    required property AiController ai
    required property ProjectController project
    required property string label
    property bool needsClip: false     // actúa sobre los clips seleccionados
    property bool needsContent: false  // actúa sobre toda la línea de tiempo

    readonly property string reason: ai.busy ? qsTr("espera a la tarea en curso")
                                     : needsClip && project.selection.length === 0 ? qsTr("selecciona un clip")
                                     : needsContent && project.durationFrames <= 0 ? qsTr("la línea de tiempo está vacía") : ""
    enabled: reason === ""
    text: reason === "" ? label : label + "\t" + reason
}
