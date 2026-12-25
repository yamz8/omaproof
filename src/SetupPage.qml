import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

// In place of the goals while there is no Lean to ask: how to install it,
// or why it stopped.
Item {
    id: page
    readonly property bool missing: backend.lean === "missing"
    readonly property string command: "curl https://elan.lean-lang.org/elan-init.sh -sSf | sh"
    property bool copied: false

    function copyCommand() {
        backend.copy(command)
        copied = true
    }

    ColumnLayout {
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.verticalCenter: parent.verticalCenter
        anchors.margins: 28
        spacing: 14

        Label {
            objectName: "setupTitle"
            Layout.fillWidth: true
            text: page.missing ? qsTr("Lean isn't installed") : qsTr("Lean stopped")
            font.pixelSize: theme.textSize + 10
            horizontalAlignment: Text.AlignLeft
            wrapMode: Text.Wrap
        }
        Label {
            Layout.fillWidth: true
            text: page.missing
                ? qsTr("Omaproof needs Lean 4 to check proofs. Run this in a terminal to install elan, Lean's version manager. Lean itself takes a few gigabytes.")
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
                text: page.missing ? page.command : backend.leanDetail
                font.family: "monospace"
                font.pixelSize: theme.textSize + 1
                color: theme.foreground
                selectionColor: Qt.alpha(theme.accent, 0.35)
                selectedTextColor: theme.foreground
            }
        }
        Flow {
            Layout.fillWidth: true
            spacing: 10
            PlainButton {
                objectName: "copyCommand"
                visible: page.missing
                highlighted: true
                text: page.copied ? qsTr("Copied") : qsTr("Copy command")
                onClicked: page.copyCommand()
            }
            PlainButton {
                objectName: "tryAgain"
                highlighted: !page.missing
                text: page.missing ? qsTr("Check again") : qsTr("Start Lean again")
                onClicked: backend.startLean()
            }
        }
        Label {
            Layout.fillWidth: true
            visible: page.missing
            text: qsTr("This page goes away by itself once Lean is installed.")
            color: theme.secondary
            font.pixelSize: theme.textSize
            horizontalAlignment: Text.AlignLeft
            wrapMode: Text.Wrap
        }
    }
}
