pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls

Rectangle {
    id: pane

    required property var rows
    required property string status

    radius: 12
    color: "#111111"
    border.color: "#333333"

    Accessible.role: Accessible.Pane
    Accessible.name: qsTr("TickTick tasks")

    Column {
        id: heading

        anchors.top: parent.top
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.margins: Math.min(16, pane.width * 0.08)
        spacing: 6

        Text {
            width: parent.width
            text: qsTr("Tasks")
            color: "#f4f4f3"
            font.pixelSize: 18
            font.weight: Font.DemiBold
            elide: Text.ElideRight
        }

        Text {
            visible: text.length > 0
            width: parent.width
            text: pane.status
            textFormat: Text.PlainText
            color: "#b0b0b0"
            font.pixelSize: 13
            wrapMode: Text.Wrap
            maximumLineCount: 3
            elide: Text.ElideRight
        }
    }

    ListView {
        id: tasks

        anchors.top: heading.bottom
        anchors.topMargin: 8
        anchors.left: heading.left
        anchors.right: heading.right
        anchors.bottom: parent.bottom
        anchors.bottomMargin: heading.anchors.margins
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        model: pane.rows
        onModelChanged: positionViewAtBeginning()

        ScrollBar.vertical: ScrollBar {
            policy: ScrollBar.AsNeeded
        }

        delegate: Item {
            id: entry

            required property var modelData
            readonly property bool listHeading: modelData.kind === "list"
            readonly property bool task: modelData.kind === "task"

            width: tasks.width
            height: title.implicitHeight + (listHeading ? 22 : 8)
            opacity: modelData.active ? 1.0 : 0.55

            Rectangle {
                visible: entry.task
                x: 1
                y: title.y + 7
                width: 5
                height: width
                radius: width / 2
                color: "#aeaeae"
            }

            Text {
                id: title

                x: entry.listHeading ? 0 : 13
                y: entry.listHeading ? 14 : 3
                width: Math.max(0, parent.width - x - 9)
                text: entry.modelData.text
                textFormat: Text.PlainText
                color: entry.listHeading ? "#f4f4f3" : "#dedede"
                font.pixelSize: entry.listHeading ? 15 : 14
                font.weight: entry.listHeading ? Font.DemiBold : Font.Normal
                wrapMode: Text.Wrap
            }
        }
    }
}
