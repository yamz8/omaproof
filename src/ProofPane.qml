import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

// What Lean says: the goals at the cursor, the type it expects there, and
// its messages about the whole text.
Item {
    id: pane

    property int currentLine: 1
    signal messageChosen(int position)
    signal suggestionChosen(int row, int suggestion)
    signal typed(string text)
    signal clicked()

    // The messages follow the cursor, to the first about its line.
    function follow() {
        const row = backend.messageOn(currentLine)
        if (row >= 0)
            showMessage(row)
    }
    onCurrentLineChanged: follow()
    Connections {
        target: backend
        function onMessagesChanged() { pane.follow() }
    }

    function showMessage(row) { messages.positionViewAtIndex(row, ListView.Contain) }
    function scrollGoals(direction) {
        const view = goalsView
        view.contentY = Math.max(0, Math.min(view.contentHeight - view.height, view.contentY + direction * view.height / 2))
    }

    function severityColor(severity) {
        return severity === 1 ? theme.colors.red : severity === 2 ? theme.colors.yellow : theme.colors.blue
    }

    // Lean's mark for a name that can't be written, ✝, as text rather than as
    // the picture some fonts have for it.
    function plainMarks(text) { return text.replace(/✝(?!\uFE0E)/g, "✝\uFE0E") }

    // A goal as Lean prints it, with its name quiet and what's to prove in the accent.
    function goalHtml(goal) {
        const escaped = plainMarks(goal).replace(/&/g, "&amp;").replace(/</g, "&lt;").replace(/>/g, "&gt;")
        let conclusion = false
        const lines = escaped.split("\n").map(line => {
            conclusion = conclusion || line.startsWith("⊢")
            if (conclusion)
                return "<span style=\"color:" + theme.accent + "\">" + line + "</span>"
            return line.startsWith("case ") ? "<span style=\"color:" + theme.secondary + "\">" + line + "</span>" : line
        })
        return "<p style=\"white-space:pre-wrap;margin:0\">" + lines.join("<br/>") + "</p>"
    }

    // Goals that an error lists as unsolved are not said twice, when they are
    // the ones above.
    function brief(message, goals) {
        const words = text => text.split(/\s+/).filter(word => word !== "").join(" ")
        const title = "unsolved goals"
        return goals.length > 0 && message.startsWith(title + "\n") && words(message.slice(title.length)) === words(goals.join("\n")) ? title : message
    }

    component Heading: Label {
        Layout.fillWidth: true
        font.pixelSize: theme.textSize
        font.bold: true
        color: theme.secondary
        horizontalAlignment: Text.AlignLeft
        elide: Text.ElideRight
    }

    // Text to select and copy. A plain click is reported instead, and what is
    // typed goes on to the editor rather than nowhere.
    component Code: TextEdit {
        id: code
        signal tapped()
        Layout.fillWidth: true
        readOnly: true
        selectByMouse: true
        activeFocusOnPress: true
        wrapMode: TextEdit.Wrap
        horizontalAlignment: TextEdit.AlignLeft
        LayoutMirroring.enabled: false
        font.family: "monospace"
        font.pixelSize: theme.textSize + 2
        color: theme.foreground
        selectionColor: Qt.alpha(theme.accent, 0.35)
        selectedTextColor: theme.foreground
        onTextChanged: backend.leftToRight(textDocument)
        Component.onCompleted: backend.leftToRight(textDocument)
        TapHandler {
            gesturePolicy: TapHandler.DragThreshold
            onTapped: if (code.selectedText === "") code.tapped()
        }
        Keys.onPressed: event => {
            const control = event.modifiers & (Qt.ControlModifier | Qt.AltModifier | Qt.MetaModifier)
            if (!control && event.text !== "" && event.text >= " " && event.key !== Qt.Key_Delete) {
                pane.typed(event.text)
                event.accepted = true
            }
        }
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 0

        // The goals take what they need, and leave the messages some room.
        Flickable {
            id: goalsView
            objectName: "goalsView"
            Layout.fillWidth: true
            Layout.preferredHeight: Math.min(goalsColumn.implicitHeight + 36, pane.height * (messages.count > 0 ? 0.6 : 1))
            contentWidth: width
            contentHeight: goalsColumn.implicitHeight + 36
            boundsBehavior: Flickable.StopAtBounds
            ScrollBar.vertical: ScrollBar {}
            clip: true

            ColumnLayout {
                id: goalsColumn
                x: 20
                y: 16
                width: goalsView.width - 40
                spacing: 10
                // Goals of an earlier text or place, until Lean has these.
                opacity: backend.waiting && (backend.goals.length > 0 || backend.expected !== "") ? 0.4 : 1

                Heading {
                    objectName: "goalsHeading"
                    text: backend.goals.length > 0 ? qsTr("%Ln goals", "", backend.goals.length) : qsTr("Goals")
                }
                Label {
                    objectName: "noGoals"
                    Layout.fillWidth: true
                    visible: backend.goals.length === 0
                    text: backend.waiting ? qsTr("Checking…") : backend.inProof ? qsTr("No goals left here.") : qsTr("The cursor isn't in a tactic proof.")
                    color: backend.inProof && !backend.waiting ? theme.foreground : theme.secondary
                    font.pixelSize: theme.textSize + 2
                    horizontalAlignment: Text.AlignLeft
                    wrapMode: Text.Wrap
                }
                Repeater {
                    objectName: "goals"
                    model: backend.goals
                    delegate: Rectangle {
                        required property string modelData
                        Layout.fillWidth: true
                        implicitHeight: goalText.implicitHeight + 24
                        color: theme.colors.lighter_background || Qt.alpha(theme.foreground, 0.06)
                        radius: theme.radius
                        Code {
                            id: goalText
                            objectName: "goal"
                            anchors.left: parent.left
                            anchors.right: parent.right
                            anchors.top: parent.top
                            anchors.margins: 12
                            textFormat: TextEdit.RichText
                            text: pane.goalHtml(parent.modelData)
                            onTapped: pane.clicked()
                        }
                    }
                }

                Heading {
                    Layout.topMargin: 14
                    visible: backend.expected !== ""
                    text: qsTr("Expected type")
                }
                Code {
                    objectName: "expected"
                    visible: backend.expected !== ""
                    textFormat: TextEdit.RichText
                    text: pane.goalHtml(backend.expected)
                    onTapped: pane.clicked()
                }
            }
        }

        Heading {
            Layout.topMargin: 4
            Layout.leftMargin: 20
            Layout.rightMargin: 20
            Layout.bottomMargin: 10
            visible: messages.count > 0
            text: qsTr("Messages")
        }
        ListView {
            id: messages
            objectName: "messages"
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.leftMargin: 20
            Layout.rightMargin: 20
            bottomMargin: 16
            spacing: 10
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            model: backend.messages
            ScrollBar.vertical: ScrollBar {}

            delegate: Rectangle {
                id: card
                required property int start
                required property int line
                required property int severity
                required property string message
                required property int index
                required property var suggestions
                objectName: "message"
                width: ListView.view.width
                implicitHeight: body.implicitHeight + 16
                radius: Math.min(4, theme.radius)
                color: line === pane.currentLine ? Qt.alpha(theme.foreground, 0.08) : "transparent"

                MouseArea {
                    anchors.fill: parent
                    cursorShape: Qt.PointingHandCursor
                    onClicked: pane.messageChosen(card.start)
                }
                Rectangle {
                    id: bar
                    anchors.left: parent.left
                    width: 3
                    height: parent.height
                    color: pane.severityColor(card.severity)
                }
                ColumnLayout {
                    id: body
                    anchors.left: bar.right
                    anchors.right: parent.right
                    anchors.verticalCenter: parent.verticalCenter
                    anchors.leftMargin: 10
                    anchors.rightMargin: 10
                    spacing: 2
                    Label {
                        Layout.fillWidth: true
                        text: (card.severity === 1 ? qsTr("Error on line %1")
                             : card.severity === 2 ? qsTr("Warning on line %1")
                             : qsTr("Line %1")).arg(card.line)
                        color: pane.severityColor(card.severity)
                        font.pixelSize: theme.textSize
                        horizontalAlignment: Text.AlignLeft
                    }
                    Code {
                        objectName: "messageText"
                        textFormat: TextEdit.PlainText
                        text: pane.plainMarks(pane.brief(card.message, backend.goals))
                        onTapped: pane.messageChosen(card.start)
                    }
                    // One needs no more said than the message does; of several,
                    // each button shows its own.
                    Repeater {
                        model: card.suggestions
                        delegate: PlainButton {
                            required property int index
                            required property string modelData
                            objectName: "useSuggestion"
                            Layout.topMargin: 6
                            Layout.maximumWidth: body.width
                            text: card.suggestions.length === 1 ? qsTr("Use this") : modelData
                            onClicked: pane.suggestionChosen(card.index, index)
                        }
                    }
                }
            }
        }
    }
}
