import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material

// A button in the theme's colors: filled with the accent when highlighted,
// outlined otherwise. A click leaves the keyboard with the
// editor; F6 and Tab bring it here.
Button {
    id: control
    focusPolicy: Qt.TabFocus
    Keys.onReturnPressed: clicked()
    Keys.onEnterPressed: clicked()
    font.pixelSize: theme.textSize + 1
    font.capitalization: Font.MixedCase
    leftPadding: 14
    rightPadding: 14
    topPadding: 7
    bottomPadding: 7
    topInset: 0
    bottomInset: 0
    contentItem: Label {
        text: control.text
        font: control.font
        color: control.highlighted ? theme.accentForeground : theme.foreground
        horizontalAlignment: Text.AlignHCenter
        verticalAlignment: Text.AlignVCenter
        elide: Text.ElideRight
    }
    background: Rectangle {
        radius: theme.radius
        color: control.highlighted ? theme.accent : "transparent"
        border.color: control.activeFocus ? theme.foreground : control.highlighted ? theme.accent : theme.secondary
        border.width: control.activeFocus ? 2 : 1
        opacity: control.down ? 0.7 : control.hovered ? 0.85 : 1
    }
}
