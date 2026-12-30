import QtQuick
import QtQuick.Layouts
import MovixStudio

// Mención al modelo de música que pide su licencia: «ACE Music» con enlace a su web, siempre visible
// donde se crea la música y en «Acerca de». `phrase` lleva %1 donde va el nombre.
Text {
    id: link
    required property string phrase
    text: phrase.arg("<a href=\"https://acemusic.ai\">ACE Music</a>")
    Layout.fillWidth: true
    wrapMode: Text.WordWrap
    textFormat: Text.StyledText
    color: Theme.textMuted
    linkColor: Theme.accentHover
    font.pixelSize: Theme.fontSmall + 1
    onLinkActivated: url => Qt.openUrlExternally(url)
    HoverHandler { cursorShape: link.hoveredLink ? Qt.PointingHandCursor : Qt.ArrowCursor }
}
