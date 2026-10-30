pragma ComponentBehavior: Bound
import QtQuick

Item {
    id: root
    required property color primaryColor
    required property color secondaryColor
    // Only color changes repaint this small texture. There is no idle animation.
    property color blendedPrimary: primaryColor
    property color blendedSecondary: secondaryColor
    clip: true
    Behavior on blendedPrimary {
        ColorAnimation {
            duration: 650
            easing.type: Easing.OutCubic
        }
    }
    Behavior on blendedSecondary {
        ColorAnimation {
            duration: 650
            easing.type: Easing.OutCubic
        }
    }
    onBlendedPrimaryChanged: field.requestPaint()
    onBlendedSecondaryChanged: field.requestPaint()
    Canvas {
        id: field
        width: 192
        height: 144
        smooth: true
        transform: Scale {
            xScale: root.width / field.width
            yScale: root.height / field.height
        }
        onPaint: {
            const ctx = getContext("2d");
            ctx.fillStyle = "#17171c";
            ctx.fillRect(0, 0, width, height);
            const regions = [[8, 24, 166, Qt.lighter(root.blendedPrimary, 3.0)], [174, 120, 140, Qt.lighter(root.blendedSecondary, 3.8)], [116, -36, 132, Qt.lighter(root.blendedSecondary, 3.1)], [52, 162, 112, Qt.lighter(root.blendedPrimary, 2.7)]];
            for (const region of regions) {
                const tint = region[3];
                const gradient = ctx.createRadialGradient(region[0], region[1], 0, region[0], region[1], region[2]);
                gradient.addColorStop(0, Qt.rgba(tint.r, tint.g, tint.b, 0.9));
                gradient.addColorStop(1, Qt.rgba(tint.r, tint.g, tint.b, 0));
                ctx.fillStyle = gradient;
                ctx.fillRect(0, 0, width, height);
            }
            ctx.fillStyle = "#40101018";
            ctx.fillRect(0, 0, width, height);
        }
    }
}
