import QtQuick 2.12

// 径向渐变光晕 —— 用于背景氛围光效与元素发光
// 纯 Canvas 实现，零外部依赖，性能开销小
Item {
    id: techGlow

    property color glowColor: Theme.glowColor
    property real maxRadius: 240 * UiMetrics.uiScale
    property real centerX: width / 2
    property real centerY: height / 2
    property real intensity: 1.0      // 0~1 光晕强度
    property real innerAlpha: 0.30
    property real outerAlpha: 0.0

    Canvas {
        id: glowCanvas
        anchors.fill: parent

        onPaint: {
            var ctx = getContext("2d")
            ctx.clearRect(0, 0, width, height)
            var c = techGlow.glowColor
            var r = Math.max(10, techGlow.maxRadius)
            var g = ctx.createRadialGradient(techGlow.centerX, techGlow.centerY, 0,
                                             techGlow.centerX, techGlow.centerY, r)
            g.addColorStop(0, hexToRgba(c, techGlow.innerAlpha * techGlow.intensity))
            g.addColorStop(0.6, hexToRgba(c, techGlow.innerAlpha * techGlow.intensity * 0.3))
            g.addColorStop(1, hexToRgba(c, techGlow.outerAlpha))
            ctx.fillStyle = g
            ctx.fillRect(0, 0, width, height)
        }

        function hexToRgba(hex, alpha) {
            var h = hex.toString().replace("#", "")
            if (h.length === 6) {
                var r = parseInt(h.substr(0, 2), 16)
                var g = parseInt(h.substr(2, 2), 16)
                var b = parseInt(h.substr(4, 2), 16)
                return "rgba(" + r + "," + g + "," + b + "," + alpha + ")"
            }
            return hex
        }

        onWidthChanged: requestPaint()
        onHeightChanged: requestPaint()
    }

    onGlowColorChanged: glowCanvas.requestPaint()
    onMaxRadiusChanged: glowCanvas.requestPaint()
    onCenterXChanged: glowCanvas.requestPaint()
    onCenterYChanged: glowCanvas.requestPaint()
    onIntensityChanged: glowCanvas.requestPaint()
    onInnerAlphaChanged: glowCanvas.requestPaint()
}
