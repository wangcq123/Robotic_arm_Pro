# ALSON 3D 相机二次开发集成方案

> 版本 V0.2　|　日期 2026-09-09　|　状态：方案B已实现
>
> 本文档为**方案设计**，描述集成思路与改动清单。**方案B 已落地**：`ICameraBackend` 后端抽象、
> RVC/ALSON 双后端、`camera.vendor` 配置切换已实现；ALSON 后端在 SDK 存在时编译启用。
> 目标读者：`sanding_ui` 开发团队。目标：将埃尔森（ALSON）3D 相机平滑接入现有系统。

---

## 1. 背景与目标

`Robotic_arm_Pro/sanding_ui` 是一套 Qt 5.15 + QML 的机械臂免示教打磨软件，当前 3D 视觉链路使用 **RVC 相机**（`CameraController` 的 pimpl 后端封装 `RVC SDK`）。现需在**不破坏现有功能**的前提下，接入 **ALSON 3D 相机**（A/C 系列，SDK 见 `samples/`），用于工件扫描与点云采集。

**目标：**
1. 在不改动 QML 交互契约的前提下，让 `CameraController` 可在 RVC / ALSON 之间平滑切换。
2. 沿用现有架构约束（pimpl、异步、配置化、错误上报、安全联锁）。
3. 为后续感知（`PerceptionController`）与规划（`PlanningController`）提供统一点云数据。
4. 明确 SDK 部署、构建链接、运行分发方案。

---

## 2. 现状分析

### 2.1 现有相机链路

```
QML (ScanPage.qml)
   │  property/signal/slot
   ▼
CameraController (include/sanding_ui/camera_controller.h)
   │  pimpl (struct CameraBackend)
   ▼
RVC SDK (RVC::SystemInit / Device / X1 / X2 / PointMap)
   ▼
QImage 预览 (frameSource) + 点数统计 (pointCloudCount)
```

- `CameraController` 对外接口（Q_PROPERTY / slots / signals）**与厂商无关**：
  - 属性：`cameraState`、`connected`、`ipAddress`、`exposureTime`、`gain`、`pointCloudCount`、`lastCaptureTime`、`frameSource`、`pointCloudView`、`deviceName`
  - 槽：`connectCamera`、`disconnectCamera`、`triggerCapture`、`startContinuousCapture`、`stopContinuousCapture`、`loadPointCloud`、`savePointCloud`、`rotatePointCloud`、`resetPointCloudView`
  - 信号：`cameraError(code, message)`、`captureCompleted`、`pointCloudSaved` 等
- 相机私有数据被 `struct CameraBackend`（pimpl）封装，第三方 RVC 符号不泄漏到头文件。
- 连接与采集采用 `QtConcurrent::run` + `QFutureWatcher` 异步化，避免阻塞 UI 线程。
- 点云以 `RVC::PointMap`（double XYZ，毫米）保存在后端，仅用于生成二维 `QImage` 预览。

### 2.2 下游消费方

- `PerceptionController` 当前为**骨架**（模拟数据），未来将消费点云做滤波/工件定位/区域识别。
- `ScanPage.qml` 只读 `CameraController` 的属性并调用其槽，不感知厂商。

### 2.3 架构约束（`AGENTS.md`）

必须遵守：
- QML 只做显示/输入/轻量交互；设备通信、状态机、算法不进 QML。
- 相机/机械臂/力控通信**不得阻塞 UI 线程**。
- 可配置参数一律进入 `build/config/*.yaml` 或 `QSettings`，**禁止硬编码**。
- 第三方 SDK（RVC/OpenCASCADE/ALSON）返回值/错误码必须检查，失败给出可定位错误并进入安全态。
- 控制器用 pimpl 封装第三方 SDK，避免头文件泄漏符号。
- 优先修改现有模块，不重复创建功能相同的类；新增资源须在 `qml.qrc` 登记。

---

## 3. ALSON SDK 概览

### 3.1 库与头文件

| 项 | 内容 |
|----|------|
| 头文件 | `#include <alson/classic_client.h>` |
| 命名空间 | `ALSON` |
| 运行库（Release） | `libalson_classic_base.so`、`libalson_classic_client.so`、`libalson_communication_base.so`、`libalson_communication_client.so` |
| Debug 库 | 对应 `_debug.so` |
| 日志配置 | `LogConfig-Client.yaml`（供 `ALSON::Client::initLog` 使用） |

> 注：示例工程中 SDK 根目录结构为 `<SDK_ROOT>/include` 与 `<SDK_ROOT>/{release,debug}/bin`。

### 3.2 C++ API 对象模型（RAII）

```
ALSON::Client::initLog(...)                 // 初始化日志
auto list = ALSON::Client::discovery();     // 设备发现 → vector<ServerInfo>
ALSON::Client client;
client.connect(ip, port);                   // 建立连接
client.setHeartbeatTimeout(3000);           // 心跳（一般 2000~3000ms）
auto ctrl = client.createDeviceController<ALSON::ClassicDeviceController>();
ctrl.open();                                // 必须先 open
auto pm = client.createDeviceParameterManager();  // 参数管理
auto img = ctrl.grabTextureImage();         // 纹理图 AlsonMat
auto imgs = ctrl.grabSourceImages();        // 源图（左右）vector<AlsonMat>
auto pc  = ctrl.grabPointCloud();           // 点云 PointCloud
// 后处理：addRGBForPointCloud / addRGBAndNormalForPointCloud /
//         pointCloudToDepthImage / alignPointCloud / pointXYZToUV ...
```

- 异常：所有接口可能抛出 `ALSON::CommonException`，需按 `catch (ALSON::CommonException& e)` 捕获，用 `getStackTrace()` 定位。
- 资源：`AlsonMat`、`PointCloud` 为 RAII 对象，析构自动释放；与 C API 的手动 `_destructor` 不同。
- 事件：`setClientEventListener` / `setDeviceEventListener` 注册异常断开、设备异常回调。

### 3.3 与 RVC 的关键差异

| 维度 | RVC（现有） | ALSON（拟接入） |
|------|------------|----------------|
| 发现方式 | `RVC::SystemListDevices`（GigE 枚举） | `ALSON::Client::discovery()`（返回 `ServerInfo`） |
| 设备模型 | `RVC::Device` + `X1`/`X2` | `ALSON::Client` + `ClassicDeviceController` |
| 点云类型 | `RVC::PointMap`（double XYZ，毫米） | `ALSON::PointCloud`（float XYZ；需确认单位） |
| 图像类型 | `RVC::Image`（Mono8/BGR8） | `ALSON::AlsonMat`（`channels`/`cols`/`rows`/`data()`） |
| 深度图 | — | `32FC1`（单精度浮点，毫米） |
| 错误处理 | 返回 bool/错误码 | 抛 `ALSON::CommonException` |
| 资源管理 | 手动 `Create`/`Destroy` | RAII |

> ⚠️ **单位与坐标系**：ALSON 深度图为毫米；点云 `PointCloud` 的坐标单位需在接入前通过实测确认，并与 RVC（毫米）保持一致，否则会影响下游感知/规划。

---

## 4. 集成方案选型

### 方案 A：新增独立的 `AlsonCameraController`（并行）

在现有 `CameraController` 之外新建 `AlsonCameraController`，独立封装 ALSON SDK，并在 `main.cpp` 注册新的 QML 上下文名（如 `AlsonCameraController`）。

- 优点：改动小、风险低、不影响现有 RVC 功能。
- 缺点：与 `CameraController` 功能高度重叠，违背「不重复创建功能相同类」；QML 需新增页面/按钮逻辑；点云数据在下游需分别适配。

### 方案 B：在 `CameraController` 内抽象相机后端，多厂商可插拔（推荐）

保留 `CameraController` 对外契约不变，将其 pimpl 后端抽象为**相机后端接口** `ICameraBackend`，提供 RVC 与 ALSON 两套实现，通过配置（`device.yaml` 的 `camera.vendor`）选择。

- 优点：QML 层**零改动**；符合「优先修改现有模块」；下游 `PerceptionController` 只面向统一点云；后续可扩展其他相机厂商。
- 缺点：需要一次中等规模的 `CameraController` 重构；RVC 与 ALSON 需分别实现同一接口。

> **推荐：方案 B。** 它满足「平滑集成、最小 QML 改动、架构一致」，是长期最稳的选择。若需快速原型验证 ALSON 采集能力，可先以方案 A 做最小可运行 demo（见 §8 阶段一），验证通过后再回落到方案 B。

---

## 5. 架构设计（方案 B）

### 5.1 相机后端接口 `ICameraBackend`

在 `include/sanding_ui/camera_backend.h` 中定义纯虚接口（**不泄漏第三方类型**）：

```cpp
namespace sanding_ui {

// 后端暴露的通用点云/图像数据（与厂商无关）
struct BackendImage {
    int width = 0, height = 0, channels = 0;
    std::vector<uint8_t> data;        // BGR / mono
    std::string format;               // "bgr8" / "mono8"
};

struct BackendPointCloud {
    int width = 0, height = 0;
    std::vector<float> xyz;           // 按行优先，x,y,z 交错，单位毫米
    int validCount = 0;
};

class ICameraBackend {
public:
    virtual ~ICameraBackend() = default;
    virtual bool init() = 0;                       // SDK 初始化（幂等）
    virtual bool discover(QString& deviceName) = 0;
    virtual bool connect(const QString& ip, int port, QString& err) = 0;
    virtual void disconnect() = 0;
    virtual bool capture(BackendImage& img, BackendPointCloud& pc, QString& err) = 0;
    virtual bool setExposure(int us) = 0;
    virtual bool setGain(double g) = 0;
    virtual bool savePointCloud(const QString& path, QString& err) = 0;
    virtual bool loadPointCloud(const QString& path, BackendPointCloud& pc, QString& err) = 0;
};
}
```

- `CameraController` 持有 `std::unique_ptr<ICameraBackend> m_backend`，由工厂（依据 `device.yaml` 的 `camera.vendor`）创建。
- `CameraBackend` pimpl 结构可被替换为 `unique_ptr<ICameraBackend>`，对外 Q_PROPERTY/slot 保持不变。
- 点云统一用 `BackendPointCloud`（float XYZ，毫米），RVC 后端负责 `PointMap(double)→float` 转换，ALSON 后端负责 `PointCloud(float)→BackendPointCloud`。

### 5.2 数据流

```
QML(ScanPage)
   ▼ CameraController (接口不变)
   ▼ ICameraBackend::capture()
   ├─ ALSON: grabTextureImage / grabSourceImages / grabPointCloud
   ├─ 转换: AlsonMat → BackendImage；PointCloud → BackendPointCloud
   ▼ 生成 QImage 预览 (frameSource) + 更新 pointCloudCount
   ▼ (可选) 通知 PerceptionController 处理 (BackendPointCloud)
```

### 5.3 线程模型（沿用现有约定）

- `connectCamera` / `triggerCapture` / `loadPointCloud` 走 `QtConcurrent::run` + `QFutureWatcher`，在后台线程执行 SDK 调用，主线程更新属性并发射信号。
- 所有 SDK 返回的错误码/异常统一转成 `cameraError(code, message)`。
- 禁止在 UI 线程直接调用阻塞的 `grabPointCloud` / `connect`。

### 5.4 配置体系

`build/config/device.yaml` 扩展：

```yaml
camera:
  vendor: "alson"        # rvc / alson
  # ALSON 专用
  alson:
    ip: "192.168.11.10"      # 具体按现场网卡配置
    port: 0
    heartbeat_ms: 3000
    log_config: "config/LogConfig-Client.yaml"
    exposure_mode: "AUTO"    # AUTO / FLASH / IN_SCAN / IMMUTABLE
    exposure_us: 5000
    gain: 1.0
  # 保留 RVC 段（切换回 rvc 时使用）
  rvc:
    id: "M2600"
    ip: "192.168.11.10"
    exposure_us: 20000
    gain: 1.0
```

- 不硬编码 IP/端口/工艺参数；`camera_controller.cpp` 从 config 读取初始化。
- ALSON 日志配置文件 `LogConfig-Client.yaml` 放入 `build/config/`，路径可配置。

---

## 6. 代码改动清单

| 文件 | 改动 |
|------|------|
| `include/sanding_ui/camera_backend.h` | 新增：`BackendImage`、`BackendPointCloud`、`ICameraBackend` 接口 |
| `include/sanding_ui/camera_controller.h` | 后端改为 `std::unique_ptr<ICameraBackend>`；增加厂商/后端选择逻辑（对外 Q_PROPERTY/slot/signal 不变） |
| `sanding_ui/src/camera_controller.cpp` | 实现后端工厂与 RVC 后端适配；`connectCameraBlocking`/`triggerCapture` 改为调用接口；错误统一上报 |
| `sanding_ui/src/camera_backend_alson.cpp` | 新增：ALSON 后端实现（initLog/discovery/connect/捕获/参数/保存加载/异常转错误码） |
| `sanding_ui/src/camera_backend_rvc.cpp` | 现有 RVC 逻辑从 `camera_controller.cpp` 拆出，适配新接口 |
| `CMakeLists.txt` | 新增 `find_package`/路径变量定位 ALSON SDK；`target_link_libraries` 链接 4 个 ALSON `.so`；配置 `BUILD_RPATH`/`INSTALL_RPATH`；`install` 拷贝 `.so*` |
| `build/config/device.yaml` | 增加 `camera.vendor` 与 `alson`/`rvc` 配置段 |
| QML（`ScanPage.qml` 等） | 无需改动（对外契约一致）；如需展示设备列表可后续扩展 |
| 文档 | `AGENTS.md`、`design.md`、`README.md`、`tasks.md` 同步更新 |

> 新增 QML/资源文件须在 `qml.qrc` 登记；本方案 QML 层不新增文件，故无此项。

---

## 7. ALSON 类型转换要点

| ALSON 类型 | 目标类型 | 转换要点 |
|-----------|----------|----------|
| `AlsonMat`（纹理/源图） | `BackendImage` / `QImage` | 按 `channels==3→BGR8`、`channels==1→mono8`；拷贝 `data()` |
| `AlsonMat`（深度图 `32FC1`） | `BackendImage` | 单精度浮点、毫米；可灰度映射后预览 |
| `PointCloud`（`PointXYZ`/`XYZRGB`/`XYZRGBNormal`） | `BackendPointCloud` | 按 `width`/`height` 行优先拷贝 x,y,z；NaN 点标记无效；**确认单位** |
| `PointUV` | 预览/感知 | `pointXYZToUV` 用于点云→纹理映射（分割/贴图） |

- 点云点序：ALSON `PointCloud` 按 `at<PointXYZ>(col,row)` 组织，`width`/`height` 已知，与 RVC `PointMap` 的 `Size(width,height)` 一一对应，可逐点拷贝。
- 无效点：ALSON 使用 `NaN` 标记无效点（与 RVC 用非有限 z 一致），预览/统计逻辑可直接沿用现有 `std::isfinite` 判断。

---

## 8. 集成步骤（分阶段）

### 阶段一：SDK 部署与最小验证（不接入主工程）
1. 将 ALSON SDK 安装到 `/opt/Alson`（含 `include`、`release/bin`、`debug/bin`），与 `/opt/RVC` 平级。
2. 编写独立最小 demo（可复用 `samples/cpp/PointCloudProcess_Basic.cpp`），在目标机器实测：发现、连接、采图、采点云、保存 PLY/PCD，确认坐标单位与固件匹配。
3. 验证 `LD_PRELOAD=/lib/x86_64-linux-gnu/libusb-1.0.so.0` 是否必须（ALSON 自带旧 libusb 可能与 PCL 冲突）。

### 阶段二：后端抽象与 ALSON 接入（保留 RVC）
1. 新增 `camera_backend.h` 接口与 `BackendPointCloud`/`BackendImage`。
2. 将现有 RVC 逻辑抽出为 `camera_backend_rvc.cpp`，接入 `ICameraBackend`。
3. 实现 `camera_backend_alson.cpp`，接入 ALSON SDK。
4. 在 `camera_controller.cpp` 依据 `camera.vendor` 工厂创建后端，跑通 RVC 回归（确认无退化）。

### 阶段三：数据流对接感知/规划
1. 定义 `PerceptionController` 消费点云的入参（推荐用 `BackendPointCloud` 或共享一份通用点云结构）。
2. `captureCompleted` 后把最新点云传递给 `PerceptionController`，替换其模拟数据。
3. 校准坐标系/单位，保证与机械臂、规划一致。

### 阶段四：UI 与配置化
1. `device.yaml` 落配置，控制器改为从 config 读取，删除内置默认值。
2. 按需在设置页增加相机厂商切换/设备列表展示。

### 阶段五：测试与验收
1. RVC 与 ALSON 双后端回归；2. 现场相机实测（扫描→预览→感知→规划闭环）；3. 安全/错误路径验证（断连、心跳超时、异常）。

---

## 9. 构建与部署

### 9.1 CMake 集成

```cmake
# ALSON SDK 根目录：优先项目内 resources/alson，亦支持 -DALSON_ROOT 指定
set(ALSON_ROOT "${PROJECT_ROOT}/resources/alson" CACHE PATH "ALSON SDK 根目录")
set(ALSON_INCLUDE_DIR "${ALSON_ROOT}/include")   # 需放置 alson/classic_client.h
set(ALSON_LIB_DIR "${ALSON_ROOT}/lib")           # 放置 libalson_*.so 及符号链接
```

- 链接 4 个 `.so`：`alson_classic_base`、`alson_classic_client`、`alson_communication_base`、`alson_communication_client`（其间接依赖 `alson_common` 需同目录，CMake 用文件存在性检查避免 find_library 的链接校验误判）。
- 配置 `BUILD_RPATH`/`INSTALL_RPATH` 指向 ALSON 库目录（与现有 `/opt/RVC/lib` 一致）。
- `install` 步骤拷贝 ALSON 全部 `*.so*` 到安装目录，便于整体分发。
- 库文件已从 AlsonViewer AppImage（`AlsonViewer-0.10.0.0`）抽取至 `resources/alson/lib`，含未版本化符号链接；**头文件 `alson/classic_client.h` 仍需另行放置到 `resources/alson/include`**。

### 9.2 运行时

- 由于 ALSON SDK 自带旧版 libusb，可能与系统 PCL 冲突；若点云相关程序在运行时出现符号缺失，使用 `LD_PRELOAD` 加载系统 `libusb-1.0.so.0`（见 `alson_vision_ros2/README.md` 已知问题）。
- 参考现有做法：`install` 后可直接拷贝产物分发，无需配置 `LD_LIBRARY_PATH`。

---

## 10. 安全与错误处理

- 所有 ALSON 接口用 `try/catch (ALSON::CommonException&)` 包裹，转成 `cameraError(code, message)`，**不得让异常穿过 UI 线程**。
- `connect`/`open` 失败、心跳超时、设备异常断开（`setClientEventListener`）均需进入明确安全状态并上报。
- 设备地址、端口、工艺参数一律进 `config`，禁止硬编码；日志脱敏，不打印完整路径/SN 敏感信息。
- 点云/图像数据做大小与合法性校验，防越界（沿用现有 `std::isfinite` 与点数统计）。

---

## 11. 风险与注意事项

| 风险 | 说明 | 应对 |
|------|------|------|
| SDK 未安装 | 当前系统无 `/opt/Alson`，`libalson_*.so` 未找到 | 阶段一先完成 SDK 部署 |
| libusb 冲突 | ALSON SDK 自带旧 libusb 与 PCL 冲突 | 用 `LD_PRELOAD` 加载系统 libusb |
| 单位/坐标系 | 需确认 ALSON 点云与深度图单位（推测毫米） | 阶段一实测，统一为毫米 |
| 与 RVC 并存 | 双后端会增加维护成本 | 用 `camera.vendor` 配置隔离，默认保 RVC 兼容 |
| 点云量级与渲染 | 大点云生成 QImage 预览有性能开销 | 沿用现有降采样（stride）渲染 |
| 日志冲突 | ALSON `initLog` 与 Qt 日志体系独立 | 使用独立 `LogConfig-Client.yaml`，路径可配置 |
| 固件匹配 | ALSON 相机固件须与 SDK 匹配 | 接入前校验固件版本 |

---

## 12. 文档同步清单（按 `AGENTS.md` 约定）

| 文档 | 需更新内容 |
|------|-----------|
| `AGENTS.md` | 目录结构（新增 `camera_backend_*.h/.cpp`）、关键实现要点（相机后端抽象）、变更记录 |
| `design.md` | 三层架构、相机数据流、线程、配置体系、接入契约 |
| `README.md` | 技术栈/依赖（新增 ALSON SDK）、编译运行说明 |
| `tasks.md` | 新增 ALSON 集成任务、标注完成状态 |
| 本方案 | 评审后升版并登记变更记录 |

---

## 13. 结论与建议

1. **推荐方案 B**：在 `CameraController` 内抽象 `ICameraBackend` 后端接口，以 `camera.vendor` 配置在 RVC / ALSON 间切换，QML 层零改动，满足「平滑集成」。
2. **先小步验证**：阶段一用最小 demo 实测 ALSON 采集能力与单位，确认后再做后端重构。
3. **保留 RVC 兼容**：双后端并存、默认配置兼容，避免上线切换风险。
4. **配置化**：相机 IP、端口、曝光、心跳、日志路径全部进 `build/config/device.yaml`。
5. **安全优先**：SDK 异常/断连必须转为可定位错误并进入安全态，不经 UI 线程。
