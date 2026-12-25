import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

ApplicationWindow {
    id: win
    width: 1100
    height: 700
    minimumWidth: 640
    minimumHeight: 420
    visible: true
    title: "Omaproof"
    color: theme.background

    Material.theme: theme.light ? Material.Light : Material.Dark
    Material.accent: theme.accent
    Material.background: theme.background
    Material.foreground: theme.foreground

    readonly property bool rightToLeft: Qt.application.layoutDirection === Qt.RightToLeft
    readonly property bool leanRuns: backend.lean === "ready" || backend.lean === "starting"
    property bool leaving: false

    // The text saves itself, so quitting asks only when it couldn't be saved.
    onClosing: function(close) {
        if (!leaving && !backend.save())
            close.accepted = false
    }

    function toggleHelp() { help.opened ? help.close() : help.open() }

    // The editor has the keyboard, so every shortcut leaves the bare keys to it.
    Shortcut { sequence: "F1"; onActivated: win.toggleHelp() }
    Shortcut { sequence: "Ctrl+?"; onActivated: win.toggleHelp() }
    Shortcut { sequence: "Ctrl+Q"; onActivated: win.close() }
    Shortcut { sequence: "Ctrl+W"; onActivated: win.close() }
    Shortcut { sequence: "Ctrl+R"; onActivated: backend.startLean() }
    Shortcut { sequence: "F8"; onActivated: editor.goTo(backend.messageFrom(editor.code.cursorPosition, 1)) }
    Shortcut { sequence: "Shift+F8"; onActivated: editor.goTo(backend.messageFrom(editor.code.cursorPosition, -1)) }
    Shortcut { sequence: "Ctrl+/"; onActivated: backend.toggleComment(editor.code.selectionStart, editor.code.selectionEnd) }

    Item {
        anchors.fill: parent
        LayoutMirroring.enabled: win.rightToLeft
        LayoutMirroring.childrenInherit: true

        ColumnLayout {
            anchors.fill: parent
            spacing: 0

            // What keeps the text from being saved, and the way out.
            Rectangle {
                objectName: "saveBanner"
                Layout.fillWidth: true
                visible: backend.saveProblem !== ""
                implicitHeight: banner.implicitHeight + 20
                color: Qt.alpha(theme.colors.red, 0.18)
                RowLayout {
                    id: banner
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.verticalCenter: parent.verticalCenter
                    anchors.leftMargin: 16
                    anchors.rightMargin: 16
                    spacing: 10
                    Label {
                        Layout.fillWidth: true
                        text: backend.saveProblem === "changed" ? qsTr("Another program changed the scratch file. Nothing is saved until you pick a version.")
                            : backend.saveProblem === "unreadable" ? qsTr("The scratch file can't be read, so it is left alone and nothing is saved. %1").arg(backend.saveDetail)
                            : qsTr("The scratch file couldn't be saved. %1").arg(backend.saveDetail)
                        font.pixelSize: theme.textSize + 1
                        horizontalAlignment: Text.AlignLeft
                        wrapMode: Text.Wrap
                    }
                    PlainButton {
                        objectName: "takeTheirs"
                        visible: backend.saveProblem === "changed"
                        text: qsTr("Load the file")
                        onClicked: editor.replaceText(backend.takeTheirs())
                    }
                    PlainButton {
                        objectName: "keepMine"
                        visible: backend.saveProblem === "changed" || backend.saveProblem === "failed"
                        highlighted: true
                        text: backend.saveProblem === "changed" ? qsTr("Keep this text") : qsTr("Try again")
                        onClicked: backend.keepMine()
                    }
                    PlainButton {
                        visible: backend.saveProblem !== ""
                        text: qsTr("Quit without saving")
                        onClicked: { win.leaving = true; win.close() }
                    }
                }
            }

            RowLayout {
                Layout.fillWidth: true
                Layout.fillHeight: true
                spacing: 0

                EditorPane {
                    id: editor
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    Layout.preferredWidth: 58
                }
                Rectangle {
                    Layout.preferredWidth: 1
                    Layout.fillHeight: true
                    color: theme.colors.selection
                }
                Item {
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    Layout.preferredWidth: 42

                    ProofPane {
                        objectName: "proof"
                        anchors.fill: parent
                        visible: win.leanRuns
                        currentLine: editor.currentLine
                        onMessageChosen: position => editor.goTo(position)
                    }
                    SetupPage {
                        objectName: "setup"
                        anchors.fill: parent
                        visible: !win.leanRuns
                    }
                }
            }

            Rectangle {
                Layout.fillWidth: true
                Layout.preferredHeight: 1
                color: theme.colors.selection
            }
            RowLayout {
                Layout.fillWidth: true
                Layout.leftMargin: 16
                Layout.rightMargin: 16
                Layout.topMargin: 6
                Layout.bottomMargin: 6
                spacing: 16
                Label {
                    objectName: "status"
                    Layout.fillWidth: true
                    font.pixelSize: theme.textSize
                    elide: Text.ElideRight
                    horizontalAlignment: Text.AlignLeft
                    readonly property string counts: [
                        backend.errors > 0 ? qsTr("%Ln errors", "", backend.errors) : "",
                        backend.warnings > 0 ? qsTr("%Ln warnings", "", backend.warnings) : ""
                    ].filter(part => part !== "").join(" · ")
                    text: backend.lean === "missing" ? qsTr("Lean isn't installed")
                        : backend.lean === "failed" ? qsTr("Lean stopped")
                        : backend.lean === "starting" ? (backend.leanDetail !== "" ? backend.leanDetail : qsTr("Starting Lean…"))
                        : backend.crashed ? qsTr("Lean crashed on this text. Edit it to try again.")
                        : backend.busy ? qsTr("Checking…")
                        : counts !== "" ? counts : qsTr("No errors")
                    color: backend.lean === "ready" && !backend.busy && (backend.errors > 0 || backend.crashed) ? theme.colors.red
                         : backend.lean === "ready" && !backend.busy && backend.warnings > 0 ? theme.colors.yellow : theme.secondary
                }
                Label {
                    text: qsTr("F1 for shortcuts")
                    font.pixelSize: theme.textSize
                    color: theme.secondary
                }
            }
        }
    }

    HelpOverlay { id: help }
}
