pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import QtQuick.Dialogs
import QtQuick.Effects
import LyricLinux

ApplicationWindow {
    id: root
    required property AppFacade backend
    readonly property bool wide: width >= 880 && height >= 520
    property bool correctionOpen: false
    width: 1120
    height: 760
    minimumWidth: 640
    minimumHeight: 400
    visible: true
    title: Qt.platform.os === "windows" ? "Lyric Windows" : "Lyric Linux"
    onClosing: function (close) {
        if (close.accepted)
            Qt.quit();
    }
    color: "#19191d"
    palette.windowText: "#eceff4"
    palette.text: "#eceff4"
    palette.buttonText: "#eceff4"
    palette.base: "#242428"
    palette.placeholderText: "#b2bac7"
    palette.button: "#39393e"
    palette.dark: "#b6c0cf"
    palette.mid: "#505057"
    palette.light: "#414149"
    palette.midlight: "#505057"
    palette.highlight: "#e64d64"
    palette.highlightedText: "#ffffff"
    function sampleCover() {
        if (visible && cover.status === Image.Ready)
            backend.sampleArtwork(cover);
    }
    Connections {
        target: root.backend
        function onPlayerChanged() {
            Qt.callLater(root.sampleCover);
        }
    }
    onVisibleChanged: {
        if (visible)
            Qt.callLater(root.sampleCover);
    }
    function openSettings(section: int) {
        settingsDialog.section = section;
        settingsDialog.open();
    }
    function openSearch() {
        root.correctionOpen = true;
        Qt.callLater(function () {
            searchField.forceActiveFocus();
        });
    }
    ArtworkAtmosphere {
        anchors.fill: parent
        primaryColor: root.backend.artworkColor
        secondaryColor: root.backend.artworkSecondaryColor
    }
    FileDialog {
        id: importDialog
        title: "导入 LRC 歌词"
        nameFilters: ["LRC 歌词 (*.lrc)", "文本歌词 (*.txt)"]
        onAccepted: root.backend.importLrc(selectedFile)
    }
    LyricsSettings {
        id: settingsDialog
        backend: root.backend
        anchors.centerIn: parent
        width: Math.min(root.width - 32, 620)
        height: Math.min(root.height - 32, 660)
    }
    ColumnLayout {
        width: Math.min(parent.width - (root.wide ? 96 : 32), 1120)
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.top: parent.top
        anchors.bottom: parent.bottom
        anchors.topMargin: root.wide ? 20 : 8
        anchors.bottomMargin: root.wide ? 18 : 8
        spacing: root.wide ? 20 : 10
        Item {
            id: readingBody
            Layout.fillWidth: true
            Layout.fillHeight: true
            Item {
                id: songIdentity
                x: 0
                y: 0
                width: root.wide ? Math.min(400, readingBody.width * 0.38) : readingBody.width
                height: root.wide ? readingBody.height : 64
                Rectangle {
                    id: coverFrame
                    x: 0
                    y: root.wide ? Math.max(0, (songIdentity.height - width - songText.height - 22) / 2) : 0
                    width: root.wide ? Math.min(songIdentity.width, Math.max(0, songIdentity.height - songText.height - 22)) : 60
                    height: width
                    radius: root.wide ? 12 : 6
                    color: "#20ffffff"
                    Image {
                        id: cover
                        objectName: "artworkImage"
                        anchors.fill: parent
                        source: root.backend.artwork
                        fillMode: Image.PreserveAspectCrop
                        asynchronous: true
                        layer.enabled: GraphicsInfo.api !== GraphicsInfo.Software
                        layer.effect: MultiEffect {
                            maskEnabled: true
                            maskSource: coverMask
                        }
                        visible: status === Image.Ready
                        onStatusChanged: {
                            if (status === Image.Ready)
                                Qt.callLater(root.sampleCover);
                            else if (status === Image.Error || status === Image.Null)
                                root.backend.resetArtworkPalette();
                        }
                    }
                    Rectangle {
                        id: coverMask
                        anchors.fill: parent
                        radius: coverFrame.radius
                        antialiasing: true
                        layer.enabled: GraphicsInfo.api !== GraphicsInfo.Software
                        visible: false
                    }
                    Label {
                        anchors.centerIn: parent
                        visible: cover.status !== Image.Ready
                        text: root.wide ? "暂无封面" : "歌词"
                        font.pixelSize: root.wide ? 18 : 14
                        font.weight: Font.Light
                        color: "#b9c4d0"
                    }
                }
                Column {
                    id: songText
                    objectName: "songMetadata"
                    x: root.wide ? 0 : 76
                    y: root.wide ? coverFrame.y + coverFrame.height + 22 : 4
                    width: root.wide ? songIdentity.width : songIdentity.width - 76
                    spacing: 6
                    Label {
                        width: parent.width
                        text: root.backend.title || "等待正在播放的歌曲"
                        textFormat: Text.PlainText
                        font.pixelSize: root.wide ? 24 : 18
                        font.weight: Font.DemiBold
                        wrapMode: root.wide ? Text.Wrap : Text.NoWrap
                        maximumLineCount: 2
                        elide: Text.ElideRight
                    }
                    Label {
                        width: parent.width
                        text: root.backend.artist || "打开播放器，或搜索歌词进行预览"
                        textFormat: Text.PlainText
                        color: "#b9c4d0"
                        font.pixelSize: 14
                        elide: Text.ElideRight
                    }
                }
            }
            Item {
                id: lyricReading
                x: root.wide ? songIdentity.width + Math.max(64, readingBody.width * 0.085) : 0
                y: root.wide ? 0 : 76
                width: readingBody.width - x
                height: readingBody.height - y
                ListView {
                    id: lyricList
                    objectName: "lyricList"
                    property bool followPlayback: true
                    onWidthChanged: Qt.callLater(lyricList.followCurrentLine)
                    onHeightChanged: Qt.callLater(lyricList.followCurrentLine)
                    Component.onCompleted: Qt.callLater(lyricList.followCurrentLine)
                    property int browseRevision: 0
                    property int requestedBrowseRevision: -1
                    function suspendFollow() {
                        ++browseRevision;
                        followPlayback = false;
                        scrollAnimation.stop();
                    }
                    onDraggingChanged: {
                        if (dragging) {
                            suspendFollow();
                        }
                    }
                    anchors.fill: parent
                    anchors.topMargin: 4
                    anchors.bottomMargin: 4
                    anchors.rightMargin: root.wide ? 16 : 8
                    anchors.leftMargin: root.wide ? 0 : 8
                    clip: true
                    spacing: Math.max(30, root.backend.windowStyle.fontSize * 0.9)
                    topMargin: height * 0.36
                    bottomMargin: height * 0.55
                    model: root.backend.lyrics
                    currentIndex: followPlayback ? root.backend.activeLine : -1
                    // contentY has one owner. Qt's highlight must never move the view.
                    highlightFollowsCurrentItem: false
                    highlightRangeMode: ListView.NoHighlightRange
                    delegate: WindowLyricRow {
                        id: lyricDelegate
                        objectName: "lyricRow" + index
                        required property int index
                        required original
                        required translation
                        required property string documentToken
                        width: lyricList.width - 12
                        lyricStyle: root.backend.windowStyle
                        current: index === root.backend.activeLine
                        browsing: !lyricList.followPlayback || root.backend.activeLine < 0
                        distance: Math.abs(index - root.backend.activeLine)
                        TapHandler {
                            objectName: "lyricTap" + lyricDelegate.index
                            enabled: !root.backend.previewing
                            acceptedButtons: Qt.LeftButton
                            gesturePolicy: TapHandler.DragThreshold
                            onTapped: {
                                if (lyricList.dragging || lyricList.flicking)
                                    return;
                                lyricList.requestedBrowseRevision = lyricList.browseRevision;
                                root.backend.seekLyric(lyricDelegate.index, lyricDelegate.documentToken);
                            }
                        }
                    }
                    WheelHandler {
                        target: null
                        blocking: false
                        acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad
                        onWheel: function (event) {
                            lyricList.suspendFollow();
                        }
                    }
                    ScrollBar.vertical: ScrollBar {
                        onPressedChanged: {
                            if (pressed) {
                                lyricList.suspendFollow();
                            }
                        }
                    }
                    NumberAnimation {
                        id: scrollAnimation
                        target: lyricList
                        property: "contentY"
                        duration: 420
                        easing.type: Easing.OutCubic
                    }
                    function followCurrentLine() {
                        moveToCurrentLine(false);
                    }
                    function moveToCurrentLine(animate: bool) {
                        scrollAnimation.stop();
                        if (root.backend.activeLine < 0 || !followPlayback || dragging || flicking)
                            return;
                        forceLayout();
                        let item = itemAtIndex(root.backend.activeLine);
                        if (!item) {
                            positionViewAtIndex(root.backend.activeLine, ListView.Beginning);
                            forceLayout();
                            item = itemAtIndex(root.backend.activeLine);
                        }
                        if (!item)
                            return;
                        // A tall phrase starts below the fade, never halfway above the viewport.
                        const edgeInset = root.wide ? 56 : 32;
                        const inset = Math.min(height * 0.36, Math.max(edgeInset, height - item.height - edgeInset));
                        const targetY = Math.max(originY - topMargin, Math.min(item.y - inset, originY + contentHeight - height + bottomMargin));
                        if (animate && Math.abs(contentY - targetY) > 1) {
                            scrollAnimation.to = targetY;
                            scrollAnimation.restart();
                        } else {
                            contentY = targetY;
                        }
                    }
                    Connections {
                        target: root.backend.windowStyle
                        function onChanged() {
                            scrollAnimation.stop();
                            Qt.callLater(lyricList.followCurrentLine);
                        }
                    }
                    Connections {
                        target: root.backend.lyrics
                        function onModelReset() {
                            scrollAnimation.stop();
                            Qt.callLater(lyricList.followCurrentLine);
                        }
                    }
                    Connections {
                        target: root.backend
                        function onWindowPresentationChanged(continuousProgress: bool) {
                            lyricList.moveToCurrentLine(continuousProgress);
                        }
                        function onSeekSucceeded() {
                            if (lyricList.requestedBrowseRevision !== lyricList.browseRevision)
                                return;
                            lyricList.followPlayback = true;
                            lyricList.followCurrentLine();
                        }
                    }
                }
                LyricEdgeFade {
                    x: lyricList.x
                    y: lyricList.y
                    width: lyricList.width
                    height: lyricList.height
                    sourceItem: lyricList
                    fadeHeight: root.wide ? 48 : 24
                }
                QuietButton {
                    objectName: "followPlaybackButton"
                    anchors.right: parent.right
                    anchors.bottom: parent.bottom
                    anchors.margins: 12
                    text: "跟随播放"
                    visible: !lyricList.followPlayback
                    onClicked: {
                        lyricList.cancelFlick();
                        lyricList.followPlayback = true;
                        lyricList.moveToCurrentLine(true);
                    }
                }
                Column {
                    anchors.centerIn: parent
                    width: Math.min(parent.width - 32, 380)
                    spacing: 12
                    visible: lyricList.count === 0 && root.backend.plainText.length === 0
                    Label {
                        width: parent.width
                        text: root.backend.title.length ? "暂无歌词" : "让音乐开始"
                        font.pixelSize: root.wide ? 30 : 24
                        font.weight: Font.Bold
                        wrapMode: Text.Wrap
                    }
                    Label {
                        width: parent.width
                        text: root.backend.title.length ? root.backend.status : "在播放器中播放歌曲，或搜索歌词进行预览。"
                        textFormat: Text.PlainText
                        color: "#c8c8ce"
                        font.pixelSize: 14
                        wrapMode: Text.Wrap
                    }
                    QuietButton {
                        objectName: "emptySearchButton"
                        text: root.backend.title.length ? "查找歌词" : "搜索歌词"
                        onClicked: root.openSearch()
                    }
                }
                ScrollView {
                    id: plainLyrics
                    anchors.fill: parent
                    anchors.margins: root.wide ? 28 : 8
                    contentWidth: availableWidth
                    clip: true
                    visible: root.backend.plainText.length > 0
                    Label {
                        text: root.backend.plainText
                        textFormat: Text.PlainText
                        width: plainLyrics.availableWidth
                        lineHeight: 1.3
                        wrapMode: Text.Wrap
                        font.pixelSize: root.backend.windowStyle.fontSize
                        font.family: root.backend.windowStyle.effectiveFontFamily
                        font.weight: root.backend.windowStyle.fontWeight
                        color: root.backend.windowStyle.activeColor
                    }
                }
            }
        }
        Item {
            id: controlDock
            Layout.fillWidth: true
            Layout.preferredHeight: 44 + (root.width < 880 && root.backend.showPlaybackControls ? 52 : 0)
            Item {
                objectName: "transportProximityArea"
                z: 1
                anchors.horizontalCenter: parent.horizontalCenter
                y: transport.y - 72
                width: Math.min(parent.width, 360)
                height: 144
                HoverHandler {
                    id: transportProximity
                    objectName: "transportProximityHandler"
                    enabled: root.backend.showPlaybackControls && !transport.holding
                    blocking: false
                }
            }
            RowLayout {
                anchors.left: parent.left
                anchors.bottom: parent.bottom
                height: 44
                spacing: 4
                ToolbarToggle {
                    objectName: "desktopToolbarButton"
                    text: "桌面歌词"
                    enabled: root.backend.overlayAvailable
                    checked: root.backend.overlayEnabled
                    Accessible.description: enabled ? (checked ? "桌面歌词已显示" : "桌面歌词已隐藏") : root.backend.overlayError
                    ToolTip.text: enabled ? (checked ? "隐藏桌面歌词" : "显示桌面歌词") : root.backend.overlayError
                    onToggled: root.backend.overlayEnabled = checked
                }
                ToolbarToggle {
                    objectName: "desktopLockToolbarButton"
                    text: "锁定桌面歌词"
                    enabled: root.backend.overlayAvailable
                    checked: root.backend.clickThrough
                    Accessible.description: enabled ? (checked ? "已锁定，鼠标操作下方窗口" : "已解锁，可拖动桌面歌词") : root.backend.overlayError
                    ToolTip.text: enabled ? (checked ? "解锁后可拖动桌面歌词" : "锁定后鼠标操作下方窗口") : root.backend.overlayError
                    onToggled: root.backend.clickThrough = checked
                }
            }
            RowLayout {
                id: transport
                objectName: "playbackControls"
                anchors.horizontalCenter: parent.horizontalCenter
                y: root.width < 880 ? 0 : (parent.height - height) / 2
                height: 44
                spacing: 10
                visible: root.backend.showPlaybackControls
                property bool holding: false
                readonly property bool revealed: transportProximity.hovered || previousButton.hovered || playButton.hovered || nextButton.hovered || previousButton.visualFocus || playButton.visualFocus || nextButton.visualFocus || holding
                opacity: revealed ? 1 : 0
                Behavior on opacity {
                    NumberAnimation {
                        duration: 180
                        easing.type: Easing.OutCubic
                    }
                }
                IconButton {
                    id: previousButton
                    objectName: "previousTrackButton"
                    text: "上一首"
                    icon.source: "qrc:/icons/previous.svg"
                    enabled: root.backend.canGoPrevious && !root.backend.transportPending
                    unavailableReason: root.backend.transportHint || "播放器不支持上一首"
                    onPressed: transport.holding = true
                    onReleased: transport.holding = false
                    onCanceled: transport.holding = false
                    onClicked: root.backend.previousTrack()
                }
                IconButton {
                    id: playButton
                    objectName: "playPauseButton"
                    text: root.backend.playbackPlaying ? "暂停" : "播放"
                    icon.source: root.backend.playbackPlaying ? "qrc:/icons/pause.svg" : "qrc:/icons/play.svg"
                    emphasized: true
                    enabled: root.backend.canPlayPause && !root.backend.transportPending
                    unavailableReason: root.backend.transportHint || (root.backend.playbackPlaying ? "播放器不支持暂停" : "播放器不支持播放")
                    onPressed: transport.holding = true
                    onReleased: transport.holding = false
                    onCanceled: transport.holding = false
                    onClicked: root.backend.togglePlayback()
                }
                IconButton {
                    id: nextButton
                    objectName: "nextTrackButton"
                    text: "下一首"
                    icon.source: "qrc:/icons/next.svg"
                    enabled: root.backend.canGoNext && !root.backend.transportPending
                    unavailableReason: root.backend.transportHint || "播放器不支持下一首"
                    onPressed: transport.holding = true
                    onReleased: transport.holding = false
                    onCanceled: transport.holding = false
                    onClicked: root.backend.nextTrack()
                }
            }
            RowLayout {
                anchors.right: parent.right
                anchors.bottom: parent.bottom
                height: 44
                spacing: 6
                IconButton {
                    objectName: "correctionButton"
                    text: root.correctionOpen ? "返回歌词" : "查找歌词"
                    icon.source: "qrc:/icons/search.svg"
                    active: root.correctionOpen
                    onClicked: {
                        if (root.correctionOpen)
                            root.correctionOpen = false;
                        else
                            root.openSearch();
                    }
                }
                IconButton {
                    objectName: "settingsButton"
                    text: "设置"
                    icon.source: "qrc:/icons/settings.svg"
                    onClicked: root.openSettings(2)
                }
            }
        }
        Label {
            id: footerStatus
            objectName: "footerStatus"
            readonly property string fullStatus: [root.backend.playerNotice, root.backend.transportStatus, root.backend.syncStatus, root.backend.seekStatus, root.backend.status, root.backend.playerNotice.length || root.backend.canSeek ? "" : root.backend.seekHint].filter(function (message, index, messages) {
                return message.length > 0 && messages.indexOf(message) === index;
            }).join(" · ")
            Layout.fillWidth: true
            Layout.minimumHeight: 20
            Layout.preferredHeight: 20
            Layout.maximumHeight: 20
            text: fullStatus.replace(/\s+/g, " ").trim()
            textFormat: Text.PlainText
            wrapMode: Text.NoWrap
            maximumLineCount: 1
            elide: Text.ElideRight
            verticalAlignment: Text.AlignVCenter
            color: root.backend.playerNotice.length || root.backend.transportStatus.length || root.backend.syncStatus.length || root.backend.seekStatus.length ? "#edbb82" : "#b9c4d0"
            font.pixelSize: 12
            ToolTip.visible: statusHover.hovered
            ToolTip.delay: 650
            ToolTip.text: fullStatus
            HoverHandler {
                id: statusHover
                blocking: false
            }
        }
    }
    Drawer {
        id: correction
        objectName: "lyricCorrectionPanel"
        edge: Qt.RightEdge
        width: Math.min(root.width - 24, 480)
        height: root.height
        modal: false
        dim: false
        visible: root.correctionOpen
        onClosed: root.correctionOpen = false
        background: Rectangle {
            color: "#252529"
        }
        ScrollView {
            id: correctionScroll
            anchors.fill: parent
            anchors.margins: 28
            contentWidth: availableWidth
            clip: true
            ScrollBar.vertical.policy: ScrollBar.AsNeeded
            ColumnLayout {
                width: correctionScroll.availableWidth - 12
                height: Math.max(implicitHeight, correctionScroll.availableHeight)
                spacing: 18
                RowLayout {
                    Layout.fillWidth: true
                    Label {
                        text: "查找歌词"
                        font.pixelSize: 26
                        font.weight: Font.DemiBold
                        Layout.fillWidth: true
                    }
                    QuietButton {
                        text: "关闭"
                        flat: true
                        onClicked: root.correctionOpen = false
                    }
                }
                RowLayout {
                    Layout.fillWidth: true
                    TextField {
                        id: searchField
                        objectName: "lyricSearchField"
                        Layout.fillWidth: true
                        placeholderText: "搜索歌名或歌手"
                        Accessible.name: "搜索歌名或歌手"
                        selectByMouse: true
                        onAccepted: root.backend.search(text)
                    }
                    QuietButton {
                        text: "搜索"
                        onClicked: root.backend.search(searchField.text)
                    }
                }
                RowLayout {
                    QuietButton {
                        objectName: "retryMatchButton"
                        text: "重新匹配"
                        enabled: root.backend.playerAvailable
                        onClicked: root.backend.retry()
                    }
                    QuietButton {
                        objectName: "importLrcButton"
                        text: "导入 LRC"
                        onClicked: importDialog.open()
                    }
                }
                Label {
                    text: root.backend.status
                    Layout.fillWidth: true
                    wrapMode: Text.Wrap
                    color: "#b9c4d0"
                }
                ListView {
                    id: candidateList
                    objectName: "candidateList"
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    Layout.minimumHeight: 100
                    Layout.preferredHeight: Math.max(180, correction.height * 0.34)
                    clip: true
                    spacing: 2
                    model: root.backend.candidates
                    delegate: ItemDelegate {
                        id: candidateDelegate
                        required property int index
                        required property var modelData
                        width: candidateList.width
                        implicitHeight: candidateContent.implicitHeight + 28
                        leftPadding: 12
                        rightPadding: 12
                        topPadding: 14
                        bottomPadding: 14
                        Accessible.name: modelData.title + "，" + modelData.artists + "，" + modelData.album + "，" + modelData.duration + "，" + modelData.source
                        onClicked: root.backend.chooseCandidate(index)
                        background: Rectangle {
                            radius: 8
                            color: candidateDelegate.down ? "#28ffffff" : candidateDelegate.hovered || candidateDelegate.visualFocus ? "#15ffffff" : "transparent"
                            border.width: candidateDelegate.visualFocus ? 1 : 0
                            border.color: "#f5b7c0"
                        }
                        contentItem: ColumnLayout {
                            id: candidateContent
                            spacing: 5
                            RowLayout {
                                Layout.fillWidth: true
                                Label {
                                    text: candidateDelegate.modelData.title
                                    textFormat: Text.PlainText
                                    font.pixelSize: 16
                                    font.weight: Font.DemiBold
                                    wrapMode: Text.Wrap
                                    Layout.fillWidth: true
                                }
                                Label {
                                    text: candidateDelegate.modelData.duration
                                    textFormat: Text.PlainText
                                    color: "#bdbdc5"
                                    font.pixelSize: 12
                                }
                            }
                            Label {
                                text: candidateDelegate.modelData.artists
                                textFormat: Text.PlainText
                                color: "#d1d1d7"
                                Layout.fillWidth: true
                                wrapMode: Text.Wrap
                                font.pixelSize: 13
                            }
                            Label {
                                text: candidateDelegate.modelData.album + " · " + candidateDelegate.modelData.source
                                textFormat: Text.PlainText
                                color: "#bdbdc5"
                                Layout.fillWidth: true
                                wrapMode: Text.Wrap
                                font.pixelSize: 12
                            }
                        }
                    }
                    Label {
                        anchors.centerIn: parent
                        width: parent.width - 24
                        visible: candidateList.count === 0
                        text: "输入歌名或歌手搜索并预览歌词，\n也可以导入本地 LRC 文件。"
                        color: "#bdbdc5"
                        font.pixelSize: 14
                        horizontalAlignment: Text.AlignHCenter
                        wrapMode: Text.Wrap
                    }
                    ScrollBar.vertical: ScrollBar {}
                }
                Rectangle {
                    Layout.fillWidth: true
                    implicitHeight: 1
                    color: "#18ffffff"
                }
                Label {
                    text: "同步与匹配"
                    font.pixelSize: 18
                    font.weight: Font.DemiBold
                }
                RowLayout {
                    Layout.fillWidth: true
                    Label {
                        Layout.fillWidth: true
                        text: "歌词提前（毫秒）"
                    }
                    SpinBox {
                        objectName: "lyricAdvance"
                        from: -30000
                        to: 30000
                        stepSize: 100
                        editable: true
                        enabled: root.backend.playerAvailable
                        value: root.backend.advanceMs
                        onValueModified: root.backend.advanceMs = value
                    }
                }
                RowLayout {
                    QuietButton {
                        text: "恢复零偏移"
                        enabled: root.backend.playerAvailable
                        onClicked: root.backend.advanceMs = 0
                    }
                    QuietButton {
                        text: "重置歌曲绑定"
                        enabled: root.backend.playerAvailable
                        onClicked: root.backend.resetBinding()
                    }
                }
                Label {
                    text: root.backend.persistenceStatus
                    Layout.fillWidth: true
                    wrapMode: Text.Wrap
                    visible: text.length > 0
                    color: "#b9c4d0"
                }
            }
        }
    }
}
