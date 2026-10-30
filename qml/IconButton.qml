pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic

Button {
    id: control
    property bool emphasized: false
    property bool active: false
    property string unavailableReason: ""
    implicitWidth: emphasized ? 48 : 40
    implicitHeight: 44
    display: AbstractButton.IconOnly
    icon.width: emphasized ? 26 : 20
    icon.height: emphasized ? 26 : 20
    icon.color: enabled ? "#efeff4" : "#7f8089"
    padding: 10
    hoverEnabled: true
    Accessible.name: text
    Accessible.description: enabled ? text : unavailableReason
    ToolTip.visible: hovered
    ToolTip.delay: 650
    ToolTip.text: enabled ? text : unavailableReason
    background: Rectangle {
        radius: 8
        color: control.down ? "#28ffffff" : control.hovered ? "#18ffffff" : control.active ? "#20ffffff" : "transparent"
        border.width: control.visualFocus ? 2 : 0
        border.color: "#f5b7c0"
    }
}
