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
    function rectAt(position, follow) { return area.positionToRectangle(Math.min(position, area.length)) }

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

    // A place in the text as it is in the pane.
    function boxAt(position, follow) {
        const box = area.positionToRectangle(Math.min(position, area.length))
        return Qt.rect(flick.x + box.x - flick.contentX, box.y - flick.contentY, box.width, box.height)
    }

    function takeName(index) {
        const position = backend.names.take(index)
        if (position >= 0)
            area.cursorPosition = position
        area.forceActiveFocus()
    }
    function askNames() {
        dropInfo()
        backend.askNames()
    }

    // What a name is: asked with a key at the cursor, or by resting the mouse on it.
    // It may take Lean a while, and by then not be wanted any more.
    property bool infoAsked: false
    property bool infoWanted: false
    function askInfo(position, asked) {
        infoAsked = asked
        infoWanted = true
        backend.askInfo(position)
    }
    // The mouse moved on, perhaps to the card itself.
    function leaveInfo() {
        if (!infoAsked)
            infoWanted = false
        rest.restart()
    }
    function dropInfo() {
        info.visible = false
        infoWanted = false
    }
    readonly property bool infoOpen: info.visible
    function toggleInfo() {
        if (info.visible) {
            dropInfo()
            return
        }
        backend.names.close()
        askInfo(area.cursorPosition, true)
    }
    function scrollInfo(direction) { info.scroll(direction) }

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
        function onInformed(code, prose, position) {
            const nothing = code === "" && prose === ""
            if (!pane.infoWanted || nothing && !pane.infoAsked || backend.names.open)
                return
            info.at = nothing ? area.cursorPosition : position
            info.show(code, nothing ? qsTr("Nothing to show here.") : prose)
        }
    }

    Connections {
        target: backend.names
        function onChanged() { if (backend.names.open) pane.dropInfo() }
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
        // A mouse selects; the wheel, the bars and a finger scroll.
        acceptedButtons: Qt.NoButton
        contentWidth: area.width
        contentHeight: area.height
        onContentYChanged: {
            pane.updateLines()
            pane.dropInfo()
            // Scrolled out of sight, the word has no names to pick from.
            if (backend.names.open) {
                const word = pane.boxAt(backend.names.start)
                if (word.y < 0 || word.y + word.height > height)
                    backend.names.close()
            }
        }
        // A cursor that was on screen stays there when the pane changes size.
        property real lastHeight: 0
        property real lastWidth: 0
        function fit() {
            const box = area.cursorRectangle
            const shown = box.y >= contentY && box.y < contentY + lastHeight && box.x >= contentX && box.x < contentX + lastWidth
            lastHeight = height
            lastWidth = width
            if (shown)
                reveal()
        }
        onWidthChanged: fit()
        onHeightChanged: { fit(); pane.updateLines() }

        ScrollBar.vertical: ScrollBar {}
        ScrollBar.horizontal: ScrollBar {}

        // Keeps the cursor on screen, and after a long line goes back to where
        // the lines begin once it fits there.
        function reveal() {
            const box = area.cursorRectangle
            const right = box.x + box.width + area.rightPadding, bottom = box.y + box.height + area.bottomPadding
            if (right <= width)
                contentX = 0
            else if (box.x - area.leftPadding < contentX)
                contentX = box.x - area.leftPadding
            else if (right > contentX + width)
                contentX = right - width
            if (box.y - area.topPadding < contentY)
                contentY = Math.max(0, box.y - area.topPadding)
            else if (bottom > contentY + height)
                contentY = bottom - height
        }

        // Not TextArea.flickable, which makes the area as wide as the longest
        // line: another width lays the whole text out again, so that line grows
        // it by a step at a time rather than by the letter.
        TextArea {
            id: area
            readonly property int step: 40 * Math.ceil(metrics.averageCharacterWidth)
            width: Math.max(flick.width, Math.ceil(implicitWidth / step) * step)
            height: Math.max(flick.height, implicitHeight)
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

            onCursorPositionChanged: { pane.dropInfo(); backend.setCursor(cursorPosition) }
            onTextChanged: { pane.dropInfo(); backend.leftToRight(textDocument); pane.revision++ }
            // A click has its own business, such as the menu.
            onPressed: { rest.stop(); pane.dropInfo() }
            onActiveFocusChanged: if (!activeFocus) { backend.names.close(); pane.dropInfo() }
            onSelectedTextChanged: if (selectedText !== "") backend.names.close()

            HoverHandler {
                id: mouse
                property var last: null
                // The text moves under a mouse that rests, too.
                onPointChanged: {
                    if (!hovered)
                        return
                    // Where it is first seen isn't a move: the window may have
                    // opened under it.
                    const before = last, now = Qt.point(point.scenePosition.x, point.scenePosition.y)
                    last = now
                    if (!before || now.x === before.x && now.y === before.y)
                        return
                    pane.leaveInfo()
                }
                onHoveredChanged: if (!hovered) { last = null; pane.leaveInfo() }
            }
            Timer {
                id: rest
                interval: 500
                onTriggered: {
                    if (info.hovered || info.visible && pane.infoAsked)
                        return
                    if (pane.infoWanted && pane.infoAsked)
                        return
                    pane.dropInfo()
                    const at = mouse.point.position, position = area.positionAt(at.x, at.y), box = area.positionToRectangle(position)
                    if (!mouse.hovered || mouse.point.pressedButtons || backend.names.open || area.selectedText !== ""
                            || at.y > box.y + box.height || Math.abs(at.x - box.x) > metrics.averageCharacterWidth)
                        return
                    // The letter it is on, rather than the nearest gap between two.
                    pane.askInfo(position > 0 && at.x < box.x ? position - 1 : position, false)
                }
            }
            onContentHeightChanged: pane.updateLines()
            onCursorRectangleChanged: flick.reveal()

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
                const names = backend.names
                names.settle()
                if (names.open && (event.key === Qt.Key_Up || event.key === Qt.Key_Down) && !(event.modifiers & Qt.ShiftModifier))
                    names.move(event.key === Qt.Key_Up ? -1 : 1)
                else if (names.open && (event.key === Qt.Key_PageUp || event.key === Qt.Key_PageDown) && !(event.modifiers & Qt.ShiftModifier))
                    names.move(event.key === Qt.Key_PageUp ? -7 : 7)
                // Return ends the line, unless the user went to a name.
                else if (names.open && (event.key === Qt.Key_Tab || (names.chosen() && (event.key === Qt.Key_Return || event.key === Qt.Key_Enter))))
                    position = names.take(names.index)
                else if (event.key === Qt.Key_Escape) {
                    names.dismiss()
                    pane.dropInfo()
                } else if (event.key === Qt.Key_Return || event.key === Qt.Key_Enter)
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

    InfoCard {
        id: info
        objectName: "info"
        property int at: 0
        word: pane.boxAt(at, [area.contentHeight, flick.contentX, flick.contentY, visible])
    }
    NameList {
        objectName: "names"
        word: pane.boxAt(Math.max(0, backend.names.start), [area.contentHeight, flick.contentX, flick.contentY, visible])
        onTaken: index => pane.takeName(index)
    }
}
