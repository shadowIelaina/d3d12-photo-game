# =============================================================================
# 提灯者 · 拍照游戏 —— 顶层构建脚本
#   Windows + VS2022：生成 D3D12 可执行程序
#   Linux / Windows：生成纯逻辑测试（不依赖 D3D12）
#   tools/asset_bake：离线资产烘焙工具（cgltf 只进这里，不进游戏 exe）
# =============================================================================
cmake_minimum_required(VERSION 3.20)
project(LanternPhotographer VERSION 0.3.3 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(MSVC)
    # 源码为 UTF-8 中文注释/字符串，必须显式告诉 MSVC
    add_compile_options(/utf-8)
    # 显式钉住 /std:c++17：CMake 依据 CXX_STANDARD 也会加一次，这里重复写一遍，
    # 防止某些生成器/工具链把标准落回默认的 C++14（MSVC 14.40 起的 STL 已经
    # 不支持 C++14），也避免 VS 工程与命令行构建走到不同的标准上。
    add_compile_options(/std:c++17)
endif()

# -----------------------------------------------------------------------------
# 纯逻辑核心：不依赖任何平台头文件，Linux 下可直接编译
# -----------------------------------------------------------------------------
add_library(lantern_core STATIC
    src/core/SceneLibrary.cpp
    src/core/MeshBuilder.cpp
    src/core/StateMachine.cpp
    src/core/PhotoJudge.cpp
    src/core/CharacterController.cpp
    src/core/CameraRig.cpp
    src/core/GameSession.cpp
    src/core/AppSettings.cpp
)
target_include_directories(lantern_core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src/core)
if(MSVC)
    target_compile_options(lantern_core PRIVATE /W4)
else()
    target_compile_options(lantern_core PRIVATE -Wall -Wextra -Wpedantic)
endif()

# -----------------------------------------------------------------------------
# 纯逻辑测试：状态机 / 6 米限制 / 八步判定 / 评分 / 碰撞 / 程序化模型 / 场景数据
# -----------------------------------------------------------------------------
option(LANTERN_BUILD_TESTS "构建纯逻辑测试" ON)
if(LANTERN_BUILD_TESTS)
    add_executable(lantern_logic_tests
        tests/main.cpp
        tests/test_state_machine.cpp
        tests/test_movement.cpp
        tests/test_aim_bounds.cpp
        tests/test_judge.cpp
        tests/test_geometry.cpp
        tests/test_camera.cpp
        tests/test_settings.cpp
        tests/test_scene_data.cpp
        tests/test_texture_layout.cpp
    )
    target_link_libraries(lantern_logic_tests PRIVATE lantern_core)
    target_include_directories(lantern_logic_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/tests
                                                          ${CMAKE_CURRENT_SOURCE_DIR}/src/render)
    enable_testing()
    add_test(NAME lantern_logic_tests COMMAND lantern_logic_tests)
endif()

# -----------------------------------------------------------------------------
# 离线资产烘焙工具（P1）：cgltf + stb_image 只被它使用
#   不进游戏产物，默认不构建（需要素材与几分钟时间）
# -----------------------------------------------------------------------------
option(LANTERN_BUILD_BAKE_TOOL "构建离线资产烘焙工具 asset_bake" OFF)
if(LANTERN_BUILD_BAKE_TOOL)
    add_executable(asset_bake tools/asset_bake/main.cpp)
    target_include_directories(asset_bake PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/tools/asset_bake)
    if(MSVC)
        target_compile_options(asset_bake PRIVATE /W3)
    else()
        target_compile_options(asset_bake PRIVATE -Wall -Wextra)
    endif()
endif()

# -----------------------------------------------------------------------------
# Windows 渲染层：D3D12 + Win32 + ImGui（v0.3.0：PBR + IBL + 阴影 + Bloom/ACES/FXAA）
# -----------------------------------------------------------------------------
if(WIN32)
    set(IMGUI_DIR ${CMAKE_CURRENT_SOURCE_DIR}/third_party/imgui)

    add_library(lantern_imgui STATIC
        ${IMGUI_DIR}/imgui.cpp
        ${IMGUI_DIR}/imgui_draw.cpp
        ${IMGUI_DIR}/imgui_tables.cpp
        ${IMGUI_DIR}/imgui_widgets.cpp
        ${IMGUI_DIR}/backends/imgui_impl_dx12.cpp
        ${IMGUI_DIR}/backends/imgui_impl_win32.cpp
    )
    target_include_directories(lantern_imgui PUBLIC ${IMGUI_DIR} ${IMGUI_DIR}/backends)
    target_compile_definitions(lantern_imgui PRIVATE IMGUI_DISABLE_OBSOLETE_FUNCTIONS)
    if(MSVC)
        target_compile_options(lantern_imgui PRIVATE /W3)
    endif()
    target_link_libraries(lantern_imgui PUBLIC d3d12 dxgi)

    add_executable(LanternPhotographer WIN32
        src/app/main.cpp
        src/app/Win32App.cpp
        src/render/d3d12/Log.cpp
        src/render/d3d12/CrashDump.cpp
        src/render/d3d12/GfxDevice.cpp
        src/render/d3d12/Pipeline.cpp
        src/render/d3d12/GpuMesh.cpp
        src/render/d3d12/TextureLoader.cpp
        src/render/d3d12/Material.cpp
        src/render/d3d12/SceneAssets.cpp
        src/render/d3d12/Ibl.cpp
        src/render/d3d12/ShadowMap.cpp
        src/render/d3d12/PostProcess.cpp
        src/render/d3d12/Renderer.cpp
        src/render/d3d12/ImGuiLayer.cpp
    )
    target_include_directories(LanternPhotographer PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/src
        ${CMAKE_CURRENT_SOURCE_DIR}/src/core
        ${CMAKE_CURRENT_SOURCE_DIR}/src/render/d3d12
    )
    target_link_libraries(LanternPhotographer PRIVATE
        lantern_core
        lantern_imgui
        d3d12
        dxgi
        d3dcompiler
        dbghelp
        user32
    )
    target_compile_definitions(LanternPhotographer PRIVATE
        UNICODE
        _UNICODE
        NOMINMAX
        WIN32_LEAN_AND_MEAN
    )
    if(MSVC)
        target_compile_options(LanternPhotographer PRIVATE /W4)
    endif()

    # HLSL 在运行时由 D3DCompileFromFile 编译，需要把整个 shaders/ 目录放到 exe 同级
    # （Pbr.hlsl 通过 #include "Common.hlsli" 依赖同目录文件）
    add_custom_command(TARGET LanternPhotographer POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_directory
            ${CMAKE_CURRENT_SOURCE_DIR}/src/render/shaders
            $<TARGET_FILE_DIR:LanternPhotographer>/shaders
        COMMENT "复制 HLSL 着色器到输出目录"
    )

    # 离线烘焙的资产（.lmesh/.lmat/.dds/.hdr）也复制到 exe 同级，双击即可运行
    if(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/assets)
        add_custom_command(TARGET LanternPhotographer POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E copy_directory
                ${CMAKE_CURRENT_SOURCE_DIR}/assets
                $<TARGET_FILE_DIR:LanternPhotographer>/assets
            COMMENT "复制烘焙资产到输出目录"
        )
    endif()
endif()
