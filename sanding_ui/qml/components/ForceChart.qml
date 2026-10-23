import QtQuick 2.15

Rectangle {
    id: chartCard
    color: "transparent"
    radius: ((Theme.radiusMedium) * UiMetrics.uiScale)

    property string chartTitle: "力控曲线"
    // 实时力曲线接入后按 ui.yaml 的 curveRefreshHz 刷新；当前仍为静态演示数据。
    readonly property int refreshHz: UiMetrics.curveRefreshHz

    implicitHeight: 150 * UiMetrics.uiScale
    implicitWidth: 400 * UiMetrics.uiScale

    // 霓虹光晕边框
    Rectangle {
        anchors.fill: parent
        radius: chartCard.radius + 2
        color: "transparent"
        border.color: Theme.accent
        border.width: 2 * UiMetrics.uiScale
        opacity: 0.14
    }

    // 渐变主体
    Rectangle {
        anchors.fill: parent
        radius: chartCard.radius
        gradient: Gradient {
            GradientStop { position: 0.0; color: "#0A2440" }
            GradientStop { position: 1.0; color: "#051428" }
        }
        border.color: Theme.divider
        border.width: 1
    }

    Text {
        text: chartTitle
        color: Theme.textSecondary
        font.pixelSize: ((Theme.fontSizeSmall) * UiMetrics.uiScale)
        anchors.left: parent.left
        anchors.top: parent.top
        anchors.margins: 8 * UiMetrics.uiScale
    }

    Canvas {
        id: chartCanvas
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.top: parent.top
        anchors.bottom: parent.bottom
        anchors.topMargin: 28 * UiMetrics.uiScale
        anchors.margins: 8 * UiMetrics.uiScale

        property var data: [0, 5, 12, 8, 15, 10, 22, 18, 25, 20, 28, 24]
        property real maxVal: 30

        onPaint: {
            var ctx = getContext("2d")
            ctx.clearRect(0, 0, width, height)
            if (data.length < 2) return

            // 网格线
            ctx.strokeStyle = Theme.divider
            ctx.lineWidth = 0.5
            ctx.globalAlpha = 0.5
            for (var i = 1; i < 4; i++) {
                var gy = height * i / 4
                ctx.beginPath(); ctx.moveTo(0, gy); ctx.lineTo(width, gy); ctx.stroke()
            }
            ctx.globalAlpha = 1

            var stepX = width / (data.length - 1)

            // 曲线下方渐变填充（发光体积感）
            var grad = ctx.createLinearGradient(0, 0, 0, height)
            grad.addColorStop(0, "rgba(0,200,255,0.28)")
            grad.addColorStop(1, "rgba(0,200,255,0.02)")
            ctx.beginPath()
            for (var k = 0; k < data.length; k++) {
                var px = k * stepX
                var py = height * (1 - data[k] / maxVal)
                if (k === 0) ctx.moveTo(px, py)
                else ctx.lineTo(px, py)
            }
            ctx.lineTo(width, height)
            ctx.lineTo(0, height)
            ctx.closePath()
            ctx.fillStyle = grad
            ctx.fill()

            // 外层光晕曲线（粗、半透明）
            ctx.strokeStyle = "rgba(0,200,255,0.30)"
            ctx.lineWidth = 5
            ctx.lineJoin = "round"
            ctx.lineCap = "round"
            ctx.beginPath()
            for (var m = 0; m < data.length; m++) {
                var mx = m * stepX
                var my = height * (1 - data[m] / maxVal)
                if (m === 0) ctx.moveTo(mx, my)
                else ctx.lineTo(mx, my)
            }
            ctx.stroke()

            // 内层高亮曲线
            ctx.strokeStyle = "#4ADBFF"
            ctx.lineWidth = 1.6
            ctx.beginPath()
            for (var n = 0; n < data.length; n++) {
                var nx = n * stepX
                var ny = height * (1 - data[n] / maxVal)
                if (n === 0) ctx.moveTo(nx, ny)
                else ctx.lineTo(nx, ny)
            }
            ctx.stroke()

            ctx.fillStyle = Theme.textDisabled
            ctx.font = (10 * UiMetrics.uiScale) + "px sans-serif"
            ctx.fillText("0", 2, height - 2)
            ctx.fillText(maxVal + " N", 2, 12)
        }
    }
}
