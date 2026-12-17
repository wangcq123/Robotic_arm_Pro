import QtQuick 2.15
import QtQuick.Controls 2.15
import QtQuick.Layouts 1.15
import "../components"

// 设备标定对话框：手眼标定（眼在手上 / 眼在手外）与 TCP 标定的
// 步骤、机器人位姿、样本集合、误差与操作。仅调用 CalibrationController。
Dialog {
    id: dialog
    modal: true
    objectName: "calibrationDialog"
    title: CalibrationController.typeLabel

    x: (parent.width - width) / 2
    y: (parent.height - height) / 2
    width: 780 * UiMetrics.uiScale
    height: 580 * UiMetrics.uiScale

    // 6 自由度输入缓存：[X, Y, Z, A, B, C]
    property var flangeInput: [0, 0, 0, 0, 0, 0]
    property var targetInput: [0, 0, 0, 0, 0, 0]

    function openFor(kind) {
        if (kind === "tcp") CalibrationController.startTcpCalibration()
        else CalibrationController.startHandEyeCalibration()
        flangeInput = [0, 0, 0, 0, 0, 0]
        targetInput = [0, 0, 0, 0, 0, 0]
        dialog.open()
    }
    function readCurrentPose() {
        if (!MachineController.flangePose.valid) return
        flangeInput = [MachineController.flangePose.x, MachineController.flangePose.y, MachineController.flangePose.z,
                       MachineController.flangePose.a, MachineController.flangePose.b, MachineController.flangePose.c]
    }
    function addManual() {
        var f = flangeInput
        if (CalibrationController.calibrationType === "tcp") {
            CalibrationController.addManualSample(f[0], f[1], f[2], f[3], f[4], f[5])
        } else {
            var t = targetInput
            CalibrationController.addManualHandEyeSample(f[0], f[1], f[2], f[3], f[4], f[5],
                                                         t[0], t[1], t[2], t[3], t[4], t[5])
        }
    }
    function f(v) { return Number(v).toFixed(1) }
    function loadValue(name) {
        if (name === "toolMass") return CalibrationController.toolMass
        if (name === "toolCogX") return CalibrationController.toolCogX
        if (name === "toolCogY") return CalibrationController.toolCogY
        if (name === "toolCogZ") return CalibrationController.toolCogZ
        return 0
    }
    function setLoad(name, v) {
        if (isNaN(v)) return
        if (name === "toolMass") CalibrationController.toolMass = v
        else if (name === "toolCogX") CalibrationController.toolCogX = v
        else if (name === "toolCogY") CalibrationController.toolCogY = v
        else if (name === "toolCogZ") CalibrationController.toolCogZ = v
    }

    background: Rectangle {
        color: "transparent"
        radius: ((Theme.radiusMedium) * UiMetrics.uiScale) + 2
        Rectangle {
            anchors.fill: parent
            radius: parent.radius
            color: "transparent"
            border.color: Theme.accent
            border.width: 3 * UiMetrics.uiScale
            opacity: 0.28
        }
        Rectangle {
            anchors.fill: parent
            anchors.margins: 4
            radius: ((Theme.radiusMedium) * UiMetrics.uiScale)
            gradient: Gradient {
                GradientStop { position: 0.0; color: Theme.bgCardTop }
                GradientStop { position: 1.0; color: Theme.bgCardBottom }
            }
            border.color: Theme.divider
            border.width: 1
        }
    }

    header: Text {
        text: dialog.title
        color: Theme.textPrimary
        font.pixelSize: ((Theme.fontSizeCardTitle) * UiMetrics.uiScale)
        font.bold: true
        padding: 16 * UiMetrics.uiScale
        style: Text.Sunken
        styleColor: Theme.primaryCyanBorder
    }

    contentItem: ColumnLayout {
        spacing: 8 * UiMetrics.uiScale

        // 顶部：手眼安装方式 + 当前机器人位姿
        RowLayout {
            Layout.fillWidth: true
            spacing: 8 * UiMetrics.uiScale

            RowLayout {
                visible: CalibrationController.calibrationType === "hand_eye"
                spacing: 8 * UiMetrics.uiScale
                Text {
                    text: "安装方式"
                    color: Theme.textSecondary
                    font.pixelSize: ((Theme.fontSizeSmall) * UiMetrics.uiScale)
                }
                TechButton {
                    text: "眼在手上"
                    implicitHeight: 30 * UiMetrics.uiScale
                    implicitWidth: 90 * UiMetrics.uiScale
                    buttonColor: CalibrationController.mounting === "eye_in_hand" ? Theme.accent : Theme.primaryCyan
                    buttonColor2: CalibrationController.mounting === "eye_in_hand" ? Theme.accentDeep : Theme.accentDeep
                    onClicked: CalibrationController.mounting = "eye_in_hand"
                }
                TechButton {
                    text: "眼在手外"
                    implicitHeight: 30 * UiMetrics.uiScale
                    implicitWidth: 90 * UiMetrics.uiScale
                    buttonColor: CalibrationController.mounting === "eye_to_hand" ? Theme.accent : Theme.primaryCyan
                    buttonColor2: CalibrationController.mounting === "eye_to_hand" ? Theme.accentDeep : Theme.accentDeep
                    onClicked: CalibrationController.mounting = "eye_to_hand"
                }
            }

            Item { Layout.fillWidth: true }

            Rectangle {
                Layout.preferredWidth: 360 * UiMetrics.uiScale
                Layout.preferredHeight: Theme.heightControl * UiMetrics.uiScale
                color: Theme.bgSlot
                border.color: Theme.divider
                radius: 4
                Text {
                    anchors.fill: parent
                    anchors.leftMargin: 8 * UiMetrics.uiScale
                    anchors.rightMargin: 8 * UiMetrics.uiScale
                    verticalAlignment: Text.AlignVCenter
                    elide: Text.ElideRight
                    color: Theme.textSecondary
                    font.pixelSize: ((Theme.fontSizeSmall) * UiMetrics.uiScale)
                    text: MachineController.flangePose.valid
                          ? "法兰位姿  X " + dialog.f(MachineController.flangePose.x)
                            + "  Y " + dialog.f(MachineController.flangePose.y)
                            + "  Z " + dialog.f(MachineController.flangePose.z)
                            + "  A " + dialog.f(MachineController.flangePose.a)
                            + "  B " + dialog.f(MachineController.flangePose.b)
                            + "  C " + dialog.f(MachineController.flangePose.c)
                          : "法兰位姿：无反馈（采集将使用演示数据）"
                }
            }
        }

        // 完整 6 自由度数据输入（法兰位姿；手眼另含标定板位姿）
        Rectangle {
            id: inputPanel
            objectName: "calibrationInputPanel"
            Layout.fillWidth: true
            // 按内容自适应高度，避免输入框被面板下边框裁切。
            Layout.preferredHeight: inputLayout.implicitHeight + 12 * UiMetrics.uiScale
            visible: CalibrationController.calibrationType !== ""
            color: Theme.bgSlot
            border.color: Theme.divider
            radius: 5 * UiMetrics.uiScale

            ColumnLayout {
                id: inputLayout
                anchors.fill: parent
                anchors.margins: 8 * UiMetrics.uiScale
                spacing: 4 * UiMetrics.uiScale

                RowLayout {
                    Layout.fillWidth: true
                    spacing: 8 * UiMetrics.uiScale
                    Text {
                        objectName: "flangePoseLabel"
                        Layout.preferredWidth: 66 * UiMetrics.uiScale
                        Layout.alignment: Qt.AlignVCenter
                        text: "法兰位姿"
                        color: Theme.textSecondary
                        font.pixelSize: ((Theme.fontSizeSmall) * UiMetrics.uiScale)
                    }
                    Repeater {
                        model: ["X", "Y", "Z", "A", "B", "C"]
                        delegate: ColumnLayout {
                            spacing: 0
                            Text {
                                text: modelData
                                color: Theme.textDisabled
                                font.pixelSize: ((Theme.fontSizeSmall) * UiMetrics.uiScale)
                            }
                            TextField {
                                Layout.preferredWidth: 56 * UiMetrics.uiScale
                                Layout.preferredHeight: 24 * UiMetrics.uiScale
                                text: dialog.f(dialog.flangeInput[index])
                                color: Theme.textPrimary
                                font.pixelSize: ((Theme.fontSizeSmall) * UiMetrics.uiScale)
                                horizontalAlignment: TextInput.AlignHCenter
                                verticalAlignment: TextInput.AlignVCenter
                                topPadding: 0
                                bottomPadding: 0
                                inputMethodHints: Qt.ImhFormattedNumbersOnly
                                onEditingFinished: {
                                    var arr = dialog.flangeInput.slice()
                                    arr[index] = parseFloat(text)
                                    dialog.flangeInput = arr
                                }
                                background: Rectangle {
                                    color: Theme.bgPanel2
                                    radius: 4
                                    border.color: parent.activeFocus ? Theme.accent : Theme.divider
                                }
                            }
                        }
                    }
                    Item { Layout.fillWidth: true }
                    TechButton {
                        text: "读取当前位姿"
                        implicitHeight: 28 * UiMetrics.uiScale
                        implicitWidth: 100 * UiMetrics.uiScale
                        enabled: MachineController.flangePose.valid
                        onClicked: dialog.readCurrentPose()
                    }
                    TechButton {
                        text: "添加样本"
                        implicitHeight: 28 * UiMetrics.uiScale
                        implicitWidth: 84 * UiMetrics.uiScale
                        enabled: CalibrationController.calibrationType !== ""
                        onClicked: dialog.addManual()
                    }
                }

                RowLayout {
                    visible: CalibrationController.calibrationType === "hand_eye"
                    Layout.fillWidth: true
                    spacing: 8 * UiMetrics.uiScale
                    Text {
                        objectName: "targetPoseLabel"
                        Layout.preferredWidth: 66 * UiMetrics.uiScale
                        Layout.alignment: Qt.AlignVCenter
                        text: "标定板位姿"
                        color: Theme.textSecondary
                        font.pixelSize: ((Theme.fontSizeSmall) * UiMetrics.uiScale)
                    }
                    Repeater {
                        model: ["X", "Y", "Z", "A", "B", "C"]
                        delegate: ColumnLayout {
                            spacing: 0
                            Text {
                                text: modelData
                                color: Theme.textDisabled
                                font.pixelSize: ((Theme.fontSizeSmall) * UiMetrics.uiScale)
                            }
                            TextField {
                                Layout.preferredWidth: 56 * UiMetrics.uiScale
                                Layout.preferredHeight: 24 * UiMetrics.uiScale
                                text: dialog.f(dialog.targetInput[index])
                                color: Theme.textPrimary
                                font.pixelSize: ((Theme.fontSizeSmall) * UiMetrics.uiScale)
                                horizontalAlignment: TextInput.AlignHCenter
                                verticalAlignment: TextInput.AlignVCenter
                                topPadding: 0
                                bottomPadding: 0
                                inputMethodHints: Qt.ImhFormattedNumbersOnly
                                onEditingFinished: {
                                    var arr = dialog.targetInput.slice()
                                    arr[index] = parseFloat(text)
                                    dialog.targetInput = arr
                                }
                                background: Rectangle {
                                    color: Theme.bgPanel2
                                    radius: 4
                                    border.color: parent.activeFocus ? Theme.accent : Theme.divider
                                }
                            }
                        }
                    }
                    Item { Layout.fillWidth: true }
                }
            }
        }

        // 中部：步骤 + 样本集合
        RowLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.preferredHeight: 190 * UiMetrics.uiScale
            Layout.minimumHeight: 170 * UiMetrics.uiScale
            spacing: 12 * UiMetrics.uiScale

            Rectangle {
                objectName: "calibrationSteps"
                Layout.preferredWidth: 190 * UiMetrics.uiScale
                Layout.fillHeight: true
                color: Theme.bgSlot
                border.color: Theme.divider
                radius: 5 * UiMetrics.uiScale
                ColumnLayout {
                    anchors.fill: parent
                    anchors.margins: 8 * UiMetrics.uiScale
                    spacing: 8 * UiMetrics.uiScale
                    Text {
                        text: "标定步骤"
                        color: Theme.textSecondary
                        font.pixelSize: ((Theme.fontSizeSmall) * UiMetrics.uiScale)
                    }
                    Repeater {
                        model: CalibrationController.steps
                        delegate: RowLayout {
                            Layout.fillWidth: true
                            spacing: 8 * UiMetrics.uiScale
                            Rectangle {
                                Layout.preferredWidth: 20 * UiMetrics.uiScale
                                Layout.preferredHeight: 20 * UiMetrics.uiScale
                                radius: width / 2
                                color: "transparent"
                                border.width: 1
                                border.color: modelData.done ? Theme.statusNormal
                                            : (modelData.active ? Theme.accent : Theme.textDisabled)
                                Text {
                                    anchors.centerIn: parent
                                    text: index + 1
                                    color: modelData.done ? Theme.statusNormal
                                         : (modelData.active ? Theme.accent : Theme.textDisabled)
                                    font.pixelSize: ((Theme.fontSizeSmall) * UiMetrics.uiScale)
                                }
                            }
                            ColumnLayout {
                                Layout.fillWidth: true
                                spacing: 0
                                Text {
                                    Layout.fillWidth: true
                                    text: modelData.name
                                    color: modelData.active ? Theme.textPrimary : Theme.textSecondary
                                    font.pixelSize: ((Theme.fontSizeSmall) * UiMetrics.uiScale)
                                    elide: Text.ElideRight
                                }
                                Text {
                                    text: modelData.status
                                    color: modelData.done ? Theme.statusNormal : Theme.textDisabled
                                    font.pixelSize: ((Theme.fontSizeSmall) * UiMetrics.uiScale)
                                }
                            }
                        }
                    }
                    Item { Layout.fillHeight: true }
                }
            }

            // 样本集合表
            Rectangle {
                Layout.fillWidth: true
                Layout.fillHeight: true
                color: Theme.bgSlot
                border.color: Theme.divider
                radius: 5 * UiMetrics.uiScale
                ColumnLayout {
                    anchors.fill: parent
                    anchors.margins: 8 * UiMetrics.uiScale
                    spacing: 4 * UiMetrics.uiScale
                    Text {
                        text: "采集数据集合（" + CalibrationController.sampleCount + " 组）"
                        color: Theme.textSecondary
                        font.pixelSize: ((Theme.fontSizeSmall) * UiMetrics.uiScale)
                    }
                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 4 * UiMetrics.uiScale
                        Text { Layout.preferredWidth: 30 * UiMetrics.uiScale; text: "#"; color: Theme.textDisabled; font.pixelSize: ((Theme.fontSizeSmall) * UiMetrics.uiScale) }
                        Text { Layout.fillWidth: true; text: "法兰 X/Y/Z/A/B/C"; color: Theme.textDisabled; font.pixelSize: ((Theme.fontSizeSmall) * UiMetrics.uiScale) }
                        Text {
                            Layout.fillWidth: true
                            text: CalibrationController.calibrationType === "tcp" ? "接触点" : "标定板 X/Y/Z/A/B/C"
                            color: Theme.textDisabled
                            font.pixelSize: ((Theme.fontSizeSmall) * UiMetrics.uiScale)
                        }
                    }
                    ListView {
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        clip: true
                        model: CalibrationController.samples
                        delegate: Rectangle {
                            width: ListView.view.width
                            height: Theme.heightControl * UiMetrics.uiScale
                            color: index % 2 === 0 ? "transparent" : Theme.bgCardTop
                            RowLayout {
                                anchors.fill: parent
                                spacing: 4 * UiMetrics.uiScale
                                Text {
                                    Layout.preferredWidth: 30 * UiMetrics.uiScale
                                    Layout.alignment: Qt.AlignTop
                                    text: modelData.index + (modelData.source === "manual" ? "手" : (modelData.source === "feedback" ? "馈" : "·"))
                                    color: modelData.real ? Theme.statusNormal : Theme.textSecondary
                                    font.pixelSize: ((Theme.fontSizeSmall) * UiMetrics.uiScale)
                                }
                                ColumnLayout {
                                    Layout.fillWidth: true
                                    spacing: 0
                                    Text {
                                        Layout.fillWidth: true
                                        elide: Text.ElideRight
                                        text: "法兰 " + dialog.f(modelData.x) + " / " + dialog.f(modelData.y) + " / " + dialog.f(modelData.z)
                                              + " / " + dialog.f(modelData.a) + " / " + dialog.f(modelData.b) + " / " + dialog.f(modelData.c)
                                        color: Theme.textPrimary
                                        font.pixelSize: ((Theme.fontSizeSmall) * UiMetrics.uiScale)
                                    }
                                    Text {
                                        Layout.fillWidth: true
                                        elide: Text.ElideRight
                                        text: {
                                            if (CalibrationController.calibrationType === "tcp")
                                                return "接触点距离 " + (modelData.contactDistance !== undefined
                                                                       ? dialog.f(modelData.contactDistance) + " mm" : "—")
                                            return modelData.hasTarget
                                                   ? "标定板 " + dialog.f(modelData.targetX) + " / " + dialog.f(modelData.targetY) + " / " + dialog.f(modelData.targetZ)
                                                     + " / " + dialog.f(modelData.targetA) + " / " + dialog.f(modelData.targetB) + " / " + dialog.f(modelData.targetC)
                                                   : "标定板 —"
                                        }
                                        color: Theme.textSecondary
                                        font.pixelSize: ((Theme.fontSizeSmall) * UiMetrics.uiScale)
                                    }
                                }
                            }
                        }
                        Text {
                            anchors.centerIn: parent
                            visible: CalibrationController.sampleCount === 0
                            text: "暂无采集数据"
                            color: Theme.textDisabled
                            font.pixelSize: ((Theme.fontSizeSmall) * UiMetrics.uiScale)
                        }
                    }
                    Text {
                        visible: CalibrationController.calibrationType === "tcp"
                                 && CalibrationController.contactPoint.valid
                        Layout.fillWidth: true
                        text: "接触点（基准点）  X " + dialog.f(CalibrationController.contactPoint.x)
                              + "  Y " + dialog.f(CalibrationController.contactPoint.y)
                              + "  Z " + dialog.f(CalibrationController.contactPoint.z) + " mm"
                        color: Theme.textPrimary
                        font.pixelSize: ((Theme.fontSizeSmall) * UiMetrics.uiScale)
                    }
                    Text {
                        text: "· 合成演示；手 手动；馈 反馈；均未经硬件验收"
                        color: Theme.textDisabled
                        font.pixelSize: ((Theme.fontSizeSmall) * UiMetrics.uiScale)
                    }
                }
            }
        }

        // 误差与结果
        RowLayout {
            Layout.fillWidth: true
            spacing: 12 * UiMetrics.uiScale
            MetricCard {
                Layout.preferredWidth: 150 * UiMetrics.uiScale
                label: "样本数量（" + CalibrationController.sampleHint + "）"
                value: CalibrationController.sampleCount
                unit: "组"
            }
            MetricCard {
                Layout.preferredWidth: 150 * UiMetrics.uiScale
                label: "当前误差"
                value: CalibrationController.resultReady
                       ? CalibrationController.currentError.toFixed(3) : "--"
                unit: CalibrationController.errorUnit
            }
            Rectangle {
                Layout.fillWidth: true
                Layout.preferredHeight: 64 * UiMetrics.uiScale
                color: Theme.bgSlot
                border.color: Theme.divider
                radius: 5 * UiMetrics.uiScale
                ColumnLayout {
                    anchors.fill: parent
                    anchors.margins: 8 * UiMetrics.uiScale
                    spacing: 4 * UiMetrics.uiScale
                    Text {
                        Layout.fillWidth: true
                        text: CalibrationController.resultReady
                              ? CalibrationController.resultSummary : "尚无计算结果"
                        color: CalibrationController.resultReady ? Theme.textPrimary : Theme.textDisabled
                        font.pixelSize: ((Theme.fontSizeNormal) * UiMetrics.uiScale)
                        elide: Text.ElideRight
                    }
                    Text {
                        Layout.fillWidth: true
                        visible: CalibrationController.resultReady
                        text: CalibrationController.resultSource
                              + " · 计算=是 保存=" + (CalibrationController.saved ? "是" : "否")
                              + " 应用=" + (CalibrationController.applied ? "是" : "否")
                              + " 设备确认=" + (CalibrationController.deviceConfirmed ? "是" : "否")
                              + " 现场验收=否(独立)"
                        color: Theme.statusWarning
                        font.pixelSize: ((Theme.fontSizeSmall) * UiMetrics.uiScale)
                        elide: Text.ElideRight
                    }
                }
            }
        }

        Text {
            Layout.fillWidth: true
            text: CalibrationController.statusText
            color: Theme.textSecondary
            font.pixelSize: ((Theme.fontSizeSmall) * UiMetrics.uiScale)
            wrapMode: Text.Wrap
        }

        // 工具负载（TCP 标定，随 $TOOL 一起应用）
        RowLayout {
            Layout.fillWidth: true
            visible: CalibrationController.calibrationType === "tcp"
            spacing: 12 * UiMetrics.uiScale
            Text {
                text: "工具负载"
                color: Theme.textSecondary
                font.pixelSize: ((Theme.fontSizeSmall) * UiMetrics.uiScale)
            }
            Repeater {
                model: [
                    ["质量 kg", "toolMass"],
                    ["质心 X mm", "toolCogX"],
                    ["质心 Y mm", "toolCogY"],
                    ["质心 Z mm", "toolCogZ"]
                ]
                delegate: RowLayout {
                    spacing: 4 * UiMetrics.uiScale
                    Text {
                        text: modelData[0]
                        color: Theme.textDisabled
                        font.pixelSize: ((Theme.fontSizeSmall) * UiMetrics.uiScale)
                    }
                    TextField {
                        Layout.preferredWidth: 80 * UiMetrics.uiScale
                        Layout.preferredHeight: Theme.heightControl * UiMetrics.uiScale
                        text: dialog.loadValue(modelData[1]).toFixed(1)
                        color: Theme.textPrimary
                        font.family: UiMetrics.fontFamilyMono
                        font.pixelSize: ((Theme.fontSizeSmall) * UiMetrics.uiScale)
                        horizontalAlignment: TextInput.AlignHCenter
                        verticalAlignment: TextInput.AlignVCenter
                        topPadding: 0
                        bottomPadding: 0
                        inputMethodHints: Qt.ImhFormattedNumbersOnly
                        onEditingFinished: dialog.setLoad(modelData[1], parseFloat(text))
                        background: Rectangle {
                            color: Theme.bgPanel2
                            radius: 4
                            border.color: parent.activeFocus ? Theme.accent : Theme.divider
                        }
                    }
                }
            }
            Item { Layout.fillWidth: true }
        }

        // 采集与计算
        RowLayout {
            Layout.fillWidth: true
            spacing: 8 * UiMetrics.uiScale
            TechButton {
                text: "采集样本"
                Layout.fillWidth: true
                enabled: CalibrationController.calibrationType !== ""
                onClicked: CalibrationController.addSample()
            }
            TechButton {
                text: "演示样本"
                Layout.fillWidth: true
                enabled: CalibrationController.calibrationType !== ""
                onClicked: CalibrationController.addDemoSample()
                ToolTip.visible: hovered
                ToolTip.text: "追加合成演示样本（非真实数据，来源标记为合成），仅用于离线演示"
            }
            TechButton {
                text: "撤销"
                Layout.fillWidth: true
                enabled: CalibrationController.sampleCount > 0
                onClicked: CalibrationController.removeLastSample()
            }
            TechButton {
                text: "计算"
                Layout.fillWidth: true
                enabled: CalibrationController.sampleCount >= CalibrationController.minSamples
                onClicked: CalibrationController.compute()
            }
            TechButton {
                text: "保存结果"
                Layout.fillWidth: true
                enabled: CalibrationController.resultReady
                onClicked: filePicker.open()
            }
            TechButton {
                text: CalibrationController.applied ? "已应用" : "应用"
                Layout.fillWidth: true
                enabled: CalibrationController.canApply
                onClicked: CalibrationController.apply()
            }
            TechButton {
                text: "重置"
                Layout.fillWidth: true
                buttonColor: Theme.primaryCyan; buttonColor2: Theme.accentDeep
                enabled: CalibrationController.calibrationType !== ""
                onClicked: CalibrationController.reset()
            }
            TechButton {
                text: "关闭"
                Layout.fillWidth: true
                buttonColor: Theme.primaryCyan; buttonColor2: Theme.accentDeep
                onClicked: dialog.close()
            }
        }
    }

    FilePickerDialog {
        id: filePicker
        dialogTitle: "保存标定结果"
        selectExisting: false
        nameFilters: ["*.json"]
        onFileAccepted: CalibrationController.saveResult(fileUrl)
    }
}
