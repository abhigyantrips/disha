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
    Accessible.name: qsTr("Today's calendar")

    Column {
        id: heading

        anchors.top: parent.top
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.margins: Math.min(16, pane.width * 0.08)
        spacing: 6

        Text {
            width: parent.width
            text: qsTr("Calendar")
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
        id: events

        anchors.top: heading.bottom
        anchors.topMargin: 12
        anchors.left: heading.left
        anchors.right: heading.right
        anchors.bottom: parent.bottom
        anchors.bottomMargin: heading.anchors.margins
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        model: pane.rows
        spacing: 10
        onModelChanged: Qt.callLater(revealNearbyEvents)

        function revealNearbyEvents(): void {
            for (let index = 0; index < pane.rows.length; ++index) {
                if (pane.rows[index].opacity >= 0.7) {
                    positionViewAtIndex(index, ListView.Beginning)
                    return
                }
            }
            positionViewAtBeginning()
        }

        ScrollBar.vertical: ScrollBar {
            policy: ScrollBar.AsNeeded
        }

        delegate: Item {
            id: event

            required property var modelData
            width: events.width
            height: details.implicitHeight + 8
            opacity: modelData.opacity
            Accessible.role: Accessible.StaticText
            Accessible.name: modelData.current
                             ? qsTr("In progress · %1 · %2").arg(modelData.time).arg(modelData.title)
                             : qsTr("%1 · %2").arg(modelData.time).arg(modelData.title)

            Rectangle {
                anchors.top: parent.top
                anchors.bottom: parent.bottom
                anchors.margins: 3
                width: 3
                radius: width / 2
                color: event.modelData.color
            }

            Column {
                id: details

                anchors.left: parent.left
                anchors.leftMargin: 12
                anchors.right: parent.right
                anchors.rightMargin: 9
                spacing: 3

                Text {
                    width: parent.width
                    text: event.modelData.current
                          ? qsTr("%1 · Now").arg(event.modelData.time)
                          : event.modelData.time
                    textFormat: Text.PlainText
                    color: "#dedede"
                    font.pixelSize: 12
                    elide: Text.ElideRight
                }

                Text {
                    width: parent.width
                    text: event.modelData.title
                    textFormat: Text.PlainText
                    color: "#f4f4f3"
                    font.pixelSize: 15
                    font.weight: event.modelData.current ? Font.DemiBold : Font.Normal
                    wrapMode: Text.Wrap
                }
            }
        }
    }
}
