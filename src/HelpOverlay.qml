import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

Popup {
    id: help
    objectName: "help"
    anchors.centerIn: Overlay.overlay
    modal: true
    focus: true
    padding: 24
    background: Rectangle {
        color: theme.background
        border.color: theme.colors.selection
        radius: theme.radius
    }

    ColumnLayout {
        spacing: 9
        // A popup is not an Item and doesn't inherit the window's mirroring.
        LayoutMirroring.enabled: Qt.application.layoutDirection === Qt.RightToLeft
        LayoutMirroring.childrenInherit: true

        Repeater {
            model: [
                { keys: "\\to  \\forall  \\N", action: qsTr("Write →, ∀ and ℕ by name") },
                { keys: "Tab", action: qsTr("Finish a symbol, or indent") },
                { keys: "F8", action: qsTr("Next message") },
                { keys: "Shift+F8", action: qsTr("Previous message") },
                { keys: "Ctrl+/", action: qsTr("Comment or uncomment") },
                { keys: "Ctrl+Z", action: qsTr("Undo") },
                { keys: "Ctrl+Shift+Z", action: qsTr("Redo") },
                { keys: "Ctrl+R", action: qsTr("Start Lean again") },
                { keys: "F1", action: qsTr("Show or hide the shortcuts") },
                { keys: "Ctrl+Q", action: qsTr("Quit") }
            ]
            delegate: RowLayout {
                required property var modelData
                spacing: 24
                Label {
                    Layout.preferredWidth: theme.textSize * 12
                    text: modelData.keys
                    color: theme.accent
                    font.bold: true
                    font.pixelSize: theme.textSize + 1
                    horizontalAlignment: Text.AlignLeft
                }
                Label {
                    text: modelData.action
                    font.pixelSize: theme.textSize + 1
                }
            }
        }
    }
}
