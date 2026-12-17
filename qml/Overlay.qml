pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import LyricLinux

Window {
    id: root
    required property AppFacade backend
    property string currentText: ""
    property string secondText: ""
    property string incomingText: ""
    property bool transitioning: false
    property bool originalRows: true
    property bool currentDimmed: false
    property int currentGroup: -1
    property int previewGroup: -1
    property string presentationGeneration: ""
    property real handoffProgress: 1
    property real currentRevealProgress: 0
    property real revealProgress: 0
    property bool presentationReady: false
    // A drag can release outside the window; clear stale hover until the pointer re-enters.
    property bool dragReleasedOutside: false
    readonly property bool revealRunning: reveal.running
    readonly property bool dragActive: dragArea.pressed
    readonly property bool pointerInside: !dragReleasedOutside && (overlayHover.hovered || lockButton.hovered)
    readonly property bool chromeVisible: !backend.clickThrough && (pointerInside || dragActive)
    readonly property real chromeClearance: Math.max(0, 36 - lyricArea.effectPadding)
    readonly property color previewColor: backend.desktopStyle.inactiveColor
    readonly property bool handoffRunning: handoff.running
    width: 700
    height: Math.ceil(lyricArea.implicitHeight + chromeClearance)
    visible: false
    color: "transparent"
    onWidthChanged: {
        if (root.presentationReady)
            root.snapRows();
    }
    onRevealProgressChanged: {
        if (!root.transitioning)
            root.currentRevealProgress = root.revealProgress;
    }
    function snapRows() {
        handoff.stop();
        reveal.stop();
        root.transitioning = false;
        root.handoffProgress = 1;
        root.originalRows = root.backend.desktopOriginalRows;
        root.currentText = root.backend.desktopCurrentText;
        root.secondText = root.backend.desktopSecondText;
        root.currentDimmed = root.backend.desktopDimmed;
        root.currentGroup = root.backend.desktopCurrentGroup;
        root.previewGroup = root.backend.desktopPreviewGroup;
        root.presentationGeneration = root.backend.desktopGeneration;
        root.incomingText = "";
        root.revealProgress = root.backend.desktopRevealProgress;
        root.currentRevealProgress = root.revealProgress;
    }
    function presentRows(adjacentProgress: bool) {
        // A pending handoff is never queued or reused as the starting state.
        if (!adjacentProgress || root.backend.desktopRevealDurationMs / root.backend.desktopRevealRate < 220 || !root.backend.desktopOriginalRows || !root.originalRows || handoff.running || root.previewGroup < 0 || root.previewGroup !== root.backend.desktopCurrentGroup || root.presentationGeneration !== root.backend.desktopGeneration) {
            root.snapRows();
            return;
        }
        root.secondText = root.backend.desktopCurrentText;
        root.incomingText = root.backend.desktopSecondText;
        root.handoffProgress = 0;
        root.transitioning = true;
        reveal.stop();
        root.revealProgress = root.backend.desktopRevealProgress;
        handoff.start();
    }
    Component.onCompleted: {
        root.presentationReady = true;
        root.snapRows();
    }
    Connections {
        target: root.backend
        function onOverlayPresentationChanged(adjacentProgress: bool) {
            root.presentRows(adjacentProgress);
        }
        function onDesktopRevealChanged() {
            reveal.stop();
            // A terminal sample must show the complete tail now; interpolation must not consume its hold.
            if (!root.backend.desktopRevealPlaying || root.backend.desktopRevealDurationMs / root.backend.desktopRevealRate < 220 || root.backend.desktopRevealProgress >= 1 || root.backend.desktopRevealProgress <= root.revealProgress) {
                root.revealProgress = root.backend.desktopRevealProgress;
                return;
            }
            // Interpolate only toward the newest authoritative sample, never beyond it.
            reveal.from = root.revealProgress;
            reveal.to = root.backend.desktopRevealProgress;
            reveal.start();
        }
    }
    NumberAnimation {
        id: reveal
        target: root
        property: "revealProgress"
        duration: Math.min(50, Math.min(450, root.backend.desktopRevealDurationMs * 0.15) / root.backend.desktopRevealRate)
    }
    NumberAnimation {
        id: handoff
        target: root
        property: "handoffProgress"
        from: 0
        to: 1
        duration: 220
        easing.type: Easing.OutCubic
        onFinished: root.snapRows()
    }
    FontMetrics {
        id: currentMetrics
        font.pixelSize: root.backend.desktopStyle.fontSize
        font.family: root.backend.desktopStyle.effectiveFontFamily
        font.weight: root.backend.desktopStyle.fontWeight
    }
    FontMetrics {
        id: secondMetrics
        font.family: root.backend.desktopStyle.effectiveFontFamily
        font.weight: root.backend.desktopStyle.fontWeight
        font.pixelSize: root.originalRows ? root.backend.desktopStyle.fontSize : Math.max(12, root.backend.desktopStyle.fontSize - 8)
    }
    LyricSurface {
        id: lyricArea
        objectName: "overlayLyricSurface"
        anchors.fill: parent
        anchors.topMargin: root.chromeClearance
        shadowEnabled: root.backend.desktopStyle.shadowEnabled
        shadowColor: root.backend.desktopStyle.shadowColor
        shadowOpacity: root.backend.desktopStyle.shadowOpacity
        shadowBlur: root.backend.desktopStyle.shadowBlur
        shadowOffsetX: root.backend.desktopStyle.shadowOffsetX
        shadowOffsetY: root.backend.desktopStyle.shadowOffsetY
        readonly property real currentHeight: Math.ceil(Math.max(currentMetrics.height, currentRow.implicitHeight)) + 2
        readonly property real secondHeight: Math.ceil(Math.max(secondMetrics.height, secondRow.implicitHeight, incomingRow.implicitHeight)) + 2
        readonly property real rowHeight: Math.max(currentHeight, secondHeight)
        readonly property real rowStride: rowHeight + 8
        contentHeight: root.originalRows ? rowHeight * 2 + 8 : currentHeight + (root.backend.overlayMode !== AppFacade.SingleLine && root.secondText.length > 0 ? secondHeight + 8 : 0)
        LyricRow {
            id: currentRow
            objectName: "overlayCurrentOriginal"
            text: root.currentText
            revealProgress: root.currentRevealProgress
            height: root.originalRows ? lyricArea.rowHeight : lyricArea.currentHeight
            y: root.transitioning ? -lyricArea.rowStride * root.handoffProgress : 0
            opacity: root.transitioning ? 1 - root.handoffProgress : 1
            font.weight: root.backend.desktopStyle.fontWeight
            color: root.currentDimmed ? root.previewColor : root.backend.desktopStyle.activeColor
        }
        LyricRow {
            id: secondRow
            objectName: "overlaySecondLine"
            text: root.secondText
            revealProgress: root.transitioning || !root.originalRows ? root.revealProgress : 0
            height: root.originalRows ? lyricArea.rowHeight : lyricArea.secondHeight
            y: root.transitioning ? lyricArea.rowStride * (1 - root.handoffProgress) : (root.originalRows ? lyricArea.rowStride : lyricArea.currentHeight + 8)
            font.pixelSize: root.originalRows ? root.backend.desktopStyle.fontSize : Math.max(12, root.backend.desktopStyle.fontSize - 8)
            color: root.transitioning ? Qt.rgba(root.previewColor.r + (root.backend.desktopStyle.activeColor.r - root.previewColor.r) * root.handoffProgress, root.previewColor.g + (root.backend.desktopStyle.activeColor.g - root.previewColor.g) * root.handoffProgress, root.previewColor.b + (root.backend.desktopStyle.activeColor.b - root.previewColor.b) * root.handoffProgress, root.previewColor.a + (root.backend.desktopStyle.activeColor.a - root.previewColor.a) * root.handoffProgress) : (root.originalRows ? root.previewColor : root.backend.desktopStyle.translationColor)
            visible: root.backend.overlayMode !== AppFacade.SingleLine && text.length > 0
        }
        LyricRow {
            id: incomingRow
            objectName: "overlayIncomingOriginal"
            text: root.incomingText
            height: lyricArea.rowHeight
            y: lyricArea.rowStride * (2 - root.handoffProgress)
            opacity: root.handoffProgress
            color: root.previewColor
            visible: root.transitioning && text.length > 0
        }
    }
    component LyricRow: DesktopLyricRow {
        width: lyricArea.contentWidth
        font.family: root.backend.desktopStyle.effectiveFontFamily
        font.weight: root.backend.desktopStyle.fontWeight
        font.pixelSize: root.backend.desktopStyle.fontSize
    }
    MouseArea {
        id: dragArea
        objectName: "overlayDragArea"
        anchors.fill: parent
        enabled: !root.backend.clickThrough
        acceptedButtons: Qt.LeftButton
        onPressed: mouse => {
            root.dragReleasedOutside = false;
            root.backend.beginOverlayDrag(mouse.x, mouse.y);
        }
        onPositionChanged: mouse => {
            if (pressed)
                root.backend.updateOverlayDrag(mouse.x, mouse.y);
        }
        onReleased: mouse => {
            root.backend.endOverlayDrag();
            root.dragReleasedOutside = mouse.x < 0 || mouse.y < 0 || mouse.x >= width || mouse.y >= height;
        }
        onCanceled: mouse => {
            root.backend.endOverlayDrag();
            root.dragReleasedOutside = mouse.x < 0 || mouse.y < 0 || mouse.x >= width || mouse.y >= height;
        }
    }
    HoverHandler {
        id: overlayHover
        enabled: !root.backend.clickThrough
        onPointChanged: {
            if (!dragArea.pressed && point.position.x >= 0 && point.position.y >= 0 && point.position.x < root.width && point.position.y < root.height)
                root.dragReleasedOutside = false;
        }
    }
    Rectangle {
        objectName: "overlayHoverBoundary"
        anchors.fill: parent
        anchors.margins: 0.5
        visible: root.chromeVisible
        color: "transparent"
        border.width: 1
        border.color: "#a6b4c6"
        radius: 5
    }
    ToolButton {
        id: lockButton
        objectName: "overlayLockButton"
        anchors.top: parent.top
        anchors.right: parent.right
        anchors.topMargin: 2
        anchors.rightMargin: 4
        width: 32
        height: 32
        visible: root.chromeVisible
        focusPolicy: Qt.NoFocus
        hoverEnabled: true
        icon.source: "qrc:/icons/lock.svg"
        icon.width: 18
        icon.height: 18
        icon.color: "#f4f6fa"
        display: AbstractButton.IconOnly
        Accessible.name: "锁定桌面歌词"
        ToolTip.text: "锁定桌面歌词"
        ToolTip.visible: hovered
        ToolTip.delay: 600
        background: Rectangle {
            radius: 5
            color: lockButton.down ? "#45566d" : lockButton.hovered ? "#344255" : "#25303e"
        }
        onClicked: root.backend.requestOverlayLock()
    }
}
