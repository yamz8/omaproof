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
    // At once: keys typed while it faded out would be lost.
    exit: Transition {}
    background: Rectangle {
        color: theme.background
        border.color: theme.colors.selection
        radius: theme.radius
    }

    // A modal popup keeps the window's own shortcuts from being heard.
    signal quit()
    Shortcut { sequences: ["F1", "Ctrl+?"]; enabled: help.opened; onActivated: help.close() }
    Shortcut { sequences: ["Ctrl+Q", "Ctrl+W"]; enabled: help.opened; onActivated: help.quit() }

    // Large text in a small window doesn't fit, so the list scrolls.
    contentItem: Flickable {
        id: list
        implicitWidth: help.Overlay.overlay ? Math.min(rows.implicitWidth, help.Overlay.overlay.width - 64) : rows.implicitWidth
        implicitHeight: Math.min(rows.implicitHeight, help.Overlay.overlay ? help.Overlay.overlay.height - 80 : rows.implicitHeight)
        contentWidth: width
        contentHeight: rows.implicitHeight
        boundsBehavior: Flickable.StopAtBounds
        clip: true
        focus: true
        ScrollBar.vertical: ScrollBar {}
        Keys.onUpPressed: contentY = Math.max(0, contentY - 60)
        Keys.onDownPressed: contentY = Math.max(0, Math.min(contentHeight - height, contentY + 60))

        ColumnLayout {
            id: rows
            width: list.width
            spacing: 9
            // A popup is not an Item and doesn't inherit the window's mirroring.
            LayoutMirroring.enabled: Qt.application.layoutDirection === Qt.RightToLeft
            LayoutMirroring.childrenInherit: true

            Repeater {
                model: [
                    { keys: "\\to  \\forall  \\and", action: qsTr("Write →, ∀ and ∧ by name") },
                    { keys: "Tab", action: qsTr("Finish a symbol, or indent") },
                    { keys: "Shift+Tab", action: qsTr("Outdent") },
                    { keys: "Ctrl+Space", action: qsTr("Suggest names") },
                    { keys: "↑ ↓  Tab", action: qsTr("Pick a suggested name") },
                    { keys: "Ctrl+I", action: qsTr("Show what is at the cursor") },
                    { keys: "Ctrl+.", action: qsTr("Use what Lean suggests") },
                    { keys: "Ctrl+F", action: qsTr("Find") },
                    { keys: "F3  Shift+F3", action: qsTr("Next or previous match") },
                    { keys: "F8", action: qsTr("Next message") },
                    { keys: "Shift+F8", action: qsTr("Previous message") },
                    { keys: "Alt+↑  Alt+↓", action: qsTr("Scroll the goals") },
                    { keys: "F6", action: qsTr("Go to the buttons, when there are any") },
                    { keys: "Ctrl+/", action: qsTr("Comment or uncomment") },
                    { keys: "Ctrl+Z", action: qsTr("Undo") },
                    { keys: "Ctrl+Shift+Z", action: qsTr("Redo") },
                    { keys: "Ctrl+R", action: qsTr("Start Lean again") },
                    { keys: "F1  Ctrl+?", action: qsTr("Show or hide the shortcuts") },
                    { keys: "Ctrl+Q  Ctrl+W", action: qsTr("Quit") }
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
                        Layout.fillWidth: true
                        text: modelData.action
                        wrapMode: Text.Wrap
                        horizontalAlignment: Text.AlignLeft
                        font.pixelSize: theme.textSize + 1
                    }
                }
            }
        }
    }
}
