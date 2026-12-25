import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material

// Parts of this follow Plain's EditorView (MIT, David Heinemeier Hansson).
//
// The code, its line numbers, and a line under what Lean has a word about.
Item {
    id: pane

    readonly property alias code: area
    property int firstLine: 1
    property int lastLine: 1
    readonly property int currentLine: lineAt(area.cursorPosition, area.length)

    // What Lean marks in the lines on screen, read again as either changes.
    property int revision: 0
    readonly property var marks: marksIn(firstLine, lastLine, revision)
    function marksIn(first, last, follow) { return backend.marks(first, last) }

    // These ask C++ and the text's layout, which tell no binding when they
    // change: what a binding should follow is passed as `follow`.
    function lineAt(position, follow) { return backend.lineOf(position) }
    function lineDigits(follow) { return String(backend.lineCount()).length }
    function rectAt(position, follow) { return area.positionToRectangle(position) }

    function severityColor(severity) {
        return severity === 1 ? theme.colors.red : severity === 2 ? theme.colors.yellow : theme.colors.blue
    }

    // Keys that reached the other pane belong here.
    function typeText(text) {
        area.forceActiveFocus()
        area.remove(area.selectionStart, area.selectionEnd)
        area.insert(area.cursorPosition, text)
    }

    function goTo(position) {
        if (position < 0)
            return
        area.cursorPosition = position
        area.forceActiveFocus()
    }

    // Another version of the text, keeping the cursor about where it was.
    function replaceText(text) {
        const position = area.cursorPosition
        backend.replace(text)
        area.cursorPosition = Math.min(position, area.length)
    }

    // A screenful up (-1) or down (1).
    function page(direction, select) {
        const from = area.cursorRectangle
        const y = from.y + from.height / 2 + direction * Math.max(from.height, flick.height - 2 * from.height)
        const position = y < 0 ? 0 : y > area.contentHeight + area.topPadding ? area.length : area.positionAt(from.x, y)
        if (select)
            area.moveCursorSelection(position)
        else
            area.cursorPosition = position
    }

    function updateLines() {
        firstLine = backend.lineOf(area.positionAt(0, flick.contentY))
        lastLine = backend.lineOf(area.positionAt(0, flick.contentY + flick.height))
    }

    // Code reads left to right in every language.
    LayoutMirroring.enabled: false
    LayoutMirroring.childrenInherit: true

    Component.onCompleted: {
        backend.attach(area.textDocument)
        area.text = backend.load()
        backend.opened()
        area.cursorPosition = backend.firstPosition()
        updateLines()
        area.forceActiveFocus()
    }

    Connections {
        target: backend
        function onCursorMoved(position) { area.cursorPosition = position }
        function onMessagesChanged() { pane.revision++ }
        function onFileChanged(text) { pane.replaceText(text) }
    }

    FontMetrics {
        id: metrics
        font: area.font
    }

    Item {
        id: gutter
        anchors.top: parent.top
        anchors.bottom: parent.bottom
        anchors.left: parent.left
        width: Math.max(2, lineDigits(area.length)) * metrics.averageCharacterWidth + 30
        clip: true

        Repeater {
            model: Math.ceil(flick.height / Math.max(1, metrics.height)) + 2
            delegate: Text {
                required property int index
                readonly property int line: pane.firstLine + index
                visible: line <= pane.lastLine
                y: visible ? pane.rectAt(backend.positionOfLine(line), [area.contentHeight, area.length]).y - flick.contentY : 0
                anchors.right: parent.right
                anchors.rightMargin: 14
                text: line
                font: area.font
                color: line === pane.currentLine ? theme.foreground : theme.secondary
            }
        }

        Repeater {
            objectName: "gutterMarks"
            model: pane.marks.length
            delegate: Rectangle {
                required property int index
                readonly property var mark: pane.marks[index] || { start: 0, end: 0, severity: 4 }
                x: 4
                y: pane.rectAt(mark.start, area.contentHeight).y - flick.contentY
                width: 3
                height: metrics.height
                color: pane.severityColor(mark.severity)
            }
        }
    }

    Flickable {
        id: flick
        objectName: "editorFlick"
        anchors.top: parent.top
        anchors.bottom: parent.bottom
        anchors.left: gutter.right
        anchors.right: parent.right
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        contentWidth: area.implicitWidth
        contentHeight: area.implicitHeight
        onContentYChanged: pane.updateLines()
        onHeightChanged: pane.updateLines()

        ScrollBar.vertical: ScrollBar {}
        ScrollBar.horizontal: ScrollBar {}

        TextArea.flickable: TextArea {
            id: area
            objectName: "editor"
            textFormat: TextEdit.PlainText
            wrapMode: TextEdit.NoWrap
            horizontalAlignment: TextEdit.AlignLeft
            persistentSelection: true
            selectByMouse: true
            font.family: "monospace"
            font.pixelSize: theme.textSize + 3
            color: theme.foreground
            selectionColor: Qt.alpha(theme.accent, 0.35)
            selectedTextColor: theme.foreground
            leftPadding: 4
            rightPadding: 24
            topPadding: 16
            bottomPadding: 16
            background: Rectangle { color: "transparent" }

            onCursorPositionChanged: backend.setCursor(cursorPosition)
            onTextChanged: { backend.leftToRight(textDocument); pane.revision++ }
            onContentHeightChanged: pane.updateLines()
            // After a long line, back to where the lines begin once the cursor fits there.
            onCursorRectangleChanged: {
                if (flick.contentX > 0 && cursorRectangle.x + cursorRectangle.width + rightPadding <= flick.width)
                    flick.contentX = 0
            }

            Repeater {
                objectName: "underlines"
                model: pane.marks.length
                delegate: Rectangle {
                    required property int index
                    readonly property var mark: pane.marks[index] || { start: 0, end: 0, severity: 4 }
                    readonly property rect from: pane.rectAt(mark.start, [area.contentHeight, area.contentWidth])
                    readonly property rect to: pane.rectAt(mark.end, [area.contentHeight, area.contentWidth])
                    x: from.x
                    y: from.y + from.height - 1
                    width: Math.max(metrics.averageCharacterWidth, to.x - from.x)
                    height: 2
                    color: pane.severityColor(mark.severity)
                }
            }

            Keys.onPressed: function(event) {
                // An input method that is composing has its own use for these.
                if (area.inputMethodComposing || event.modifiers & (Qt.ControlModifier | Qt.AltModifier | Qt.MetaModifier))
                    return
                let position = -1
                if (event.key === Qt.Key_Return || event.key === Qt.Key_Enter)
                    position = backend.newline(area.selectionStart, area.selectionEnd)
                else if (event.key === Qt.Key_Tab)
                    position = backend.tab(area.selectionStart, area.selectionEnd)
                else if (event.key === Qt.Key_Backtab)
                    backend.outdent(area.selectionStart, area.selectionEnd)
                else if (event.key === Qt.Key_PageUp || event.key === Qt.Key_PageDown)
                    pane.page(event.key === Qt.Key_PageUp ? -1 : 1, event.modifiers & Qt.ShiftModifier)
                else if (event.key === Qt.Key_Backspace && backend.backspace(area.selectionStart, area.selectionEnd))
                    position = -1
                else
                    return
                event.accepted = true
                if (position >= 0)
                    area.cursorPosition = position
            }
        }
    }
}
