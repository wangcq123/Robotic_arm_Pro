cmake_minimum_required(VERSION 3.16)

if(CMAKE_SOURCE_DIR STREQUAL CMAKE_BINARY_DIR)
    message(FATAL_ERROR
        "禁止在源码根目录原地构建。请进入 build 目录后执行: cmake -S .. -B .")
endif()

project(sanding_ui VERSION 1.0.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)

# 目录布局：CMakeLists.txt 与 build/ 、sanding_ui/ 等目录同级。
set(PROJECT_ROOT "${CMAKE_CURRENT_SOURCE_DIR}")
set(UI_SOURCE_DIR "${PROJECT_ROOT}/sanding_ui")
set(UI_INCLUDE_DIR "${PROJECT_ROOT}/include")

# Qt Creator 可能仍传入系统 Kit 的 /usr 前缀；补充已安装环境的查找入口。
# 自定义安装位置可通过 -DSANDING_QT_ROOT=... 或同名环境变量指定。
set(SANDING_QT_ROOT "$ENV{SANDING_QT_ROOT}" CACHE PATH "Qt 5.15.15 安装根目录")
if(SANDING_QT_ROOT)
    set(Qt5_DIR "${SANDING_QT_ROOT}/lib/cmake/Qt5" CACHE PATH "Qt5 package directory" FORCE)
endif()

# Qt5Config 会优先读取组件缓存；只更新 Qt5_DIR 会混入旧版 Core/Gui 等。
# 这些路径由本次选中的 Qt5Config 重新生成，不删除构建目录中的配置和数据。
get_cmake_property(sanding_cache_variables CACHE_VARIABLES)
foreach(sanding_cache_variable IN LISTS sanding_cache_variables)
    if(sanding_cache_variable MATCHES "^Qt5[A-Za-z0-9]+_DIR$")
        unset(${sanding_cache_variable} CACHE)
        unset(${sanding_cache_variable})
    endif()
endforeach()
find_package(Qt5 5.15.15 EXACT REQUIRED
    COMPONENTS Core Gui Qml Quick Concurrent Network 3DCore 3DRender
    HINTS "${SANDING_QT_ROOT}" "$ENV{CONDA_PREFIX}"
          "$ENV{HOME}/anaconda3/envs/qt515"
          "$ENV{HOME}/miniconda3/envs/qt515")
get_target_property(sanding_qmake Qt5::qmake IMPORTED_LOCATION)
set(QT_QMAKE_EXECUTABLE "${sanding_qmake}" CACHE FILEPATH "Selected Qt qmake" FORCE)
foreach(qt_component Core Gui Qml Quick Concurrent Network 3DCore 3DRender)
    if(NOT Qt5${qt_component}_VERSION_STRING VERSION_EQUAL "5.15.15")
        message(FATAL_ERROR "Qt ${qt_component} 版本不一致，请使用 Qt 5.15.15 和独立构建目录。")
    endif()
endforeach()
message(STATUS "Qt ${Qt5Core_VERSION_STRING}: ${Qt5Core_DIR}")
find_package(RVC REQUIRED PATHS /opt/RVC/cmake NO_DEFAULT_PATH)
find_package(yaml-cpp REQUIRED)

find_path(OCCT_INCLUDE_DIR STEPControl_Reader.hxx PATHS /usr/include/opencascade REQUIRED)

# ── ALSON SDK（可选）──────────────────────────────────────
# 优先使用项目内 resources/alson，亦支持 /opt/Alson。
# 说明：ALSON 库的间接依赖需在同一目录，find_library 会做链接校验，故此处改用
# 文件存在性检查，避免因依赖解析失败而误判为未找到。
set(ALSON_ROOT "${PROJECT_ROOT}/resources/alson" CACHE PATH "ALSON SDK 根目录")
find_path(ALSON_INCLUDE_DIR alson/classic_client.h
    PATHS "${ALSON_ROOT}/include" "/opt/Alson/include" NO_DEFAULT_PATH)

set(SANDING_UI_ALSON_LIB_DIR "")
foreach(_dir "${ALSON_ROOT}/lib" "${ALSON_ROOT}/release/bin" "/opt/Alson/release/bin")
    if(EXISTS "${_dir}/libalson_classic_base.so" AND EXISTS "${_dir}/libalson_classic_client.so")
        set(SANDING_UI_ALSON_LIB_DIR "${_dir}")
        break()
    endif()
endforeach()

set(SANDING_UI_HAS_ALSON OFF)
if(ALSON_INCLUDE_DIR AND SANDING_UI_ALSON_LIB_DIR)
    set(SANDING_UI_HAS_ALSON ON)
    message(STATUS "ALSON SDK 已找到：${ALSON_ROOT}，启用 ALSON 相机后端")
else()
    message(STATUS "未找到 ALSON SDK（${ALSON_ROOT}），仅启用 RVC 相机后端")
endif()

set(UI_HEADERS
    ${UI_INCLUDE_DIR}/sanding_ui/workflow_controller.h
    ${UI_INCLUDE_DIR}/sanding_ui/calibration_controller.h
    ${UI_INCLUDE_DIR}/sanding_ui/machine_controller.h
    ${UI_INCLUDE_DIR}/sanding_ui/config_loader.h
    ${UI_INCLUDE_DIR}/sanding_ui/camera_backend.h
    ${UI_INCLUDE_DIR}/sanding_ui/camera_backend_rvc.h
    ${UI_INCLUDE_DIR}/sanding_ui/camera_controller.h
    ${UI_INCLUDE_DIR}/sanding_ui/perception_controller.h
    ${UI_INCLUDE_DIR}/sanding_ui/point_cloud_processing.h
    ${UI_INCLUDE_DIR}/sanding_ui/grinding_target.h
    ${UI_INCLUDE_DIR}/sanding_ui/grinding_path_planner.h
    ${UI_INCLUDE_DIR}/sanding_ui/grinding_tool_poses.h
    ${UI_INCLUDE_DIR}/sanding_ui/kr210_kinematics.h
    ${UI_INCLUDE_DIR}/sanding_ui/grinding_collision_check.h
    ${UI_INCLUDE_DIR}/sanding_ui/timed_grinding_preview.h
    ${UI_INCLUDE_DIR}/sanding_ui/kuka_noncontact_qualification.h
    ${UI_INCLUDE_DIR}/sanding_ui/grinding_execution_loop.h
    ${UI_INCLUDE_DIR}/sanding_ui/grinding_inspection_trace.h
    ${UI_INCLUDE_DIR}/sanding_ui/planning_ui_support.h
    ${UI_INCLUDE_DIR}/sanding_ui/engineering_support.h
    ${UI_INCLUDE_DIR}/sanding_ui/offline_controller.h
    ${UI_INCLUDE_DIR}/sanding_ui/planning_controller.h
    ${UI_INCLUDE_DIR}/sanding_ui/force_controller.h
    ${UI_INCLUDE_DIR}/sanding_ui/execution_controller.h
    ${UI_INCLUDE_DIR}/sanding_ui/safety_controller.h
    ${UI_INCLUDE_DIR}/sanding_ui/rsi_trajectory_controller.h
    ${UI_INCLUDE_DIR}/sanding_ui/recipe_manager.h
    ${UI_INCLUDE_DIR}/sanding_ui/task_manager.h
    ${UI_INCLUDE_DIR}/sanding_ui/logger.h
    ${UI_INCLUDE_DIR}/sanding_ui/theme_provider.h
    ${UI_INCLUDE_DIR}/sanding_ui/ui_metrics_provider.h
    ${UI_INCLUDE_DIR}/sanding_ui/step_geometry.h
)
if(SANDING_UI_HAS_ALSON)
    list(APPEND UI_HEADERS ${UI_INCLUDE_DIR}/sanding_ui/camera_backend_alson.h)
endif()

set(UI_SOURCES
    ${UI_SOURCE_DIR}/src/workflow_controller.cpp
    ${UI_SOURCE_DIR}/src/calibration_controller.cpp
    ${UI_SOURCE_DIR}/src/main.cpp
    ${UI_SOURCE_DIR}/src/machine_controller.cpp
    ${UI_SOURCE_DIR}/src/config_loader.cpp
    ${UI_SOURCE_DIR}/src/ui_metrics_provider.cpp
    ${UI_SOURCE_DIR}/src/camera_backend_rvc.cpp
    ${UI_SOURCE_DIR}/src/camera_controller.cpp
    ${UI_SOURCE_DIR}/src/perception_controller.cpp
    ${UI_SOURCE_DIR}/src/perception_inspection.cpp
    ${UI_SOURCE_DIR}/src/point_cloud_processing.cpp
    ${UI_SOURCE_DIR}/src/grinding_target.cpp
    ${UI_SOURCE_DIR}/src/grinding_path_planner.cpp
    ${UI_SOURCE_DIR}/src/grinding_tool_poses.cpp
    ${UI_SOURCE_DIR}/src/kr210_kinematics.cpp
    ${UI_SOURCE_DIR}/src/grinding_collision_check.cpp
    ${UI_SOURCE_DIR}/src/timed_grinding_preview.cpp
    ${UI_SOURCE_DIR}/src/kuka_noncontact_qualification.cpp
    ${UI_SOURCE_DIR}/src/grinding_execution_loop.cpp
    ${UI_SOURCE_DIR}/src/grinding_inspection_trace.cpp
    ${UI_SOURCE_DIR}/src/point_cloud_inspection.cpp
    ${UI_SOURCE_DIR}/src/point_cloud_io.cpp
    ${UI_SOURCE_DIR}/src/planning_ui_support.cpp
    ${UI_SOURCE_DIR}/src/engineering_support.cpp
    ${UI_SOURCE_DIR}/src/offline_controller.cpp
    ${UI_SOURCE_DIR}/src/planning_controller.cpp
    ${UI_SOURCE_DIR}/src/offline_pipeline.cpp
    ${UI_SOURCE_DIR}/src/offline_preview_controller.cpp
    ${UI_SOURCE_DIR}/src/force_controller.cpp
    ${UI_SOURCE_DIR}/src/execution_controller.cpp
    ${UI_SOURCE_DIR}/src/safety_controller.cpp
    ${UI_SOURCE_DIR}/src/rsi_trajectory_controller.cpp
    ${UI_SOURCE_DIR}/src/recipe_manager.cpp
    ${UI_SOURCE_DIR}/src/task_manager.cpp
    ${UI_SOURCE_DIR}/src/logger.cpp
    ${UI_SOURCE_DIR}/src/step_geometry.cpp
)
if(SANDING_UI_HAS_ALSON)
    list(APPEND UI_SOURCES ${UI_SOURCE_DIR}/src/camera_backend_alson.cpp)
endif()

# ── RSI 离线核心库（不依赖相机 SDK，供运行进程、HMI 与单元测试复用）──
set(RSI_CORE_HEADERS
    ${UI_INCLUDE_DIR}/sanding_ui/joint_trajectory.h
    ${UI_INCLUDE_DIR}/sanding_ui/rsi_protocol.h
    ${UI_INCLUDE_DIR}/sanding_ui/rsi_session.h
    ${UI_INCLUDE_DIR}/sanding_ui/rsi_simulator.h
    ${UI_INCLUDE_DIR}/sanding_ui/rsi_config_loader.h
    ${UI_INCLUDE_DIR}/sanding_ui/rsi_ipc.h
    ${UI_INCLUDE_DIR}/sanding_ui/rsi_runtime_client.h
)
set(RSI_CORE_SOURCES
    ${UI_SOURCE_DIR}/src/joint_trajectory.cpp
    ${UI_SOURCE_DIR}/src/rsi_protocol.cpp
    ${UI_SOURCE_DIR}/src/rsi_session.cpp
    ${UI_SOURCE_DIR}/src/rsi_simulator.cpp
    ${UI_SOURCE_DIR}/src/rsi_config_loader.cpp
    ${UI_SOURCE_DIR}/src/rsi_runtime_client.cpp
)
add_library(sanding_rsi_core STATIC ${RSI_CORE_SOURCES} ${RSI_CORE_HEADERS})
target_include_directories(sanding_rsi_core PUBLIC ${UI_INCLUDE_DIR})
target_link_libraries(sanding_rsi_core PUBLIC Qt5::Core Qt5::Network yaml-cpp)

# ── EKI 离线核心库（协议、工作线程会话、loopback 模拟器）──
set(EKI_CORE_HEADERS
    ${UI_INCLUDE_DIR}/sanding_ui/eki_protocol.h
    ${UI_INCLUDE_DIR}/sanding_ui/eki_session.h
    ${UI_INCLUDE_DIR}/sanding_ui/eki_simulator.h
)
set(EKI_CORE_SOURCES
    ${UI_SOURCE_DIR}/src/eki_protocol.cpp
    ${UI_SOURCE_DIR}/src/eki_session.cpp
    ${UI_SOURCE_DIR}/src/eki_simulator.cpp
)
add_library(sanding_eki_core STATIC ${EKI_CORE_SOURCES} ${EKI_CORE_HEADERS})
target_include_directories(sanding_eki_core PUBLIC ${UI_INCLUDE_DIR})
target_link_libraries(sanding_eki_core PUBLIC Qt5::Core Qt5::Network)

# ── 独立 RSI 运行进程 ─────────────────────────────────────
add_executable(sanding_rsi_runtime ${UI_SOURCE_DIR}/src/rsi_runtime_main.cpp)
target_link_libraries(sanding_rsi_runtime PRIVATE sanding_rsi_core)
set_target_properties(sanding_rsi_runtime PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")
install(TARGETS sanding_rsi_runtime DESTINATION bin)

add_executable(sanding_ui
    ${UI_SOURCE_DIR}/qml.qrc
    ${UI_SOURCES}
    ${UI_HEADERS}
)

target_include_directories(sanding_ui PRIVATE ${UI_INCLUDE_DIR} ${OCCT_INCLUDE_DIR})
if(SANDING_UI_HAS_ALSON)
    target_include_directories(sanding_ui PRIVATE ${ALSON_INCLUDE_DIR})
    target_compile_definitions(sanding_ui PRIVATE SANDING_UI_HAS_ALSON=1)
    # 使链接器能在同一目录解析 ALSON 库的间接依赖（libalson_common 等）。
    target_link_directories(sanding_ui PRIVATE "${SANDING_UI_ALSON_LIB_DIR}")
endif()

target_link_libraries(sanding_ui PRIVATE
    Qt5::Core
    Qt5::Gui
    Qt5::Qml
    Qt5::Quick
    Qt5::Concurrent
    Qt5::Network
    Qt5::3DCore
    Qt5::3DRender
    sanding_rsi_core
    sanding_eki_core
    RVC
    yaml-cpp
    # RVC 依赖海康 MVS 相机库，显式链接以解析 libRVC 中的 MV_CC_* 符号
    /opt/RVC/lib/externals/libMvCameraControl.so
    TKernel TKMath TKG2d TKG3d TKGeomBase TKBRep TKTopAlgo TKMesh
    TKXSBase TKSTEPBase TKSTEPAttr TKSTEP209 TKSTEP
)
if(SANDING_UI_HAS_ALSON)
    target_link_libraries(sanding_ui PRIVATE
        "${SANDING_UI_ALSON_LIB_DIR}/libalson_classic_base.so"
        "${SANDING_UI_ALSON_LIB_DIR}/libalson_classic_client.so"
        "${SANDING_UI_ALSON_LIB_DIR}/libalson_communication_base.so"
        "${SANDING_UI_ALSON_LIB_DIR}/libalson_communication_client.so"
    )
endif()

# Conda Qt 的预编译库需要同环境的新版 C++ 运行库；系统 GCC 仍可编译 C++17。
get_target_property(QT_CORE_LIBRARY Qt5::Core IMPORTED_LOCATION_RELEASE)
get_filename_component(QT_RUNTIME_LIBRARY_DIR "${QT_CORE_LIBRARY}" DIRECTORY)
if(EXISTS "${QT_RUNTIME_LIBRARY_DIR}/libstdc++.so.6")
    target_link_libraries(sanding_ui PRIVATE "${QT_RUNTIME_LIBRARY_DIR}/libstdc++.so.6")
    # 同时覆盖间接依赖，避免 OCCT 的系统 FreeType 与 Conda HarfBuzz 混用。
    target_link_options(sanding_ui PRIVATE "-Wl,--disable-new-dtags")
    # 运行进程与离线测试同样使用同环境 C++ 运行库。
    target_link_libraries(sanding_rsi_runtime PRIVATE "${QT_RUNTIME_LIBRARY_DIR}/libstdc++.so.6")
    target_link_options(sanding_rsi_runtime PRIVATE "-Wl,--disable-new-dtags")
endif()

set_target_properties(sanding_ui PROPERTIES
    BUILD_RPATH "/opt/RVC/lib"
    INSTALL_RPATH "/opt/RVC/lib"
)
if(SANDING_UI_HAS_ALSON)
    set_target_properties(sanding_ui PROPERTIES
        BUILD_RPATH "/opt/RVC/lib;${SANDING_UI_ALSON_LIB_DIR}"
        INSTALL_RPATH "/opt/RVC/lib;${SANDING_UI_ALSON_LIB_DIR}"
    )
endif()

install(TARGETS sanding_ui DESTINATION bin)
install(DIRECTORY ${PROJECT_ROOT}/build/config/
        DESTINATION share/sanding_ui/config)
install(DIRECTORY ${PROJECT_ROOT}/launch/
        DESTINATION share/sanding_ui/launch)
if(SANDING_UI_HAS_ALSON)
    install(DIRECTORY "${SANDING_UI_ALSON_LIB_DIR}/"
            DESTINATION share/sanding_ui/lib
            FILES_MATCHING PATTERN "*.so*")
endif()

# 独立 Qt 构建目录同步既有运行资源，避免标定模型因升级而丢失。
if(EXISTS "${PROJECT_ROOT}/build/resources")
    file(COPY "${PROJECT_ROOT}/build/resources/" DESTINATION "${CMAKE_BINARY_DIR}/resources")
endif()

include(CTest)
if(BUILD_TESTING)
    find_package(Qt5 5.15.15 EXACT REQUIRED COMPONENTS Test)
    set(TEST_SOURCES ${UI_SOURCES})
    list(REMOVE_ITEM TEST_SOURCES "${UI_SOURCE_DIR}/src/main.cpp")
    add_executable(tst_workflow tests/tst_workflow.cpp ${TEST_SOURCES} ${UI_HEADERS} ${UI_SOURCE_DIR}/qml.qrc)
    target_include_directories(tst_workflow PRIVATE ${UI_INCLUDE_DIR} ${OCCT_INCLUDE_DIR})
    target_compile_definitions(tst_workflow PRIVATE SANDING_PROJECT_ROOT="${PROJECT_ROOT}")
    if(SANDING_UI_HAS_ALSON)
        target_include_directories(tst_workflow PRIVATE ${ALSON_INCLUDE_DIR})
        target_compile_definitions(tst_workflow PRIVATE SANDING_UI_HAS_ALSON=1)
        target_link_directories(tst_workflow PRIVATE "${SANDING_UI_ALSON_LIB_DIR}")
    endif()
    get_target_property(UI_LIBRARIES sanding_ui LINK_LIBRARIES)
    target_link_libraries(tst_workflow PRIVATE ${UI_LIBRARIES} Qt5::Test)
    if(EXISTS "${QT_RUNTIME_LIBRARY_DIR}/libstdc++.so.6")
        target_link_options(tst_workflow PRIVATE "-Wl,--disable-new-dtags")
    endif()
    add_test(NAME workflow COMMAND tst_workflow)
    set_tests_properties(workflow PROPERTIES TIMEOUT 120 ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_QUICK_BACKEND=software;XDG_CACHE_HOME=/tmp/sanding-ui-test-cache")

    # 点云纯计算与文件 IO 回归，不初始化任何厂商 SDK。
    add_executable(tst_point_cloud tests/tst_point_cloud.cpp
        ${UI_SOURCE_DIR}/src/point_cloud_processing.cpp
        ${UI_SOURCE_DIR}/src/point_cloud_inspection.cpp
        ${UI_SOURCE_DIR}/src/grinding_target.cpp
        ${UI_SOURCE_DIR}/src/point_cloud_io.cpp)
    target_include_directories(tst_point_cloud PRIVATE ${UI_INCLUDE_DIR})
    target_link_libraries(tst_point_cloud PRIVATE Qt5::Core Qt5::Test)
    if(EXISTS "${QT_RUNTIME_LIBRARY_DIR}/libstdc++.so.6")
        target_link_libraries(tst_point_cloud PRIVATE "${QT_RUNTIME_LIBRARY_DIR}/libstdc++.so.6")
        target_link_options(tst_point_cloud PRIVATE "-Wl,--disable-new-dtags")
    endif()
    add_test(NAME point_cloud COMMAND tst_point_cloud)
    set_tests_properties(point_cloud PROPERTIES TIMEOUT 60)

    # 打磨目标契约、序列化与有界空间索引回归，不依赖相机/UI。
    add_executable(tst_grinding_target tests/tst_grinding_target.cpp
        ${UI_SOURCE_DIR}/src/grinding_target.cpp)
    target_include_directories(tst_grinding_target PRIVATE ${UI_INCLUDE_DIR})
    target_link_libraries(tst_grinding_target PRIVATE Qt5::Core Qt5::Test)
    if(EXISTS "${QT_RUNTIME_LIBRARY_DIR}/libstdc++.so.6")
        target_link_libraries(tst_grinding_target PRIVATE "${QT_RUNTIME_LIBRARY_DIR}/libstdc++.so.6")
        target_link_options(tst_grinding_target PRIVATE "-Wl,--disable-new-dtags")
    endif()
    add_test(NAME grinding_target COMMAND tst_grinding_target)
    set_tests_properties(grinding_target PROPERTIES TIMEOUT 120)

    # 打磨工艺路径纯离线规划回归，不依赖相机/UI/SDK。
    add_executable(tst_grinding_path tests/tst_grinding_path.cpp
        ${UI_SOURCE_DIR}/src/grinding_target.cpp
        ${UI_SOURCE_DIR}/src/grinding_path_planner.cpp)
    target_include_directories(tst_grinding_path PRIVATE ${UI_INCLUDE_DIR})
    target_link_libraries(tst_grinding_path PRIVATE Qt5::Core Qt5::Test)
    if(EXISTS "${QT_RUNTIME_LIBRARY_DIR}/libstdc++.so.6")
        target_link_libraries(tst_grinding_path PRIVATE "${QT_RUNTIME_LIBRARY_DIR}/libstdc++.so.6")
        target_link_options(tst_grinding_path PRIVATE "-Wl,--disable-new-dtags")
    endif()
    add_test(NAME grinding_path COMMAND tst_grinding_path)
    set_tests_properties(grinding_path PROPERTIES TIMEOUT 120)

    # V1.17 工件定位与工具姿态离线回归，不依赖相机/UI/SDK。
    add_executable(tst_grinding_tool_poses tests/tst_grinding_tool_poses.cpp
        ${UI_SOURCE_DIR}/src/grinding_target.cpp
        ${UI_SOURCE_DIR}/src/grinding_path_planner.cpp
        ${UI_SOURCE_DIR}/src/grinding_tool_poses.cpp)
    target_include_directories(tst_grinding_tool_poses PRIVATE ${UI_INCLUDE_DIR})
    target_link_libraries(tst_grinding_tool_poses PRIVATE Qt5::Core Qt5::Test)
    if(EXISTS "${QT_RUNTIME_LIBRARY_DIR}/libstdc++.so.6")
        target_link_libraries(tst_grinding_tool_poses PRIVATE "${QT_RUNTIME_LIBRARY_DIR}/libstdc++.so.6")
        target_link_options(tst_grinding_tool_poses PRIVATE "-Wl,--disable-new-dtags")
    endif()
    add_test(NAME grinding_tool_poses COMMAND tst_grinding_tool_poses)
    set_tests_properties(grinding_tool_poses PROPERTIES TIMEOUT 120)

    # V1.18 KR210 连续运动学离线回归（纯计算，不依赖设备）。
    add_executable(tst_kr210_kinematics tests/tst_kr210_kinematics.cpp
        ${UI_SOURCE_DIR}/src/joint_trajectory.cpp
        ${UI_SOURCE_DIR}/src/grinding_target.cpp
        ${UI_SOURCE_DIR}/src/grinding_path_planner.cpp
        ${UI_SOURCE_DIR}/src/grinding_tool_poses.cpp
        ${UI_SOURCE_DIR}/src/kr210_kinematics.cpp)
    target_include_directories(tst_kr210_kinematics PRIVATE ${UI_INCLUDE_DIR})
    target_link_libraries(tst_kr210_kinematics PRIVATE Qt5::Core Qt5::Test)
    if(EXISTS "${QT_RUNTIME_LIBRARY_DIR}/libstdc++.so.6")
        target_link_libraries(tst_kr210_kinematics PRIVATE "${QT_RUNTIME_LIBRARY_DIR}/libstdc++.so.6")
        target_link_options(tst_kr210_kinematics PRIVATE "-Wl,--disable-new-dtags")
    endif()
    add_test(NAME kr210_kinematics COMMAND tst_kr210_kinematics)
    set_tests_properties(kr210_kinematics PROPERTIES TIMEOUT 120)

    # V1.19 碰撞检测与空行程避障离线回归（纯计算，不依赖设备）。
    add_executable(tst_grinding_collision tests/tst_grinding_collision.cpp
        ${UI_SOURCE_DIR}/src/joint_trajectory.cpp
        ${UI_SOURCE_DIR}/src/grinding_target.cpp
        ${UI_SOURCE_DIR}/src/grinding_path_planner.cpp
        ${UI_SOURCE_DIR}/src/grinding_tool_poses.cpp
        ${UI_SOURCE_DIR}/src/kr210_kinematics.cpp
        ${UI_SOURCE_DIR}/src/grinding_collision_check.cpp)
    target_include_directories(tst_grinding_collision PRIVATE ${UI_INCLUDE_DIR})
    target_link_libraries(tst_grinding_collision PRIVATE Qt5::Core Qt5::Test)
    if(EXISTS "${QT_RUNTIME_LIBRARY_DIR}/libstdc++.so.6")
        target_link_libraries(tst_grinding_collision PRIVATE "${QT_RUNTIME_LIBRARY_DIR}/libstdc++.so.6")
        target_link_options(tst_grinding_collision PRIVATE "-Wl,--disable-new-dtags")
    endif()
    add_test(NAME grinding_collision COMMAND tst_grinding_collision)
    set_tests_properties(grinding_collision PROPERTIES TIMEOUT 120)

    add_executable(tst_timed_preview tests/tst_timed_preview.cpp
        ${UI_SOURCE_DIR}/src/joint_trajectory.cpp
        ${UI_SOURCE_DIR}/src/grinding_target.cpp
        ${UI_SOURCE_DIR}/src/grinding_path_planner.cpp
        ${UI_SOURCE_DIR}/src/grinding_tool_poses.cpp
        ${UI_SOURCE_DIR}/src/kr210_kinematics.cpp
        ${UI_SOURCE_DIR}/src/grinding_collision_check.cpp
        ${UI_SOURCE_DIR}/src/timed_grinding_preview.cpp)
    target_include_directories(tst_timed_preview PRIVATE ${UI_INCLUDE_DIR})
    target_link_libraries(tst_timed_preview PRIVATE Qt5::Core Qt5::Test)
    if(EXISTS "${QT_RUNTIME_LIBRARY_DIR}/libstdc++.so.6")
        target_link_libraries(tst_timed_preview PRIVATE "${QT_RUNTIME_LIBRARY_DIR}/libstdc++.so.6")
        target_link_options(tst_timed_preview PRIVATE "-Wl,--disable-new-dtags")
    endif()
    add_test(NAME timed_preview COMMAND tst_timed_preview)
    set_tests_properties(timed_preview PROPERTIES TIMEOUT 120)

    add_executable(tst_offline_pipeline tests/tst_offline_pipeline.cpp
        ${UI_SOURCE_DIR}/src/joint_trajectory.cpp
        ${UI_SOURCE_DIR}/src/grinding_target.cpp
        ${UI_SOURCE_DIR}/src/grinding_path_planner.cpp
        ${UI_SOURCE_DIR}/src/grinding_tool_poses.cpp
        ${UI_SOURCE_DIR}/src/kr210_kinematics.cpp
        ${UI_SOURCE_DIR}/src/grinding_collision_check.cpp
        ${UI_SOURCE_DIR}/src/timed_grinding_preview.cpp
        ${UI_SOURCE_DIR}/src/offline_pipeline.cpp)
    target_include_directories(tst_offline_pipeline PRIVATE ${UI_INCLUDE_DIR})
    target_link_libraries(tst_offline_pipeline PRIVATE Qt5::Core Qt5::Test)
    if(EXISTS "${QT_RUNTIME_LIBRARY_DIR}/libstdc++.so.6")
        target_link_libraries(tst_offline_pipeline PRIVATE "${QT_RUNTIME_LIBRARY_DIR}/libstdc++.so.6")
        target_link_options(tst_offline_pipeline PRIVATE "-Wl,--disable-new-dtags")
    endif()
    add_test(NAME offline_pipeline COMMAND tst_offline_pipeline)
    set_tests_properties(offline_pipeline PROPERTIES TIMEOUT 120)

    add_executable(tst_kuka_qualification tests/tst_kuka_qualification.cpp
        ${UI_SOURCE_DIR}/src/kuka_noncontact_qualification.cpp)
    target_include_directories(tst_kuka_qualification PRIVATE ${UI_INCLUDE_DIR})
    target_link_libraries(tst_kuka_qualification PRIVATE Qt5::Core Qt5::Test)
    if(EXISTS "${QT_RUNTIME_LIBRARY_DIR}/libstdc++.so.6")
        target_link_libraries(tst_kuka_qualification PRIVATE "${QT_RUNTIME_LIBRARY_DIR}/libstdc++.so.6")
        target_link_options(tst_kuka_qualification PRIVATE "-Wl,--disable-new-dtags")
    endif()
    add_test(NAME kuka_qualification COMMAND tst_kuka_qualification)
    set_tests_properties(kuka_qualification PROPERTIES TIMEOUT 120)

    add_executable(tst_grinding_execution_loop tests/tst_grinding_execution_loop.cpp
        ${UI_SOURCE_DIR}/src/grinding_execution_loop.cpp)
    target_include_directories(tst_grinding_execution_loop PRIVATE ${UI_INCLUDE_DIR})
    target_link_libraries(tst_grinding_execution_loop PRIVATE Qt5::Core Qt5::Test)
    if(EXISTS "${QT_RUNTIME_LIBRARY_DIR}/libstdc++.so.6")
        target_link_libraries(tst_grinding_execution_loop PRIVATE "${QT_RUNTIME_LIBRARY_DIR}/libstdc++.so.6")
        target_link_options(tst_grinding_execution_loop PRIVATE "-Wl,--disable-new-dtags")
    endif()
    add_test(NAME grinding_execution_loop COMMAND tst_grinding_execution_loop)
    set_tests_properties(grinding_execution_loop PROPERTIES TIMEOUT 120)

    add_executable(tst_grinding_inspection_trace tests/tst_grinding_inspection_trace.cpp
        ${UI_SOURCE_DIR}/src/grinding_inspection_trace.cpp)
    target_include_directories(tst_grinding_inspection_trace PRIVATE ${UI_INCLUDE_DIR})
    target_link_libraries(tst_grinding_inspection_trace PRIVATE Qt5::Core Qt5::Test)
    if(EXISTS "${QT_RUNTIME_LIBRARY_DIR}/libstdc++.so.6")
        target_link_libraries(tst_grinding_inspection_trace PRIVATE "${QT_RUNTIME_LIBRARY_DIR}/libstdc++.so.6")
        target_link_options(tst_grinding_inspection_trace PRIVATE "-Wl,--disable-new-dtags")
    endif()
    add_test(NAME grinding_inspection_trace COMMAND tst_grinding_inspection_trace)
    set_tests_properties(grinding_inspection_trace PROPERTIES TIMEOUT 120)

    add_executable(tst_planning_ui_support tests/tst_planning_ui_support.cpp
        ${UI_SOURCE_DIR}/src/joint_trajectory.cpp
        ${UI_SOURCE_DIR}/src/grinding_target.cpp
        ${UI_SOURCE_DIR}/src/grinding_path_planner.cpp
        ${UI_SOURCE_DIR}/src/grinding_tool_poses.cpp
        ${UI_SOURCE_DIR}/src/kr210_kinematics.cpp
        ${UI_SOURCE_DIR}/src/grinding_collision_check.cpp
        ${UI_SOURCE_DIR}/src/timed_grinding_preview.cpp
        ${UI_SOURCE_DIR}/src/offline_pipeline.cpp
        ${UI_SOURCE_DIR}/src/planning_ui_support.cpp)
    target_include_directories(tst_planning_ui_support PRIVATE ${UI_INCLUDE_DIR})
    target_link_libraries(tst_planning_ui_support PRIVATE Qt5::Core Qt5::Test)
    if(EXISTS "${QT_RUNTIME_LIBRARY_DIR}/libstdc++.so.6")
        target_link_libraries(tst_planning_ui_support PRIVATE "${QT_RUNTIME_LIBRARY_DIR}/libstdc++.so.6")
        target_link_options(tst_planning_ui_support PRIVATE "-Wl,--disable-new-dtags")
    endif()
    add_test(NAME planning_ui_support COMMAND tst_planning_ui_support)
    set_tests_properties(planning_ui_support PROPERTIES TIMEOUT 120)

    add_executable(tst_engineering_support tests/tst_engineering_support.cpp
        ${UI_SOURCE_DIR}/src/joint_trajectory.cpp
        ${UI_SOURCE_DIR}/src/grinding_target.cpp
        ${UI_SOURCE_DIR}/src/grinding_path_planner.cpp
        ${UI_SOURCE_DIR}/src/grinding_tool_poses.cpp
        ${UI_SOURCE_DIR}/src/kr210_kinematics.cpp
        ${UI_SOURCE_DIR}/src/grinding_collision_check.cpp
        ${UI_SOURCE_DIR}/src/timed_grinding_preview.cpp
        ${UI_SOURCE_DIR}/src/offline_pipeline.cpp
        ${UI_SOURCE_DIR}/src/kuka_noncontact_qualification.cpp
        ${UI_SOURCE_DIR}/src/grinding_execution_loop.cpp
        ${UI_SOURCE_DIR}/src/grinding_inspection_trace.cpp
        ${UI_SOURCE_DIR}/src/engineering_support.cpp)
    target_include_directories(tst_engineering_support PRIVATE ${UI_INCLUDE_DIR})
    target_link_libraries(tst_engineering_support PRIVATE Qt5::Core Qt5::Test)
    if(EXISTS "${QT_RUNTIME_LIBRARY_DIR}/libstdc++.so.6")
        target_link_libraries(tst_engineering_support PRIVATE "${QT_RUNTIME_LIBRARY_DIR}/libstdc++.so.6")
        target_link_options(tst_engineering_support PRIVATE "-Wl,--disable-new-dtags")
    endif()
    add_test(NAME engineering_support COMMAND tst_engineering_support)
    set_tests_properties(engineering_support PROPERTIES TIMEOUT 120)

    # 不依赖相机 SDK 的 RSI 离线回归测试。
    add_executable(tst_rsi tests/tst_rsi.cpp)
    target_include_directories(tst_rsi PRIVATE ${UI_INCLUDE_DIR})
    target_link_libraries(tst_rsi PRIVATE sanding_rsi_core Qt5::Test)
    if(EXISTS "${QT_RUNTIME_LIBRARY_DIR}/libstdc++.so.6")
        target_link_libraries(tst_rsi PRIVATE "${QT_RUNTIME_LIBRARY_DIR}/libstdc++.so.6")
        target_link_options(tst_rsi PRIVATE "-Wl,--disable-new-dtags")
    endif()
    add_test(NAME rsi COMMAND tst_rsi)
    set_tests_properties(rsi PROPERTIES TIMEOUT 120 ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

    # EKI 离线协议/会话/模拟器回归，不依赖相机 SDK。
    add_executable(tst_eki tests/tst_eki.cpp)
    target_include_directories(tst_eki PRIVATE ${UI_INCLUDE_DIR})
    target_link_libraries(tst_eki PRIVATE sanding_eki_core Qt5::Test)
    if(EXISTS "${QT_RUNTIME_LIBRARY_DIR}/libstdc++.so.6")
        target_link_libraries(tst_eki PRIVATE "${QT_RUNTIME_LIBRARY_DIR}/libstdc++.so.6")
        target_link_options(tst_eki PRIVATE "-Wl,--disable-new-dtags")
    endif()
    add_test(NAME eki COMMAND tst_eki)
    set_tests_properties(eki PROPERTIES TIMEOUT 120 ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
endif()
