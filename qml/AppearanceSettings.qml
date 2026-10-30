pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import QtQuick.Dialogs
import LyricLinux

Item {
    id: root
    objectName: objectPrefix + "AppearanceEditor"
    required property LyricStyle lyricStyle
    required property list<string> fontFamilies
    required property string objectPrefix
    property bool desktop: false
    property bool compact: false
    property int colorTarget: 0
    property color colorDraft: lyricStyle.activeColor
    readonly property color previewActive: colorDialog.visible && colorTarget === 0 ? colorDraft : lyricStyle.activeColor
    readonly property color previewInactive: colorDialog.visible && colorTarget === 1 ? colorDraft : lyricStyle.inactiveColor
    readonly property color previewTranslation: colorDialog.visible && colorTarget === 2 ? colorDraft : lyricStyle.translationColor
    readonly property color previewShadow: colorDialog.visible && colorTarget === 3 ? colorDraft : lyricStyle.shadowColor
    implicitHeight: contentLayout.implicitHeight
    function beginColorSelection(target: int) {
        colorTarget = target;
        colorDraft = target === 0 ? lyricStyle.activeColor : target === 1 ? lyricStyle.inactiveColor : target === 2 ? lyricStyle.translationColor : lyricStyle.shadowColor;
        colorDialog.selectedColor = colorDraft;
        colorDialog.open();
    }
    function applyImmersivePreset() {
        if (desktop)
            return;
        colorDialog.reject();
        // The explicit preset changes only window typography/colors, keeping family and translation choice.
        lyricStyle.fontSize = 38;
        lyricStyle.fontWeight = 700;
        lyricStyle.activeColor = "#ffffff";
        lyricStyle.inactiveColor = "#b6becb";
        lyricStyle.translationColor = "#d6dce5";
    }
    ColorDialog {
        id: colorDialog
        objectName: root.objectPrefix + "ColorDialog"
        title: "选择" + ["当前行", "其他行", "翻译", "阴影"][root.colorTarget] + "颜色"
        options: ColorDialog.DontUseNativeDialog
        onSelectedColorChanged: root.colorDraft = selectedColor
        onAccepted: {
            if (root.colorTarget === 0)
                root.lyricStyle.activeColor = selectedColor;
            else if (root.colorTarget === 1)
                root.lyricStyle.inactiveColor = selectedColor;
            else if (root.colorTarget === 2)
                root.lyricStyle.translationColor = selectedColor;
            else
                root.lyricStyle.shadowColor = selectedColor;
        }
    }
    ColumnLayout {
        id: contentLayout
        width: root.width
        spacing: 20
        Rectangle {
            Layout.fillWidth: true
            implicitHeight: root.desktop ? sample.implicitHeight + (root.compact ? 0 : 16) : windowSample.height + 48
            radius: 10
            color: "#19191d"
            LyricSurface {
                id: sample
                objectName: root.desktop ? root.objectPrefix + "StylePreview" : ""
                visible: root.desktop
                anchors.horizontalCenter: parent.horizontalCenter
                // Keep font and shadow pixels faithful; the settings panel scrolls at small heights.
                y: root.compact ? 0 : 8
                width: parent.width
                height: implicitHeight
                shadowEnabled: root.desktop && root.lyricStyle.shadowEnabled
                shadowColor: root.previewShadow
                shadowOpacity: opacitySlider.value
                shadowBlur: blurSlider.value
                shadowOffsetX: root.lyricStyle.shadowOffsetX
                shadowOffsetY: root.lyricStyle.shadowOffsetY
                contentHeight: sampleRows.height
                Column {
                    id: sampleRows
                    width: sample.contentWidth
                    spacing: 8
                    PreviewRow {
                        objectName: root.desktop ? root.objectPrefix + "ActiveSample" : ""
                        text: "此刻，听见每一句"
                        color: root.previewActive
                    }
                    PreviewRow {
                        text: "Let the music stay with you"
                        font.pixelSize: Math.max(12, root.lyricStyle.fontSize - 8)
                        color: root.previewTranslation
                        visible: root.lyricStyle.translationVisible
                    }
                    PreviewRow {
                        text: "下一句，慢慢浮现"
                        color: root.previewInactive
                    }
                }
            }
            Column {
                id: windowSample
                objectName: root.desktop ? "" : root.objectPrefix + "StylePreview"
                visible: !root.desktop
                x: 24
                y: 24
                width: parent.width - 48
                spacing: Math.max(28, root.lyricStyle.fontSize * 0.95)
                WindowLyricRow {
                    objectName: root.desktop ? "" : root.objectPrefix + "ActiveSample"
                    width: windowSample.width
                    lyricStyle: root.lyricStyle
                    original: "此刻，听见每一句"
                    translation: "Let the music stay with you"
                    current: true
                    activeColor: root.previewActive
                    translationColor: root.previewTranslation
                }
                WindowLyricRow {
                    width: windowSample.width
                    lyricStyle: root.lyricStyle
                    original: "下一句，慢慢浮现"
                    inactiveColor: root.previewInactive
                    distance: 1
                }
            }
        }
        QuietButton {
            objectName: root.objectPrefix + "ImmersivePreset"
            visible: !root.desktop
            text: "应用沉浸阅读预设"
            onClicked: root.applyImmersivePreset()
        }
        GridLayout {
            Layout.fillWidth: true
            columns: 2
            columnSpacing: 16
            rowSpacing: 16
            Label {
                text: "字体"
            }
            ColumnLayout {
                Layout.fillWidth: true
                spacing: 6
                TextField {
                    id: fontSearch
                    objectName: root.objectPrefix + "FontSearch"
                    Layout.fillWidth: true
                    placeholderText: "搜索已安装字体"
                    Accessible.name: "搜索已安装字体"
                }
                ComboBox {
                    id: fontCombo
                    objectName: root.objectPrefix + "FontCombo"
                    Layout.fillWidth: true
                    model: ["系统默认"].concat(root.fontFamilies.filter(function (family) {
                        return family.toLocaleLowerCase().indexOf(fontSearch.text.toLocaleLowerCase()) >= 0;
                    }))
                    currentIndex: root.lyricStyle.fontFamily.length === 0 ? 0 : find(root.lyricStyle.fontFamily)
                    displayText: root.lyricStyle.fontFamily || "系统默认"
                    Accessible.name: "选择字体"
                    onActivated: root.lyricStyle.fontFamily = currentIndex === 0 ? "" : currentText
                }
            }
            Label {
                Layout.columnSpan: 2
                Layout.fillWidth: true
                visible: root.lyricStyle.fontMissing
                text: "未找到“" + root.lyricStyle.fontFamily + "”，当前使用系统字体。"
                textFormat: Text.PlainText
                wrapMode: Text.Wrap
                color: "#edbb82"
            }
            Label {
                text: "字号"
            }
            SpinBox {
                objectName: root.objectPrefix + "FontSize"
                from: 12
                to: 72
                editable: true
                value: root.lyricStyle.fontSize
                onValueModified: root.lyricStyle.fontSize = value
            }
            Label {
                text: "字重"
            }
            ComboBox {
                objectName: root.objectPrefix + "FontWeight"
                Layout.fillWidth: true
                model: ["极细", "特细", "细体", "常规", "中等", "半粗", "粗体", "特粗", "黑体"]
                readonly property list<int> weights: [100, 200, 300, 400, 500, 600, 700, 800, 900]
                currentIndex: Math.max(0, weights.indexOf(root.lyricStyle.fontWeight))
                displayText: weights.indexOf(root.lyricStyle.fontWeight) >= 0 ? currentText : String(root.lyricStyle.fontWeight)
                onActivated: root.lyricStyle.fontWeight = weights[currentIndex]
            }
            Label {
                text: "当前行"
            }
            ColorButton {
                objectName: root.objectPrefix + "ActiveColorButton"
                swatchColor: root.previewActive
                onClicked: root.beginColorSelection(0)
            }
            Label {
                text: "其他行"
            }
            ColorButton {
                objectName: root.objectPrefix + "InactiveColorButton"
                swatchColor: root.previewInactive
                onClicked: root.beginColorSelection(1)
            }
            Label {
                text: "翻译"
            }
            ColorButton {
                objectName: root.objectPrefix + "TranslationColorButton"
                swatchColor: root.previewTranslation
                onClicked: root.beginColorSelection(2)
            }
            Label {
                text: "显示翻译"
            }
            CheckBox {
                objectName: root.objectPrefix + "TranslationToggle"
                text: "显示已有翻译"
                checked: root.lyricStyle.translationVisible
                onToggled: root.lyricStyle.translationVisible = checked
            }
        }
        CheckBox {
            objectName: root.objectPrefix + "ShadowEnabled"
            visible: root.desktop
            text: "歌词阴影"
            checked: root.lyricStyle.shadowEnabled
            onToggled: root.lyricStyle.shadowEnabled = checked
        }
        QuietButton {
            id: advanced
            objectName: root.objectPrefix + "ShadowAdvanced"
            visible: root.desktop
            text: checked ? "收起阴影细节" : "调整阴影细节"
            checkable: true
            flat: true
        }
        GridLayout {
            Layout.fillWidth: true
            columns: 2
            columnSpacing: 16
            visible: root.desktop && advanced.checked
            enabled: root.lyricStyle.shadowEnabled
            Label {
                text: "阴影颜色"
            }
            ColorButton {
                objectName: root.objectPrefix + "ShadowColorButton"
                swatchColor: root.previewShadow
                onClicked: root.beginColorSelection(3)
            }
            Label {
                text: "不透明度"
            }
            RowLayout {
                Layout.fillWidth: true
                DraftSlider {
                    id: opacitySlider
                    objectName: root.objectPrefix + "ShadowOpacity"
                    savedValue: root.lyricStyle.shadowOpacity
                    onCommitted: value => root.lyricStyle.shadowOpacity = value
                }
                Label {
                    text: Math.round(opacitySlider.value * 100) + "%"
                    Layout.preferredWidth: 44
                }
            }
            Label {
                text: "模糊"
            }
            RowLayout {
                Layout.fillWidth: true
                DraftSlider {
                    id: blurSlider
                    objectName: root.objectPrefix + "ShadowBlur"
                    savedValue: root.lyricStyle.shadowBlur
                    onCommitted: value => root.lyricStyle.shadowBlur = value
                }
                Label {
                    text: Math.round(blurSlider.value * 100) + "%"
                    Layout.preferredWidth: 44
                }
            }
            Label {
                text: "水平偏移"
            }
            SpinBox {
                objectName: root.objectPrefix + "ShadowOffsetX"
                from: -24
                to: 24
                editable: true
                value: root.lyricStyle.shadowOffsetX
                onValueModified: root.lyricStyle.shadowOffsetX = value
            }
            Label {
                text: "垂直偏移"
            }
            SpinBox {
                objectName: root.objectPrefix + "ShadowOffsetY"
                from: -24
                to: 24
                editable: true
                value: root.lyricStyle.shadowOffsetY
                onValueModified: root.lyricStyle.shadowOffsetY = value
            }
        }
        QuietButton {
            objectName: root.objectPrefix + "ResetButton"
            text: root.desktop ? "恢复桌面歌词默认外观" : "恢复窗口歌词默认外观"
            onClicked: {
                colorDialog.reject();
                root.lyricStyle.reset();
            }
        }
    }
    component PreviewRow: DesktopLyricRow {
        width: sample.contentWidth
        height: Math.ceil(implicitHeight) + 4
        font.family: root.lyricStyle.effectiveFontFamily
        font.pixelSize: root.lyricStyle.fontSize
        font.weight: root.lyricStyle.fontWeight
        outlined: root.desktop
    }
    component ColorButton: QuietButton {
        required property color swatchColor
        Layout.fillWidth: true
        text: "选择颜色…"
        leftPadding: 42
        Rectangle {
            x: 12
            anchors.verticalCenter: parent.verticalCenter
            width: 20
            height: 20
            radius: 4
            color: parent.swatchColor
            border.color: "#a8b3c1"
        }
    }
    component DraftSlider: Slider {
        required property real savedValue
        signal committed(real value)
        Layout.fillWidth: true
        from: 0
        to: 1
        stepSize: 0.01
        value: savedValue
        onPressedChanged: {
            if (!pressed)
                committed(value);
        }
        onMoved: {
            if (!pressed)
                committed(value);
        }
    }
}
