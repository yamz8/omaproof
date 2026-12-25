import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

// In place of the goals while there is no Lean to ask: how to install it,
// or why it stopped.
Item {
    id: page
    readonly property bool missing: backend.lean === "missing"
    // $OMAPROOF_LEAN names a Lean that isn't there; installing one won't help.
    readonly property bool misnamed: missing && backend.chosenLean !== ""
    readonly property string command: "curl https://elan.lean-lang.org/elan-init.sh -sSf | sh"
    property bool copied: false
    // Asked for again when the language changes, since C++ translates it.
    readonly property string detail: translator.language !== "" ? backend.leanDetail : ""

    function focusFirst() {
        // The buttons are at the end, out of sight in a small window.
        const first = copyButton.visible ? copyButton : againButton
        scroll.contentY = scroll.contentHeight - scroll.height
        first.forceActiveFocus(Qt.TabFocusReason)
    }

    function copyCommand() {
        backend.copy(command)
        copied = true
    }

    Flickable {
        id: scroll
        anchors.fill: parent
        contentWidth: width
        contentHeight: Math.max(height, column.implicitHeight + 40)
        boundsBehavior: Flickable.StopAtBounds
        ScrollBar.vertical: ScrollBar {}
        clip: true

        ColumnLayout {
            id: column
            x: 28
            y: Math.max(20, (scroll.height - implicitHeight) / 2)
            width: scroll.width - 56
            spacing: 14

            Label {
                objectName: "setupTitle"
                Layout.fillWidth: true
                text: page.misnamed ? qsTr("Lean isn't there") : page.missing ? qsTr("Lean isn't installed") : qsTr("Lean stopped")
                font.pixelSize: theme.textSize + 10
                horizontalAlignment: Text.AlignLeft
                wrapMode: Text.Wrap
            }
            Label {
                Layout.fillWidth: true
                text: page.misnamed ? qsTr("OMAPROOF_LEAN names a program that doesn't exist. Correct it, or unset it to let Omaproof look for Lean, and open Omaproof again.")
                    : page.missing
                    ? qsTr("Omaproof needs Lean 4 to check proofs. Run this in a terminal to install elan, Lean's version manager. Lean itself takes a few gigabytes.")
                    : !backend.leanLaunched ? qsTr("Your text is safe. Lean couldn't be started:")
                    : backend.leanDetail === "" ? qsTr("Your text is safe. Lean didn't say why it stopped.")
                    : qsTr("Your text is safe. This is the last thing Lean said:")
                color: theme.secondary
                font.pixelSize: theme.textSize + 2
                horizontalAlignment: Text.AlignLeft
                wrapMode: Text.Wrap
            }
            Rectangle {
                Layout.fillWidth: true
                visible: said.text !== ""
                implicitHeight: Math.min(said.implicitHeight + 24, 220)
                color: theme.colors.lighter_background || Qt.alpha(theme.foreground, 0.06)
                radius: theme.radius
                clip: true
                TextEdit {
                    id: said
                    objectName: "setupText"
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.bottom: parent.bottom
                    anchors.margins: 12
                    LayoutMirroring.enabled: false
                    horizontalAlignment: TextEdit.AlignLeft
                    readOnly: true
                    selectByMouse: true
                    textFormat: TextEdit.PlainText
                    wrapMode: TextEdit.Wrap
                    text: page.misnamed ? backend.chosenLean : page.missing ? page.command : page.detail
                    font.family: "monospace"
                    font.pixelSize: theme.textSize + 1
                    color: theme.foreground
                    selectionColor: Qt.alpha(theme.accent, 0.35)
                    selectedTextColor: theme.foreground
                    onTextChanged: backend.leftToRight(textDocument)
                    Component.onCompleted: backend.leftToRight(textDocument)
                }
            }
            Flow {
                Layout.fillWidth: true
                spacing: 10
                PlainButton {
                    id: copyButton
                    objectName: "copyCommand"
                    visible: page.missing && !page.misnamed
                    highlighted: true
                    text: page.copied ? qsTr("Copied") : qsTr("Copy command")
                    onClicked: page.copyCommand()
                }
                PlainButton {
                    id: againButton
                    objectName: "tryAgain"
                    highlighted: !page.missing
                    text: page.missing ? qsTr("Check again") : qsTr("Start Lean again")
                    onClicked: backend.startLean()
                }
            }
            Label {
                Layout.fillWidth: true
                visible: page.missing && !page.misnamed
                text: qsTr("This page goes away by itself once elan is installed.")
                color: theme.secondary
                font.pixelSize: theme.textSize
                horizontalAlignment: Text.AlignLeft
                wrapMode: Text.Wrap
            }
        }
    }
}
