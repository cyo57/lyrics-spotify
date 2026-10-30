pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic

ComboBox {
    id: playerSelector
    property real maximumPopupHeight: 300
    implicitHeight: 36
    font.pixelSize: 13
    leftPadding: 12
    rightPadding: 34
    Accessible.name: "播放器"
    Accessible.description: currentText
    contentItem: Text {
        text: playerSelector.displayText
        font: playerSelector.font
        color: "#eceff4"
        verticalAlignment: Text.AlignVCenter
        elide: Text.ElideRight
        textFormat: Text.PlainText
    }
    indicator: Canvas {
        x: playerSelector.width - width - 12
        y: (playerSelector.height - height) / 2
        width: 12
        height: 8
        onPaint: {
            const context = getContext("2d");
            context.clearRect(0, 0, width, height);
            context.strokeStyle = "#b9c4d0";
            context.lineWidth = 1.5;
            context.beginPath();
            context.moveTo(1, 1);
            context.lineTo(6, 6);
            context.lineTo(11, 1);
            context.stroke();
        }
    }
    background: Rectangle {
        radius: 6
        color: playerSelector.down ? "#28ffffff" : playerSelector.hovered ? "#18ffffff" : "transparent"
        border.width: playerSelector.visualFocus ? 2 : 0
        border.color: playerSelector.visualFocus ? "#f5b7c0" : playerSelector.hovered ? "#606a7889" : "#306a7889"
    }
    delegate: ItemDelegate {
        id: playerChoice
        required property int index
        required property var modelData
        width: playerSelector.width - 8
        implicitHeight: 40
        text: modelData.name
        Accessible.name: text
        highlighted: playerSelector.highlightedIndex === index
        contentItem: Text {
            text: playerChoice.text
            font: playerSelector.font
            color: "#eceff4"
            elide: Text.ElideRight
            verticalAlignment: Text.AlignVCenter
            textFormat: Text.PlainText
        }
        background: Rectangle {
            radius: 4
            color: playerChoice.highlighted ? "#505057" : playerChoice.index === playerSelector.currentIndex ? "#3a3a42" : "transparent"
        }
    }
    popup: Popup {
        objectName: "playerSelectorPopup"
        y: playerSelector.height + 4
        width: playerSelector.width
        padding: 4
        implicitHeight: Math.min(contentItem.implicitHeight + 8, playerSelector.maximumPopupHeight)
        contentItem: ListView {
            clip: true
            implicitHeight: contentHeight
            model: playerSelector.popup.visible ? playerSelector.delegateModel : null
            currentIndex: playerSelector.highlightedIndex
            highlightMoveDuration: 0
            ScrollIndicator.vertical: ScrollIndicator {}
        }
        background: Rectangle {
            radius: 6
            color: "#29292e"
            border.color: "#505057"
        }
    }
}
