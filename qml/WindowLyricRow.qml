pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import LyricLinux

// Stable text metrics: emphasis never changes the row's measured geometry.
Column {
    id: root
    required property LyricStyle lyricStyle
    property string original: ""
    property string translation: ""
    property bool current: false
    property bool browsing: false
    property int distance: 0
    property color activeColor: lyricStyle.activeColor
    property color inactiveColor: lyricStyle.inactiveColor
    property color translationColor: lyricStyle.translationColor
    readonly property real contextOpacity: current || browsing ? 1 : distance <= 1 ? 0.57 : 0.34
    spacing: Math.max(8, lyricStyle.fontSize * 0.24)
    Label {
        objectName: "windowOriginal"
        width: root.width
        text: root.original
        visible: text.length > 0
        textFormat: Text.PlainText
        font.pixelSize: root.lyricStyle.fontSize
        font.family: root.lyricStyle.effectiveFontFamily
        font.weight: root.lyricStyle.fontWeight
        color: root.current ? root.activeColor : root.inactiveColor
        opacity: root.contextOpacity
        lineHeight: 1.2
        wrapMode: Text.Wrap
        horizontalAlignment: Text.AlignLeft
        Behavior on opacity {
            NumberAnimation {
                duration: 220
                easing.type: Easing.OutCubic
            }
        }
    }
    Label {
        objectName: "windowTranslation"
        width: root.width
        text: root.translation
        textFormat: Text.PlainText
        visible: root.lyricStyle.translationVisible && text.length > 0
        font.pixelSize: Math.max(12, Math.round(root.lyricStyle.fontSize * 0.62))
        font.family: root.lyricStyle.effectiveFontFamily
        font.weight: Font.Normal
        color: root.translationColor
        opacity: root.contextOpacity * (root.current || root.browsing ? 0.88 : 0.8)
        lineHeight: 1.25
        wrapMode: Text.Wrap
        horizontalAlignment: Text.AlignLeft
        Behavior on opacity {
            NumberAnimation {
                duration: 220
                easing.type: Easing.OutCubic
            }
        }
    }
}
