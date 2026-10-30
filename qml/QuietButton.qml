pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic

Button {
    id: control
    hoverEnabled: true
    implicitHeight: 38
    implicitWidth: Math.max(60, label.implicitWidth + 28)
    leftPadding: 14
    rightPadding: 14
    font.pixelSize: 13
    contentItem: Text {
        id: label
        text: control.text
        font: control.font
        textFormat: Text.PlainText
        color: control.enabled ? "#efeff4" : "#88888f"
        horizontalAlignment: Text.AlignHCenter
        verticalAlignment: Text.AlignVCenter
    }
    background: Rectangle {
        radius: 8
        color: control.down ? "#28ffffff" : control.hovered ? "#18ffffff" : "#08ffffff"
        border.width: control.visualFocus ? 2 : 0
        border.color: "#f5b7c0"
    }
}
