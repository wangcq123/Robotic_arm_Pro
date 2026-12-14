import QtQuick 2.15
import QtQuick.Scene3D 2.0
import Qt3D.Core 2.12
import Qt3D.Render 2.12
import Qt3D.Extras 2.12
import SandingUi.Geometry 1.0

Item {
    id: root
    property real cameraYaw: 0.82
    property real cameraPitch: 0.38
    property real cameraDistance: 9.5
    readonly property vector3d cameraCenter: Qt.vector3d(0, 0, 2.0)

    Rectangle {
        anchors.fill: parent
        gradient: Gradient {
            GradientStop { position: 0.0; color: Theme.bgCardTop }
            GradientStop { position: 1.0; color: Theme.bgCanvas }
        }
    }

    Scene3D {
        anchors.fill: parent
        focus: true
        cameraAspectRatioMode: Scene3D.AutomaticAspectRatio
        multisample: false

        Entity {
            components: [
                RenderSettings { activeFrameGraph: ForwardRenderer { camera: camera; clearColor: "transparent" } }
            ]

            Camera {
                id: camera
                projectionType: CameraLens.PerspectiveProjection
                fieldOfView: 38
                nearPlane: 0.01
                farPlane: 100
                position: Qt.vector3d(
                    root.cameraCenter.x + root.cameraDistance * Math.cos(root.cameraPitch) * Math.cos(root.cameraYaw),
                    root.cameraCenter.y + root.cameraDistance * Math.cos(root.cameraPitch) * Math.sin(root.cameraYaw),
                    root.cameraCenter.z + root.cameraDistance * Math.sin(root.cameraPitch))
                viewCenter: root.cameraCenter
                upVector: Qt.vector3d(0, 0, 1)
            }

            Entity {
                components: [
                    DirectionalLight { worldDirection: Qt.vector3d(-1, -1, -1); color: Theme.textTitle; intensity: 1.0 },
                    Transform { translation: Qt.vector3d(5, 6, 8) }
                ]
            }
            Entity {
                components: [
                    PointLight { color: Theme.primaryCyan; intensity: 0.7 },
                    Transform { translation: Qt.vector3d(-5, 2, 5) }
                ]
            }

            StepGeometry {
                id: robotGeometry
                objectName: "robotStepGeometry"
                source: Qt.resolvedUrl("../../../../resources/KR_210_R2700-2_F_V00.stp")
            }
            Entity {
                components: [
                    GeometryRenderer { geometry: robotGeometry; primitiveType: GeometryRenderer.Triangles },
                    PhongMaterial { diffuse: Theme.modelDiffuse; ambient: Theme.modelAmbient; specular: Theme.modelSpecular; shininess: Theme.modelShininess },
                    Transform { scale3D: Qt.vector3d(0.001, 0.001, 0.001) }
                ]
            }

        }
    }

    MouseArea {
        id: cameraMouseArea
        anchors.fill: parent
        acceptedButtons: Qt.LeftButton
        hoverEnabled: true
        preventStealing: true
        cursorShape: pressed ? Qt.ClosedHandCursor : Qt.OpenHandCursor
        property real previousX: 0
        property real previousY: 0
        property bool rotating: false

        onPressed: {
            if (mouse.button !== Qt.LeftButton)
                return
            previousX = mouse.x
            previousY = mouse.y
            rotating = true
            mouse.accepted = true
            forceActiveFocus()
        }
        onReleased: rotating = false
        onCanceled: rotating = false
        onPositionChanged: {
            if (!rotating || !(mouse.buttons & Qt.LeftButton))
                return
            var dx = mouse.x - previousX
            var dy = mouse.y - previousY
            if (Math.abs(dx) >= 1 || Math.abs(dy) >= 1) {
                root.cameraYaw -= dx * 0.009
                root.cameraPitch = Math.max(-1.35, Math.min(1.35,
                                                            root.cameraPitch + dy * 0.007))
            }
            previousX = mouse.x
            previousY = mouse.y
        }
        onWheel: {
            var factor = wheel.angleDelta.y > 0 ? 0.88 : 1.14
            root.cameraDistance = Math.max(2.2, Math.min(22.0, root.cameraDistance * factor))
            wheel.accepted = true
        }
    }

    Column {
        anchors.left: parent.left
        anchors.top: parent.top
        anchors.margins: 16 * UiMetrics.uiScale
        spacing: 4 * UiMetrics.uiScale
        Text { text: "3D 数字孪生工作站 · KUKA KR 210"; color: Theme.textPrimary; font.pixelSize: Theme.fontSizeCardTitle * UiMetrics.uiScale; font.bold: true }
        Text { text: "STEP CAD MODEL  ·  DIRECT RUNTIME LOAD"; color: Theme.accent; font.pixelSize: Theme.fontSizeUnit * UiMetrics.uiScale }
        Text {
            text: robotGeometry.ready ? ("已加载  ·  " + robotGeometry.triangleCount + " triangles") : (robotGeometry.errorString.length ? robotGeometry.errorString : "后台优化并加载 STEP 模型…")
            color: robotGeometry.ready ? Theme.successGreen : Theme.warningAmber
            font.pixelSize: Theme.fontSizeSmall * UiMetrics.uiScale
        }
    }

    Rectangle {
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        anchors.margins: 16 * UiMetrics.uiScale
        width: hint.width + 16 * UiMetrics.uiScale
        height: Theme.heightControl * UiMetrics.uiScale
        radius: 4 * UiMetrics.uiScale
        color: Theme.bgHudOverlay
        border.color: Theme.borderMuted
        Text { id: hint; anchors.centerIn: parent; text: "拖动旋转  ·  滚轮缩放"; color: Theme.textBody; font.pixelSize: Theme.fontSizeSmall * UiMetrics.uiScale }
    }
}
