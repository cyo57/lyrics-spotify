pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Effects

// Clip animated rows first; reserve transparent pixels inside the effect texture.
// The one effect output replaces the source, so glyphs are never painted twice.
Item {
    id: root
    default property alias lyricContent: viewport.data
    property real contentHeight: 0
    property bool shadowEnabled: false
    property color shadowColor: "black"
    property real shadowOpacity: 0.65
    property real shadowBlur: 0.35
    property real shadowOffsetX: 0
    property real shadowOffsetY: 2
    readonly property real effectPadding: shadowEnabled ? 60 : 12
    readonly property real contentWidth: Math.max(0, width - 2 * effectPadding)
    readonly property rect effectRect: effect.itemRect
    implicitHeight: contentHeight + 2 * effectPadding
    data: [
        Item {
            id: effectSource
            anchors.fill: parent
            Item {
                id: viewport
                x: root.effectPadding
                y: root.effectPadding
                width: root.contentWidth
                height: root.contentHeight
                clip: true
            }
        },
        ShaderEffectSource {
            id: capturedSource
            sourceItem: effectSource
            hideSource: root.shadowEnabled
            visible: false
            live: root.shadowEnabled
        },
        MultiEffect {
            id: effect
            objectName: "lyricShadowEffect"
            anchors.fill: effectSource
            source: capturedSource
            visible: root.shadowEnabled
            autoPaddingEnabled: false
            blurMax: 32
            shadowEnabled: root.shadowEnabled
            shadowColor: root.shadowColor
            shadowOpacity: root.shadowOpacity
            shadowBlur: root.shadowBlur
            shadowHorizontalOffset: root.shadowOffsetX
            shadowVerticalOffset: root.shadowOffsetY
        }
    ]
}
