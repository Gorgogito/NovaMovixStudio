import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import MovixStudio

// Catálogo de la biblioteca (títulos, efectos o transiciones): búsqueda, categorías, favoritas y una
// cuadrícula de miniaturas.
ColumnLayout {
    id: browser

    required property ProjectController project
    // [{key, value, name, category, preview, glyph}]; `key` identifica el favorito. Opcionales:
    // mimeKey y mimeValue (si no son los generales), removable (elemento propio) y removeText y
    // removeHint (si no es una plantilla).
    property var items: []
    property string mimeKey
    property string hint
    property string selectedValue    // tarjeta resaltada
    property bool singleClick: false // las tarjetas se activan con un clic
    property int sideMargin: 10
    signal activated(string value)
    signal removeRequested(string value)

    readonly property var favorites: project.favorites
    readonly property var categories: [qsTr("Todas"), qsTr("Favoritas")]
        .concat(items.map(i => i.category).filter((c, n, list) => list.indexOf(c) === n))
    readonly property var found: {
        const q = plain(search.text.trim())
        const index = category.currentIndex
        const wanted = index > 1 ? categories[index] : ""
        return items.filter(i => (index !== 1 || favorites.indexOf(i.key) >= 0)
                                 && (wanted === "" || i.category === wanted)
                                 && (q === "" || plain(i.name + " " + i.category).indexOf(q) >= 0))
    }
    // Sin tildes ni mayúsculas, para buscar.
    function plain(text) { return text.toLowerCase().normalize("NFD").replace(/[̀-ͯ]/g, "") }

    spacing: 8

    Text {
        Layout.margins: browser.sideMargin
        Layout.bottomMargin: 0
        Layout.fillWidth: true
        Layout.preferredWidth: 1 // que ajuste al panel en vez de ensancharlo
        wrapMode: Text.WordWrap
        text: browser.hint
        visible: text !== ""
        color: Theme.textMuted
        font.pixelSize: Theme.fontSmall + 1
    }
    RowLayout {
        Layout.leftMargin: browser.sideMargin
        Layout.rightMargin: browser.sideMargin
        Layout.fillWidth: true
        TextField {
            id: search
            Layout.fillWidth: true
            Layout.preferredWidth: 1
            placeholderText: qsTr("Buscar")
        }
        ComboBox {
            id: category
            Layout.fillWidth: true
            Layout.preferredWidth: 1
            focusPolicy: Qt.NoFocus
            model: browser.categories
        }
    }
    Text {
        Layout.leftMargin: browser.sideMargin
        Layout.rightMargin: browser.sideMargin
        Layout.fillWidth: true
        Layout.preferredWidth: 1
        visible: browser.found.length === 0
        wrapMode: Text.WordWrap
        color: Theme.textMuted
        font.pixelSize: Theme.fontSmall + 1
        text: category.currentIndex === 1 && search.text === ""
              ? qsTr("Aún no hay favoritas: márcalas con la estrella de cada tarjeta.")
              : qsTr("Nada coincide con la búsqueda.")
    }
    GridView {
        id: grid
        Layout.leftMargin: browser.sideMargin
        Layout.rightMargin: 2
        Layout.bottomMargin: 6
        Layout.fillWidth: true
        Layout.fillHeight: true
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        cellWidth: Math.floor((width - 8) / 2)
        cellHeight: Math.round((cellWidth - 16) * 9 / 16) + 36
        model: browser.found
        ScrollBar.vertical: ScrollBar {}
        delegate: Item {
            required property var modelData
            width: grid.cellWidth
            height: grid.cellHeight
            PreviewCard {
                width: parent.width - 8
                label: modelData.name
                preview: modelData.preview
                glyph: modelData.glyph
                mimeKey: modelData.mimeKey ?? browser.mimeKey
                mimeValue: modelData.mimeValue ?? modelData.value
                removable: modelData.removable ?? false
                removeText: modelData.removeText ?? qsTr("Eliminar plantilla")
                removeHint: modelData.removeHint ?? qsTr("%1 (plantilla propia: clic derecho para eliminarla)")
                onRemoveRequested: browser.removeRequested(modelData.value)
                selected: browser.selectedValue !== "" && browser.selectedValue === modelData.value
                singleClick: browser.singleClick
                favoritable: true
                favorite: browser.favorites.indexOf(modelData.key) >= 0
                onFavoriteToggled: browser.project.toggleFavorite(modelData.key)
                onActivated: browser.activated(modelData.value)
            }
        }
    }
}
