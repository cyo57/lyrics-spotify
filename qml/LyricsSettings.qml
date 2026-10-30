pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import LyricLinux

Dialog {
    id: root
    required property AppFacade backend
    objectName: "lyricsSettingsDialog"
    title: "设置"
    padding: 24
    property alias section: tabs.currentIndex
    palette.window: "#252529"
    palette.windowText: "#eceff4"
    palette.text: "#eceff4"
    palette.base: "#19191d"
    palette.placeholderText: "#b2bac7"
    palette.button: "#3b3b42"
    palette.buttonText: "#eceff4"
    palette.dark: "#b6c0cf"
    palette.mid: "#505057"
    palette.light: "#414149"
    palette.midlight: "#505057"
    palette.highlight: "#e64d64"
    palette.highlightedText: "#ffffff"
    background: Rectangle {
        color: root.palette.window
        border.color: "#48484f"
        radius: 12
    }
    header: Label {
        text: root.title
        font.pixelSize: 26
        font.weight: Font.DemiBold
        leftPadding: 24
        topPadding: 22
        bottomPadding: 16
    }
    footer: DialogButtonBox {
        leftPadding: 24
        rightPadding: 24
        bottomPadding: 16
        background: Item {}
        QuietButton {
            text: "关闭"
            DialogButtonBox.buttonRole: DialogButtonBox.RejectRole
        }
        onRejected: root.close()
    }
    contentItem: ColumnLayout {
        spacing: 20
        TabBar {
            id: tabs
            objectName: "settingsTabs"
            Layout.fillWidth: true
            spacing: 4
            background: Rectangle {
                color: "#19191d"
                radius: 9
            }
            SettingsTab {
                text: "窗口歌词"
            }
            SettingsTab {
                text: "桌面歌词"
            }
            SettingsTab {
                text: "通用"
            }
        }
        ScrollView {
            id: scroll
            objectName: "settingsScroll"
            Layout.fillWidth: true
            Layout.fillHeight: true
            contentWidth: availableWidth
            clip: true
            ScrollBar.vertical.policy: ScrollBar.AsNeeded
            ColumnLayout {
                width: scroll.availableWidth - 12
                spacing: 18
                AppearanceSettings {
                    visible: tabs.currentIndex === 0
                    Layout.fillWidth: true
                    lyricStyle: root.backend.windowStyle
                    fontFamilies: root.backend.fontFamilies
                    objectPrefix: "window"
                    compact: root.height < 480
                }
                ColumnLayout {
                    visible: tabs.currentIndex === 1
                    Layout.fillWidth: true
                    spacing: 18
                    GridLayout {
                        Layout.fillWidth: true
                        columns: 2
                        columnSpacing: 16
                        Label {
                            text: "桌面歌词"
                        }
                        CheckBox {
                            objectName: "desktopEnableToggle"
                            text: "启用"
                            enabled: root.backend.overlayAvailable
                            checked: root.backend.overlayEnabled
                            onToggled: root.backend.overlayEnabled = checked
                        }
                        Label {
                            text: "显示模式"
                        }
                        ComboBox {
                            objectName: "desktopLyricModeCombo"
                            Layout.fillWidth: true
                            model: ["单行歌词", "双行歌词", "双行歌词（原文+翻译）"]
                            currentIndex: root.backend.overlayMode
                            onActivated: root.backend.overlayMode = currentIndex
                        }
                    }
                    AppearanceSettings {
                        Layout.fillWidth: true
                        lyricStyle: root.backend.desktopStyle
                        fontFamilies: root.backend.fontFamilies
                        objectPrefix: "desktop"
                        compact: root.height < 480
                        desktop: true
                    }
                    Label {
                        text: "位置与鼠标"
                        font.pixelSize: 18
                        font.weight: Font.DemiBold
                    }
                    GridLayout {
                        Layout.fillWidth: true
                        columns: 2
                        columnSpacing: 16
                        Label {
                            text: "锁定桌面歌词"
                        }
                        CheckBox {
                            objectName: "desktopClickThroughToggle"
                            text: "启用"
                            enabled: root.backend.overlayAvailable
                            checked: root.backend.clickThrough
                            onToggled: root.backend.clickThrough = checked
                        }
                        Label {
                            Layout.columnSpan: 2
                            Layout.fillWidth: true
                            text: "锁定后鼠标可操作下方窗口；解锁后可拖动歌词，也可在下方调整位置。"
                            color: "#b6c0cf"
                            wrapMode: Text.Wrap
                        }
                        Label {
                            text: "显示器"
                        }
                        ComboBox {
                            Layout.fillWidth: true
                            model: root.backend.screens
                            currentIndex: Math.max(0, root.backend.screens.indexOf(root.backend.screenName))
                            onActivated: root.backend.screenName = currentText
                        }
                        Label {
                            text: "水平位置"
                        }
                        SpinBox {
                            from: 0
                            to: 10000
                            stepSize: 10
                            editable: true
                            value: root.backend.overlayX
                            onValueModified: root.backend.moveOverlay(value, root.backend.overlayY)
                        }
                        Label {
                            text: "垂直位置"
                        }
                        SpinBox {
                            objectName: "desktopVerticalPosition"
                            from: 0
                            to: 10000
                            stepSize: 10
                            editable: true
                            value: root.backend.overlayY
                            onValueModified: root.backend.moveOverlay(root.backend.overlayX, value)
                        }
                    }
                    Label {
                        Layout.fillWidth: true
                        text: root.backend.overlayError
                        visible: text.length > 0
                        color: "#edbb82"
                        wrapMode: Text.Wrap
                    }
                }
                ColumnLayout {
                    visible: tabs.currentIndex === 2
                    Layout.fillWidth: true
                    spacing: 14
                    Label {
                        text: "播放器"
                        font.pixelSize: 18
                        font.weight: Font.DemiBold
                    }
                    PlayerPicker {
                        objectName: "playerSelector"
                        Layout.fillWidth: true
                        model: root.backend.players
                        textRole: "name"
                        valueRole: "service"
                        currentIndex: root.backend.selectedPlayerIndex
                        maximumPopupHeight: Math.max(80, root.height - 180)
                        onActivated: root.backend.selectPlayer(String(currentValue))
                    }
                    CheckBox {
                        objectName: "showPlaybackControlsToggle"
                        text: "显示播放控制"
                        checked: root.backend.showPlaybackControls
                        onToggled: root.backend.showPlaybackControls = checked
                    }
                    Label {
                        Layout.fillWidth: true
                        text: root.backend.transportHint
                        textFormat: Text.PlainText
                        visible: text.length > 0
                        color: "#b6c0cf"
                        wrapMode: Text.Wrap
                    }
                    Label {
                        Layout.topMargin: 12
                        text: "歌曲与存储"
                        font.pixelSize: 18
                        font.weight: Font.DemiBold
                    }
                    Label {
                        Layout.fillWidth: true
                        text: "歌曲来源、歌词绑定与时间调整由两个视图共同使用。在“查找歌词”中修正当前歌曲。"
                        color: "#b6c0cf"
                        wrapMode: Text.Wrap
                    }
                    QuietButton {
                        text: "清理下载缓存"
                        onClicked: root.backend.clearCache()
                    }
                    Label {
                        Layout.fillWidth: true
                        text: root.backend.persistenceStatus
                        wrapMode: Text.Wrap
                    }
                }
            }
        }
    }
    component SettingsTab: TabButton {
        id: tab
        implicitHeight: 38
        contentItem: Text {
            text: tab.text
            font.pixelSize: 13
            font.weight: tab.checked ? Font.DemiBold : Font.Normal
            color: tab.checked ? "#ffffff" : "#c6c6cf"
            horizontalAlignment: Text.AlignHCenter
            verticalAlignment: Text.AlignVCenter
        }
        background: Rectangle {
            radius: 7
            color: tab.checked ? "#494950" : tab.hovered ? "#303036" : "transparent"
            border.width: tab.visualFocus ? 2 : 0
            border.color: "#f5b7c0"
        }
    }
}
