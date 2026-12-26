import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material

// The names that continue the word being typed, by the word.
Rectangle {
    id: box
    readonly property var names: backend.names
    // Where the word is, and the room there is to show them in.
    property rect word
    signal taken(int index)

    // The rows that fit where there is more room for them, with the three lines
    // that say what the name is.
    readonly property real above: word.y - 4
    readonly property real under: parent.height - word.y - word.height - 4
    readonly property real about: 3 * lines.height + 15
    readonly property bool below: under >= Math.min(list.count, 8) * list.row + about || under >= above
    readonly property int rows: Math.max(1, Math.min(list.count, 8, Math.floor(((below ? under : above) - about) / list.row)))
    readonly property real longest: names.list.reduce((most, name) => Math.max(most, metrics.advanceWidth(name)), 0)
    width: Math.min(parent.width - 16, theme.textSize * 44, Math.max(theme.textSize * 24, longest + 32))
    height: list.height + (detail.visible ? detail.height + 13 : 0) + 2
    x: Math.max(8, Math.min(word.x - 11, parent.width - width - 8))
    y: below ? word.y + word.height + 2 : word.y - height - 2
    visible: names.open
    color: theme.background
    border.color: theme.colors.selection
    radius: Math.min(4, theme.radius)

    // Clicks beside a name are not for the text below.
    MouseArea { anchors.fill: parent; hoverEnabled: true; onWheel: wheel => wheel.accepted = true }

    ListView {
        id: list
        objectName: "nameList"
        readonly property int row: metrics.height + 6
        x: 1
        y: 1
        width: parent.width - 2
        height: box.rows * row
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        model: box.names.list
        currentIndex: box.names.index
        onCurrentIndexChanged: positionViewAtIndex(currentIndex, ListView.Contain)
        ScrollBar.vertical: ScrollBar {}
        delegate: Rectangle {
            id: entry
            required property string modelData
            required property int index
            objectName: "name"
            width: list.width
            height: list.row
            color: index === box.names.index ? Qt.alpha(theme.accent, 0.25) : "transparent"
            Text {
                anchors.fill: parent
                anchors.leftMargin: 10
                anchors.rightMargin: 10
                verticalAlignment: Text.AlignVCenter
                text: entry.modelData
                textFormat: Text.PlainText
                font: metrics.font
                color: theme.foreground
                elide: Text.ElideMiddle
            }
            MouseArea {
                anchors.fill: parent
                onClicked: box.taken(entry.index)
            }
        }
    }
    Rectangle {
        visible: detail.visible
        x: 1
        y: list.height + 1
        width: parent.width - 2
        height: 1
        color: theme.colors.selection
    }
    Text {
        id: detail
        objectName: "nameDetail"
        visible: text !== "" && (box.below ? box.under : box.above) >= box.about + list.row
        x: 10
        y: list.height + 7
        width: parent.width - 20
        text: box.names.detail
        textFormat: Text.PlainText
        font.family: "monospace"
        font.pixelSize: theme.textSize
        color: theme.secondary
        wrapMode: Text.Wrap
        maximumLineCount: 3
        elide: Text.ElideRight
    }
    FontMetrics {
        id: lines
        font: detail.font
    }
    FontMetrics {
        id: metrics
        font.family: "monospace"
        font.pixelSize: theme.textSize + 2
    }
}
