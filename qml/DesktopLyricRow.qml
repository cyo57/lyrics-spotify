pragma ComponentBehavior: Bound
import QtQuick

// Reveal is derived from the shared clock; this viewport never owns a timer.
Item {
    id: root
    property alias text: glyphs.text
    property alias font: glyphs.font
    property alias color: glyphs.color
    property bool outlined: true
    property real revealProgress: 0
    readonly property real overflowDistance: Math.max(0, glyphs.implicitWidth - Math.max(0, width - 2))
    readonly property real textOffset: -overflowDistance * Math.max(0, Math.min(1, revealProgress))
    implicitHeight: glyphs.implicitHeight
    clip: true
    Text {
        id: glyphs
        objectName: "desktopLyricGlyphs"
        x: root.overflowDistance > 0 ? 1 + root.textOffset : (root.width - implicitWidth) / 2
        y: (root.height - height) / 2
        textFormat: Text.PlainText
        wrapMode: Text.NoWrap
        elide: Text.ElideNone
        style: root.outlined ? Text.Outline : Text.Normal
        styleColor: "#10151c"
    }
}
