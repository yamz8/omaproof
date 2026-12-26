import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material

// What a name in the code is: its type, and what is written about it.
Rectangle {
    id: card
    property rect word
    property string code
    property string prose
    readonly property bool hovered: hover.hovered

    readonly property real room: Math.max(word.y, parent.height - word.y - word.height) - 12
    readonly property bool below: word.y + word.height + height <= parent.height || word.y < height
    width: Math.min(parent.width - 16, theme.textSize * 44, Math.max(codeText.implicitWidth, proseText.implicitWidth) + 24)
    height: Math.min(texts.implicitHeight + 20, theme.textSize * 24, room)
    x: Math.max(8, Math.min(word.x - 11, parent.width - width - 8))
    y: below ? word.y + word.height + 2 : word.y - height - 2
    visible: false
    color: theme.background
    border.color: theme.colors.selection
    radius: Math.min(4, theme.radius)

    function show(newCode, newProse) {
        code = newCode
        prose = newProse
        view.contentY = 0
        visible = true
    }
    function scroll(direction) {
        view.contentY = Math.max(0, Math.min(view.contentHeight - view.height, view.contentY + direction * view.height / 2))
    }

    HoverHandler { id: hover }
    MouseArea { anchors.fill: parent; onWheel: wheel => wheel.accepted = true }

    Flickable {
        id: view
        anchors.fill: parent
        anchors.margins: 10
        contentWidth: width
        contentHeight: texts.implicitHeight
        boundsBehavior: Flickable.StopAtBounds
        clip: true
        ScrollBar.vertical: ScrollBar {}
        Column {
            id: texts
            width: view.width
            spacing: 8
            Text {
                id: codeText
                objectName: "infoCode"
                visible: text !== ""
                width: parent.width
                text: card.code
                textFormat: Text.PlainText
                font.family: "monospace"
                font.pixelSize: theme.textSize + 2
                color: theme.accent
                wrapMode: Text.Wrap
            }
            Text {
                id: proseText
                objectName: "infoProse"
                visible: text !== ""
                width: parent.width
                text: card.prose
                textFormat: Text.RichText
                font.pixelSize: theme.textSize + 1
                color: theme.foreground
                wrapMode: Text.Wrap
            }
        }
    }
}
