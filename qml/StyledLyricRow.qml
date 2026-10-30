pragma ComponentBehavior: Bound
import QtQuick

Text {
    property bool outlined: true
    textFormat: Text.PlainText
    style: outlined ? Text.Outline : Text.Normal
    styleColor: "#10151c"
    elide: Text.ElideRight
    maximumLineCount: 1
    horizontalAlignment: Text.AlignHCenter
    verticalAlignment: Text.AlignVCenter
}
