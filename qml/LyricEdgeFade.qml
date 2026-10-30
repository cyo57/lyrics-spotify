pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Effects

// One viewport-sized alpha mask; the text retains its own color and live input.
Item {
    id: root
    required property Item sourceItem
    property real fadeHeight: 32
    readonly property bool accelerated: GraphicsInfo.api !== GraphicsInfo.Software
    ShaderEffectSource {
        id: captured
        anchors.fill: parent
        sourceItem: root.sourceItem
        hideSource: root.accelerated
        visible: false
        live: root.accelerated && root.visible
    }
    Rectangle {
        id: mask
        anchors.fill: parent
        visible: false
        layer.enabled: root.accelerated
        gradient: Gradient {
            GradientStop {
                position: 0
                color: "transparent"
            }
            GradientStop {
                position: Math.min(0.22, root.fadeHeight / Math.max(1, root.height))
                color: "black"
            }
            GradientStop {
                position: 1 - Math.min(0.22, root.fadeHeight / Math.max(1, root.height))
                color: "black"
            }
            GradientStop {
                position: 1
                color: "transparent"
            }
        }
    }
    MultiEffect {
        anchors.fill: parent
        visible: root.accelerated
        source: captured
        maskEnabled: true
        maskSource: mask
        // Qt maps min=.5/spread=1 to smoothstep(.0001, 1.0002, maskAlpha).
        // min=0 moves that interval below zero and makes the fade opaque.
        maskThresholdMin: 0.5
        maskSpreadAtMin: 1
        autoPaddingEnabled: false
    }
}
