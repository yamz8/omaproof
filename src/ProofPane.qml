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

    function severityColor(severity) {
        return severity === 1 ? theme.colors.red : severity === 2 ? theme.colors.yellow : theme.colors.blue
    }

    // A goal as Lean prints it, with its name quiet and what's to prove in the accent.
    function goalHtml(goal) {
        const escaped = goal.replace(/&/g, "&amp;").replace(/</g, "&lt;").replace(/>/g, "&gt;")
        let conclusion = false
        const lines = escaped.split("\n").map(line => {
            conclusion = conclusion || line.startsWith("⊢")
            if (conclusion)
                return "<span style=\"color:" + theme.accent + "\">" + line + "</span>"
            return line.startsWith("case ") ? "<span style=\"color:" + theme.secondary + "\">" + line + "</span>" : line
        })
        return "<p style=\"white-space:pre-wrap;margin:0\">" + lines.join("<br/>") + "</p>"
    }

    component Heading: Label {
        Layout.fillWidth: true
        font.pixelSize: theme.textSize
        font.bold: true
        color: theme.secondary
        horizontalAlignment: Text.AlignLeft
        elide: Text.ElideRight
    }

    component Code: TextEdit {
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
    }

    ScrollView {
        id: scroll
        anchors.fill: parent
        contentWidth: availableWidth
        clip: true

        ColumnLayout {
            width: scroll.availableWidth
            spacing: 0

            ColumnLayout {
                Layout.fillWidth: true
                Layout.margins: 20
                Layout.topMargin: 16
                spacing: 10

                Heading {
                    objectName: "goalsHeading"
                    text: backend.goals.length > 0 ? qsTr("%Ln goals", "", backend.goals.length) : qsTr("Goals")
                }
                Label {
                    objectName: "noGoals"
                    Layout.fillWidth: true
                    visible: backend.goals.length === 0
                    text: backend.inProof ? qsTr("No goals left here.") : qsTr("The cursor isn't in a tactic proof.")
                    color: backend.inProof ? theme.foreground : theme.secondary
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
                }

                Heading {
                    Layout.topMargin: 14
                    visible: backend.messages.length > 0
                    text: qsTr("Messages")
                }
                Repeater {
                    objectName: "messages"
                    model: backend.messages
                    delegate: Rectangle {
                        id: message
                        required property var modelData
                        objectName: "message"
                        Layout.fillWidth: true
                        implicitHeight: body.implicitHeight + 16
                        radius: Math.min(4, theme.radius)
                        color: modelData.line === pane.currentLine ? Qt.alpha(theme.foreground, 0.08) : "transparent"

                        MouseArea {
                            anchors.fill: parent
                            cursorShape: Qt.PointingHandCursor
                            onClicked: pane.messageChosen(message.modelData.start)
                        }
                        Rectangle {
                            id: bar
                            anchors.left: parent.left
                            width: 3
                            height: parent.height
                            color: pane.severityColor(message.modelData.severity)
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
                                text: (message.modelData.severity === 1 ? qsTr("Error on line %1")
                                     : message.modelData.severity === 2 ? qsTr("Warning on line %1")
                                     : qsTr("Line %1")).arg(message.modelData.line)
                                color: pane.severityColor(message.modelData.severity)
                                font.pixelSize: theme.textSize
                                horizontalAlignment: Text.AlignLeft
                            }
                            Code {
                                textFormat: TextEdit.PlainText
                                text: message.modelData.text
                            }
                        }
                    }
                }
            }
        }
    }
}
