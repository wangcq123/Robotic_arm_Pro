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

find_package(Qt5 5.12 REQUIRED COMPONENTS Core Gui Qml Quick Concurrent 3DCore 3DRender)
find_package(RVC REQUIRED PATHS /opt/RVC/cmake NO_DEFAULT_PATH)

find_path(OCCT_INCLUDE_DIR STEPControl_Reader.hxx PATHS /usr/include/opencascade REQUIRED)

set(UI_HEADERS
    ${UI_INCLUDE_DIR}/sanding_ui/machine_controller.h
    ${UI_INCLUDE_DIR}/sanding_ui/camera_controller.h
    ${UI_INCLUDE_DIR}/sanding_ui/perception_controller.h
    ${UI_INCLUDE_DIR}/sanding_ui/planning_controller.h
    ${UI_INCLUDE_DIR}/sanding_ui/force_controller.h
    ${UI_INCLUDE_DIR}/sanding_ui/execution_controller.h
    ${UI_INCLUDE_DIR}/sanding_ui/safety_controller.h
    ${UI_INCLUDE_DIR}/sanding_ui/recipe_manager.h
    ${UI_INCLUDE_DIR}/sanding_ui/task_manager.h
    ${UI_INCLUDE_DIR}/sanding_ui/logger.h
    ${UI_INCLUDE_DIR}/sanding_ui/theme_provider.h
    ${UI_INCLUDE_DIR}/sanding_ui/ui_metrics_provider.h
    ${UI_INCLUDE_DIR}/sanding_ui/step_geometry.h
)

set(UI_SOURCES
    ${UI_SOURCE_DIR}/src/main.cpp
    ${UI_SOURCE_DIR}/src/machine_controller.cpp
    ${UI_SOURCE_DIR}/src/camera_controller.cpp
    ${UI_SOURCE_DIR}/src/perception_controller.cpp
    ${UI_SOURCE_DIR}/src/planning_controller.cpp
    ${UI_SOURCE_DIR}/src/force_controller.cpp
    ${UI_SOURCE_DIR}/src/execution_controller.cpp
    ${UI_SOURCE_DIR}/src/safety_controller.cpp
    ${UI_SOURCE_DIR}/src/recipe_manager.cpp
    ${UI_SOURCE_DIR}/src/task_manager.cpp
    ${UI_SOURCE_DIR}/src/logger.cpp
    ${UI_SOURCE_DIR}/src/step_geometry.cpp
)

add_executable(sanding_ui
    ${UI_SOURCE_DIR}/qml.qrc
    ${UI_SOURCES}
    ${UI_HEADERS}
)

target_include_directories(sanding_ui PRIVATE ${UI_INCLUDE_DIR} ${OCCT_INCLUDE_DIR})

target_link_libraries(sanding_ui PRIVATE
    Qt5::Core
    Qt5::Gui
    Qt5::Qml
    Qt5::Quick
    Qt5::Concurrent
    Qt5::3DCore
    Qt5::3DRender
    RVC
    # RVC 依赖海康 MVS 相机库，显式链接以解析 libRVC 中的 MV_CC_* 符号
    /opt/RVC/lib/externals/libMvCameraControl.so
    TKernel TKMath TKG2d TKG3d TKGeomBase TKBRep TKTopAlgo TKMesh
    TKXSBase TKSTEPBase TKSTEPAttr TKSTEP209 TKSTEP
)

set_target_properties(sanding_ui PROPERTIES
    BUILD_RPATH "/opt/RVC/lib"
    INSTALL_RPATH "/opt/RVC/lib"
)

install(TARGETS sanding_ui DESTINATION bin)
install(DIRECTORY ${PROJECT_ROOT}/build/config/
        DESTINATION share/sanding_ui/config)
install(DIRECTORY ${PROJECT_ROOT}/launch/
        DESTINATION share/sanding_ui/launch)
