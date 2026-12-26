import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

ApplicationWindow {
    id: win
    width: 1100
    height: 700
    minimumWidth: 360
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
        if (leaving || backend.save())
            return
        close.accepted = false
        focusButtons()
    }

    // The buttons a problem brings, which the editor's Tab doesn't reach.
    function focusButtons() {
        const first = [keepMine, takeTheirs, quitAnyway].find(button => button.visible)
        if (first)
            first.forceActiveFocus(Qt.TabFocusReason)
        else if (!leanRuns)
            setup.focusFirst()
    }

    function goToMessage(direction) {
        const row = backend.messageFrom(editor.code.cursorPosition, direction)
        if (row < 0)
            return
        editor.goTo(backend.messageStart(row))
        proof.showMessage(row)
    }

    function useSuggestion(row, suggestion) { editor.goTo(backend.useSuggestion(row, suggestion)) }

    // Buttons go once their problem does, and the keyboard goes back, but
    // not from under someone typing what to find.
    onLeanRunsChanged: if (leanRuns && !find.typing) editor.code.forceActiveFocus()
    Connections {
        target: backend
        function onSaveProblemChanged() { if (backend.saveProblem === "" && !find.typing) editor.code.forceActiveFocus() }
    }

    function toggleHelp() { help.opened ? help.close() : help.open() }

    // The editor has the keyboard, so every shortcut leaves the bare keys to it.
    Shortcut { sequence: "F1"; onActivated: win.toggleHelp() }
    Shortcut { sequence: "Ctrl+?"; onActivated: win.toggleHelp() }
    Shortcut { sequence: "Ctrl+Q"; onActivated: win.close() }
    Shortcut { sequence: "Ctrl+W"; onActivated: win.close() }
    Shortcut { sequence: "Ctrl+R"; onActivated: backend.startLean() }
    Shortcut { sequence: "F8"; onActivated: win.goToMessage(1) }
    Shortcut { sequence: "Shift+F8"; onActivated: win.goToMessage(-1) }
    Shortcut { sequence: "F6"; onActivated: win.focusButtons() }
    Shortcut { sequence: "Escape"; enabled: (find.visible || !editor.code.activeFocus) && !help.visible && !(editor.code.activeFocus && (editor.infoOpen || backend.names.open)); onActivated: find.close() }
    Shortcut { sequence: "Ctrl+F"; onActivated: find.open() }
    Shortcut { sequence: "F3"; onActivated: find.visible ? find.step(1) : find.open() }
    Shortcut { sequence: "Shift+F3"; onActivated: find.visible ? find.step(-1) : find.open() }
    Shortcut { sequence: "Ctrl+."; onActivated: win.useSuggestion(backend.suggestionOn(editor.currentLine), 0) }
    Shortcut { sequence: "Alt+Up"; onActivated: editor.infoOpen ? editor.scrollInfo(-1) : proof.scrollGoals(-1) }
    Shortcut { sequence: "Alt+Down"; onActivated: editor.infoOpen ? editor.scrollInfo(1) : proof.scrollGoals(1) }
    Shortcut { sequence: "Ctrl+Space"; enabled: editor.code.activeFocus; onActivated: editor.askNames() }
    Shortcut { sequence: "Ctrl+I"; onActivated: editor.toggleInfo() }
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
                ColumnLayout {
                    id: banner
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.verticalCenter: parent.verticalCenter
                    anchors.leftMargin: 16
                    anchors.rightMargin: 16
                    spacing: 8
                    Label {
                        Layout.fillWidth: true
                        text: backend.saveProblem === "changed" && backend.saveDetail === "nottext" ? qsTr("The changed scratch file isn't UTF-8 text, so it can't be loaded.")
                            : backend.saveProblem === "changed" && backend.saveDetail === "restored" ? qsTr("Omaproof closed before this text was saved, and the scratch file holds another version. Nothing is saved until you pick one.")
                            : backend.saveProblem === "changed" && backend.saveDetail !== "" ? qsTr("The changed scratch file can't be loaded. %1").arg(backend.saveDetail)
                            : backend.saveProblem === "changed" ? qsTr("Another program changed the scratch file. Nothing is saved until you pick a version.")
                            : backend.saveProblem === "nottext" ? qsTr("The scratch file isn't UTF-8 text, so it is left alone and nothing is saved.")
                            : backend.saveProblem === "unreadable" ? qsTr("The scratch file can't be read, so it is left alone and nothing is saved. %1").arg(backend.saveDetail)
                            : qsTr("The scratch file couldn't be saved. %1").arg(backend.saveDetail)
                        font.pixelSize: theme.textSize + 1
                        horizontalAlignment: Text.AlignLeft
                        wrapMode: Text.Wrap
                    }
                    Flow {
                        Layout.fillWidth: true
                        spacing: 10
                        PlainButton {
                            id: keepMine
                            objectName: "keepMine"
                            visible: backend.saveProblem !== ""
                            readonly property bool unread: backend.saveProblem === "nottext" || backend.saveProblem === "unreadable"
                            highlighted: true
                            text: backend.saveProblem === "changed" ? qsTr("Keep this text") : qsTr("Try again")
                            onClicked: unread ? editor.replaceText(backend.readAgain()) : backend.keepMine()
                        }
                        PlainButton {
                            id: takeTheirs
                            objectName: "takeTheirs"
                            visible: backend.saveProblem === "changed"
                            text: qsTr("Load the file")
                            onClicked: editor.replaceText(backend.takeTheirs())
                        }
                        PlainButton {
                            id: quitAnyway
                            objectName: "quitAnyway"
                            visible: backend.saveProblem !== ""
                            text: qsTr("Quit without saving")
                            onClicked: { backend.discard(); win.leaving = true; win.close() }
                        }
                    }
                }
            }

            // Side by side, or one above the other where that would leave
            // neither room for a line.
            GridLayout {
                id: panes
                objectName: "panes"
                readonly property bool stacked: win.width < theme.textSize * 65 && win.height > win.width * 0.75
                Layout.fillWidth: true
                Layout.fillHeight: true
                columns: stacked ? 1 : 3
                columnSpacing: 0
                rowSpacing: 0

                ColumnLayout {
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    Layout.preferredWidth: 58
                    Layout.preferredHeight: 55
                    spacing: 0
                    FindBar {
                        id: find
                        objectName: "findBar"
                        Layout.fillWidth: true
                        code: editor.code
                    }
                    EditorPane {
                        id: editor
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                    }
                }
                Rectangle {
                    Layout.preferredWidth: 1
                    Layout.preferredHeight: 1
                    Layout.fillWidth: panes.stacked
                    Layout.fillHeight: !panes.stacked
                    color: theme.colors.selection
                }
                Item {
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    Layout.preferredWidth: 42
                    Layout.preferredHeight: 45

                    ProofPane {
                        id: proof
                        objectName: "proof"
                        anchors.fill: parent
                        visible: win.leanRuns
                        currentLine: editor.currentLine
                        onMessageChosen: position => editor.goTo(position)
                        onSuggestionChosen: (row, suggestion) => win.useSuggestion(row, suggestion)
                        onTyped: text => editor.typeText(text)
                        onClicked: editor.code.forceActiveFocus()
                    }
                    SetupPage {
                        id: setup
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

    HelpOverlay {
        id: help
        onQuit: { close(); win.close() }
    }
}
