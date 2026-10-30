pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic

Button {
    id: control
    checkable: true
    hoverEnabled: true
    leftPadding: 8
    rightPadding: 8
    topPadding: 8
    bottomPadding: 8
    font.pixelSize: 12
    implicitHeight: 38
    implicitWidth: label.implicitWidth + 58
    ToolTip.visible: hovered
    ToolTip.delay: 700
    contentItem: Item {
        Text {
            id: label
            anchors.left: parent.left
            anchors.verticalCenter: parent.verticalCenter
            text: control.text
            font: control.font
            color: control.enabled ? "#eceff4" : "#8793a2"
            textFormat: Text.PlainText
        }
        Rectangle {
            anchors.right: parent.right
            anchors.verticalCenter: parent.verticalCenter
            width: 30
            height: 18
            radius: 9
            color: !control.enabled ? "#39414d" : control.checked ? "#ffffff" : "#64646e"
            Rectangle {
                x: control.checked ? 15 : 3
                y: 3
                width: 12
                height: 12
                radius: 6
                color: control.checked && control.enabled ? "#41414a" : "#eceff4"
            }
        }
    }
    background: Rectangle {
        radius: 6
        color: control.down ? "#28ffffff" : control.hovered ? "#18ffffff" : "transparent"
        border.width: control.visualFocus ? 2 : 0
        border.color: "#f5b7c0"
    }
}
