import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

// Finds text in the editor, which selects the match as it is typed. Symbols
// can be written by name here as well.
Rectangle {
    id: bar
    required property TextEdit code
    // Where the search began, which typing more of the word keeps to.
    property int from: 0
    property int count: 0
    property int index: 0
    readonly property bool typing: field.activeFocus
    readonly property string sought: field.text.split("\n")[0]

    onSoughtChanged: if (visible) look(from, 0)

    visible: false
    implicitHeight: row.implicitHeight + 12
    color: theme.colors.lighter_background || Qt.alpha(theme.foreground, 0.06)

    function open() {
        const selected = code.selectedText
        from = code.selectionStart
        visible = true
        if (selected !== "" && !/[\n\u2029]/.test(selected))
            field.text = selected
        field.forceActiveFocus()
        field.selectAll()
        look(from, 0)
    }

    function close() {
        visible = false
        code.forceActiveFocus()
    }

    function look(position, direction) {
        const match = backend.find(sought, position, direction)
        count = match.count
        index = match.index || 0
        if (count > 0)
            code.select(match.start, match.end)
    }

    function step(direction) {
        // A symbol finished here is a new search, which has found its first.
        const before = sought
        backend.finishFind()
        if (sought === "" || sought !== before)
            return
        look(code.selectionStart, direction)
        from = code.selectionStart
    }

    RowLayout {
        id: row
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.verticalCenter: parent.verticalCenter
        anchors.leftMargin: 16
        anchors.rightMargin: 16
        spacing: 12

        Label {
            text: qsTr("Find")
            color: theme.secondary
            font.pixelSize: theme.textSize + 1
        }
        // A one-line TextEdit, since a TextField has no document for the
        // symbols to be written in.
        TextEdit {
            id: field
            objectName: "findField"
            Layout.fillWidth: true
            Layout.preferredHeight: metrics.height
            clip: true
            LayoutMirroring.enabled: false
            horizontalAlignment: TextEdit.AlignLeft
            textFormat: TextEdit.PlainText
            wrapMode: TextEdit.NoWrap
            selectByMouse: true
            font.family: "monospace"
            font.pixelSize: theme.textSize + 2
            color: theme.foreground
            selectionColor: Qt.alpha(theme.accent, 0.35)
            selectedTextColor: theme.foreground
            Component.onCompleted: backend.attachFind(textDocument)
            onCursorPositionChanged: backend.setFindCursor(cursorPosition)
            onTextChanged: backend.leftToRight(textDocument)
            Keys.onPressed: event => {
                if (event.key === Qt.Key_Return || event.key === Qt.Key_Enter)
                    bar.step(event.modifiers & Qt.ShiftModifier ? -1 : 1)
                else if (event.key === Qt.Key_Tab)
                    backend.finishFind()
                else
                    return
                event.accepted = true
            }
            FontMetrics {
                id: metrics
                font: field.font
            }
        }
        Label {
            objectName: "findCount"
            visible: bar.sought !== ""
            text: bar.count > 0 ? qsTr("%1 of %2").arg(bar.index.toLocaleString(Qt.locale(), "f", 0)).arg(bar.count.toLocaleString(Qt.locale(), "f", 0))
                                : qsTr("No matches")
            color: bar.count > 0 ? theme.secondary : theme.colors.red
            font.pixelSize: theme.textSize
        }
    }
}
