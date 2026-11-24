import QtQuick
import QtQuick.Controls

Item {
    id: root

    required property DashboardState dashboard

    width: 960
    height: 540

    FontLoader {
        id: clockFont
        source: "assets/fonts/ZenDots-Regular.ttf"
    }

    PlaybackSpectrum {
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        height: Math.min(root.height * 0.24, 280)
    }

    Column {
        anchors.centerIn: parent
        width: root.width * (root.dashboard.primary ? 0.48 : 0.9)
        spacing: -Math.round(timeLabel.font.pixelSize * 0.17)

        Text {
            id: timeLabel

            width: parent.width
            text: root.dashboard.timeText
            color: "#f4f4f3"
            font.pixelSize: Math.min(root.width * 0.135, root.height * 0.235, parent.width * 0.23)
            font.family: clockFont.name
            font.bold: true
            fontSizeMode: Text.HorizontalFit
            minimumPixelSize: 12
            horizontalAlignment: Text.AlignHCenter
        }

        Text {
            width: parent.width
            text: root.dashboard.dateText
            color: "#b0b0b0"
            font.family: clockFont.name
            font.weight: Font.Normal
            font.pixelSize: Math.max(12, Math.min(26, root.height * 0.028))
            fontSizeMode: Text.HorizontalFit
            minimumPixelSize: 10
            horizontalAlignment: Text.AlignHCenter
        }
    }

    Item {
        id: primaryPanels

        anchors.fill: parent
        anchors.margins: Math.round(root.width * 0.025)
        visible: root.dashboard.primary

        TaskPane {
            id: taskPane

            anchors.top: parent.top
            anchors.left: parent.left
            anchors.bottom: notePanel.top
            anchors.bottomMargin: 12
            width: notePanel.width
            rows: root.dashboard.tickTick.rows
            status: root.dashboard.tickTick.status
        }

        CalendarPane {
            anchors.top: parent.top
            anchors.right: parent.right
            anchors.bottom: taskPane.bottom
            width: taskPane.width
            rows: root.dashboard.googleCalendar.rows
            status: root.dashboard.googleCalendar.status
        }

        Rectangle {
            id: notePanel

            anchors.left: parent.left
            anchors.bottom: parent.bottom
            width: root.width * 0.2
            height: root.height * 0.34
            radius: 12
            color: "#111111"
            border.color: editor.activeFocus ? "#909090" : "#333333"

            ScrollView {
                id: noteScroll

                anchors.fill: parent
                anchors.margins: Math.min(16, notePanel.width * 0.08)
                clip: true
                contentWidth: availableWidth

                TextArea {
                    id: editor

                    implicitHeight: Math.max(contentHeight + topPadding + bottomPadding, noteScroll.availableHeight)
                    Accessible.name: qsTr("Sticky note")
                    text: root.dashboard.note
                    placeholderText: qsTr("...anything to note?")
                    placeholderTextColor: "#919191"
                    color: "#f4f4f3"
                    font.pixelSize: 16
                    wrapMode: TextEdit.Wrap
                    selectByMouse: true
                    textFormat: TextEdit.PlainText
                    padding: 0
                    rightPadding: 8
                    background: null

                    onTextChanged: {
                        if (activeFocus)
                            root.dashboard.note = text
                    }
                    onVisibleChanged: {
                        if (!visible)
                            focus = false
                    }
                }
            }
        }
    }
}
