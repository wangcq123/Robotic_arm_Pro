import QtQuick 2.15

// 力控曲线：单层边框 + 背景层级；刷新频率由 ui.yaml 的 curveRefreshHz 驱动
Rectangle {
    id: chartCard
    color: "transparent"
    radius: ((Theme.radiusMedium) * UiMetrics.uiScale)

    property string chartTitle: "力控曲线"
    readonly property int refreshHz: UiMetrics.curveRefreshHz

    implicitHeight: 150 * UiMetrics.uiScale
    implicitWidth: 400 * UiMetrics.uiScale

    Rectangle {
        anchors.fill: parent
        radius: chartCard.radius
        gradient: Gradient {
            GradientStop { position: 0.0; color: Theme.bgCardTop }
            GradientStop { position: 1.0; color: Theme.bgCardBottom }
        }
        border.color: Theme.borderMuted
        border.width: 1
    }

    Text {
        text: chartTitle
        color: Theme.textLabel
        font.pixelSize: Theme.fontSizeSmall * UiMetrics.uiScale
        anchors.left: parent.left
        anchors.top: parent.top
        anchors.margins: Theme.space8 * UiMetrics.uiScale
    }

    Timer {
        // 实时力数据接入后替换 Canvas.tick() 的演示序列；间隔由配置频率决定。
        interval: Math.max(16, 1000 / Math.max(1, chartCard.refreshHz))
        repeat: true
        running: true
        onTriggered: chartCanvas.tick()
    }

    Canvas {
        id: chartCanvas
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.top: parent.top
        anchors.bottom: parent.bottom
        anchors.topMargin: Theme.space24 * UiMetrics.uiScale
        anchors.margins: Theme.space8 * UiMetrics.uiScale

        property var data: [0, 5, 12, 8, 15, 10, 22, 18, 25, 20, 28, 24]
        property real maxVal: 30
        property real phase: 0

        function tick() {
            // 演示序列滚动；真实数据接入后替换为采样值。
            phase += 0.35
            var next = data.slice(1)
            next.push(15 + 10 * Math.sin(phase))
            data = next
            requestPaint()
        }

        onPaint: {
            var ctx = getContext("2d")
            ctx.clearRect(0, 0, width, height)
            if (data.length < 2) return

            ctx.strokeStyle = Theme.borderMuted
            ctx.lineWidth = 1
            ctx.globalAlpha = 0.5
            for (var i = 1; i < 4; i++) {
                var gy = height * i / 4
                ctx.beginPath(); ctx.moveTo(0, gy); ctx.lineTo(width, gy); ctx.stroke()
            }
            ctx.globalAlpha = 1

            var stepX = width / (data.length - 1)

            var grad = ctx.createLinearGradient(0, 0, 0, height)
            grad.addColorStop(0, "rgba(0,229,255,0.28)")
            grad.addColorStop(1, "rgba(0,229,255,0.02)")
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

            ctx.strokeStyle = "rgba(0,229,255,0.30)"
            ctx.lineWidth = 3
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

            ctx.strokeStyle = Theme.primaryCyan
            ctx.lineWidth = 2
            ctx.beginPath()
            for (var n = 0; n < data.length; n++) {
                var nx = n * stepX
                var ny = height * (1 - data[n] / maxVal)
                if (n === 0) ctx.moveTo(nx, ny)
                else ctx.lineTo(nx, ny)
            }
            ctx.stroke()

            ctx.fillStyle = Theme.textUnit
            ctx.font = (Theme.fontSizeUnit * UiMetrics.uiScale) + "px \"" + UiMetrics.fontFamilyMono + "\""
            ctx.fillText("0", 2, height - 2)
            ctx.fillText(maxVal + " N", 2, 12)
        }
    }
}
