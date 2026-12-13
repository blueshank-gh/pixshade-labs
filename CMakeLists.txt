cmake_minimum_required(VERSION 3.25)

project(psl VERSION 0.5.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)

if(MSVC)
    add_compile_options(/MP)
endif()

if(NOT CMAKE_CONFIGURATION_TYPES AND NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "" FORCE)
endif()

file(WRITE "${CMAKE_BINARY_DIR}/version.txt" "${PROJECT_VERSION}\n")
set(PSL_VERSION_TWEAK "${PROJECT_VERSION_TWEAK}")
if(PSL_VERSION_TWEAK STREQUAL "")
    set(PSL_VERSION_TWEAK 0)
endif()
configure_file(
    "${CMAKE_CURRENT_SOURCE_DIR}/src/platform/win32/psl.rc.in"
    "${CMAKE_BINARY_DIR}/psl.rc"
    @ONLY
)

set(IMGUI_DIR "${CMAKE_CURRENT_SOURCE_DIR}/third_party/imgui")

add_library(psl_imgui STATIC
    "${IMGUI_DIR}/imgui.cpp"
    "${IMGUI_DIR}/imgui_draw.cpp"
    "${IMGUI_DIR}/imgui_tables.cpp"
    "${IMGUI_DIR}/imgui_widgets.cpp"
    "${IMGUI_DIR}/backends/imgui_impl_win32.cpp"
    "${IMGUI_DIR}/backends/imgui_impl_dx9.cpp"
)
target_include_directories(psl_imgui PUBLIC
    "${IMGUI_DIR}"
    "${IMGUI_DIR}/backends"
)
target_compile_definitions(psl_imgui PUBLIC
    UNICODE
    _UNICODE
    NOMINMAX
    WIN32_LEAN_AND_MEAN
)
target_compile_options(psl_imgui PRIVATE /utf-8 /W3)
target_link_libraries(psl_imgui PUBLIC d3d9 dxguid)

set(EDITOR_DIR "${CMAKE_CURRENT_SOURCE_DIR}/third_party/ImGuiColorTextEdit")

add_library(psl_editor STATIC
    "${EDITOR_DIR}/TextEditor.cpp"
)
target_include_directories(psl_editor PUBLIC "${EDITOR_DIR}")
target_link_libraries(psl_editor PUBLIC psl_imgui)
target_compile_definitions(psl_editor PRIVATE IMGUI_DEFINE_MATH_OPERATORS)
target_compile_options(psl_editor PRIVATE /utf-8 /W3)

set(NODE_EDITOR_DIR "${CMAKE_CURRENT_SOURCE_DIR}/third_party/imgui-node-editor")

add_library(psl_node_editor STATIC
    "${NODE_EDITOR_DIR}/imgui_node_editor.cpp"
    "${NODE_EDITOR_DIR}/imgui_node_editor_api.cpp"
    "${NODE_EDITOR_DIR}/imgui_canvas.cpp"
    "${NODE_EDITOR_DIR}/crude_json.cpp"
)
target_include_directories(psl_node_editor PUBLIC "${NODE_EDITOR_DIR}")
target_link_libraries(psl_node_editor PUBLIC psl_imgui)
target_compile_definitions(psl_node_editor PRIVATE IMGUI_DEFINE_MATH_OPERATORS)
target_compile_options(psl_node_editor PRIVATE /utf-8 /W3)

set(LUA_DIR "${CMAKE_CURRENT_SOURCE_DIR}/third_party/lua")
set(LUA_CORE
    lapi lcode lctype ldebug ldo ldump lfunc lgc llex lmem lobject lopcodes lparser lstate lstring ltable ltm lundump lvm lzio
)
set(LUA_LIB
    lauxlib lbaselib lcorolib ldblib liolib lmathlib loadlib loslib lstrlib ltablib lutf8lib linit
)
set(LUA_SOURCES)
foreach(LUA_FILE ${LUA_CORE} ${LUA_LIB})
    list(APPEND LUA_SOURCES "${LUA_DIR}/${LUA_FILE}.c")
endforeach()

add_library(psl_lua STATIC ${LUA_SOURCES})
target_include_directories(psl_lua PUBLIC "${LUA_DIR}")
target_compile_definitions(psl_lua PRIVATE LUA_USE_WINDOWS _CRT_SECURE_NO_WARNINGS)
target_compile_options(psl_lua PRIVATE /W0)

set(PSL_APP_SOURCES
    src/app/app.cpp
    src/app/app_internal.cpp
    src/app/capture.cpp
    src/app/diagnostics.cpp
    src/app/explorer_actions.cpp
    src/app/frame.cpp
    src/app/graph_actions.cpp
    src/app/project_actions.cpp
    src/app/scenario_actions.cpp
    src/app/shader_actions.cpp
    src/app/state_actions.cpp
    src/app/verify.cpp
    src/app/workflow.cpp
)
set(PSL_CORE_SOURCES
    src/core/profiler.cpp
)
set(PSL_DATA_SOURCES
    src/data/json.cpp
    src/data/util.cpp
)
set(PSL_PROJECT_SOURCES
    src/project/presets.cpp
    src/project/project.cpp
    src/project/scenario.cpp
)
set(PSL_GRAPH_SOURCES
    src/graph/graph.cpp
    src/graph/graph_nodes.cpp
    src/graph/graph_nodes_bindings.cpp
    src/graph/graph_nodes_camera.cpp
    src/graph/graph_nodes_constants.cpp
    src/graph/graph_nodes_inputs.cpp
    src/graph/graph_nodes_lua.cpp
    src/graph/graph_nodes_material.cpp
    src/graph/graph_nodes_math.cpp
    src/graph/graph_nodes_matrix.cpp
    src/graph/graph_nodes_scene.cpp
    src/graph/graph_nodes_vector.cpp
)
set(PSL_SCRIPT_SOURCES
    src/script/script_engine.cpp
)
set(PSL_RENDER_SOURCES
    src/render/bsp_map.cpp
    src/render/obj_loader.cpp
    src/backends/d3d11/backend.cpp
    src/backends/d3d12/backend.cpp
    src/backends/d3d9/backend.cpp
    src/render/shader.cpp
    src/render/surfaces.cpp
    src/render/textures.cpp
)
set(PSL_UI_SOURCES
    src/ui/editor_tabs.cpp
    src/ui/graph_ui.cpp
    src/ui/panel_rail.cpp
    src/ui/panel_registry.cpp
    src/ui/ui.cpp
    src/ui/ui_common.cpp
    src/ui/panels/code_editor_panel.cpp
    src/ui/panels/compiler_panel.cpp
    src/ui/panels/inspector_panel.cpp
    src/ui/panels/profiler_panel.cpp
    src/ui/panels/project_panel.cpp
    src/ui/panels/shaders_panel.cpp
    src/ui/panels/viewport_panel.cpp
    src/ui/panels/workflow_panel.cpp
)
set(PSL_PLATFORM_SOURCES
    src/platform/win32/main.cpp
    "${CMAKE_BINARY_DIR}/psl.rc"
)

add_executable(psl WIN32
    ${PSL_APP_SOURCES}
    ${PSL_CORE_SOURCES}
    ${PSL_DATA_SOURCES}
    ${PSL_PROJECT_SOURCES}
    ${PSL_GRAPH_SOURCES}
    ${PSL_SCRIPT_SOURCES}
    ${PSL_RENDER_SOURCES}
    ${PSL_UI_SOURCES}
    ${PSL_PLATFORM_SOURCES}
)

target_include_directories(psl PRIVATE
    src
    "${CMAKE_CURRENT_SOURCE_DIR}/third_party"
)
target_precompile_headers(psl PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src/pch.h")
target_compile_definitions(psl PRIVATE
    UNICODE
    _UNICODE
    NOMINMAX
    WIN32_LEAN_AND_MEAN
    "PSL_VERSION=\"${PROJECT_VERSION}\""
)
target_compile_options(psl PRIVATE /utf-8 /W4 /permissive- /WX)
target_link_options(psl PRIVATE /Brepro)
target_link_libraries(psl PRIVATE
    psl_imgui
    psl_editor
    psl_node_editor
    psl_lua
    d3d9
    d3d11
    d3d12
    dxgi
    d3dcompiler
    dxguid
    windowscodecs
    ole32
    shell32
    comdlg32
    winmm
)

set_target_properties(psl PROPERTIES
    OUTPUT_NAME "psl"
    VS_DEBUGGER_WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}"
)

add_custom_command(TARGET psl POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E make_directory "$<TARGET_FILE_DIR:psl>/logos"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different "${CMAKE_CURRENT_SOURCE_DIR}/logos/full.png" "$<TARGET_FILE_DIR:psl>/logos/full.png"
)

set(PSL_OUTPUT_DIR "${CMAKE_BINARY_DIR}/bin")
set_target_properties(psl PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${PSL_OUTPUT_DIR}"
    RUNTIME_OUTPUT_DIRECTORY_DEBUG "${PSL_OUTPUT_DIR}/Debug"
    RUNTIME_OUTPUT_DIRECTORY_RELEASE "${PSL_OUTPUT_DIR}/Release"
    RUNTIME_OUTPUT_DIRECTORY_RELWITHDEBINFO "${PSL_OUTPUT_DIR}/RelWithDebInfo"
    RUNTIME_OUTPUT_DIRECTORY_MINSIZEREL "${PSL_OUTPUT_DIR}/MinSizeRel"
    PDB_OUTPUT_DIRECTORY "${PSL_OUTPUT_DIR}"
)

install(TARGETS psl
    RUNTIME DESTINATION .
)

install(DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/logos/"
    DESTINATION logos
)

install(FILES
    "${CMAKE_CURRENT_SOURCE_DIR}/LICENSE"
    "${CMAKE_CURRENT_SOURCE_DIR}/NOTICE"
    "${CMAKE_CURRENT_SOURCE_DIR}/THIRD_PARTY_NOTICES.md"
    "${CMAKE_CURRENT_SOURCE_DIR}/README.md"
    DESTINATION .
)

install(DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/examples/"
    DESTINATION examples
    PATTERN "captures" EXCLUDE
    PATTERN ".psl" EXCLUDE
    PATTERN "*.log" EXCLUDE
    PATTERN "*.tmp" EXCLUDE
)

if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/docs")
    install(DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/docs/"
        DESTINATION docs
    )
endif()

install(FILES "${CMAKE_CURRENT_SOURCE_DIR}/third_party/nlohmann/LICENSE.MIT"
    DESTINATION licenses/nlohmann
)
install(FILES "${CMAKE_CURRENT_SOURCE_DIR}/third_party/imgui/LICENSE.txt"
    DESTINATION licenses/imgui
)
install(FILES "${CMAKE_CURRENT_SOURCE_DIR}/third_party/imgui/LICENSE-ProggyClean.txt"
    DESTINATION licenses/imgui
)
install(FILES "${CMAKE_CURRENT_SOURCE_DIR}/third_party/imgui-node-editor/LICENSE"
    DESTINATION licenses/imgui-node-editor
)
install(FILES "${CMAKE_CURRENT_SOURCE_DIR}/third_party/lua/LICENSE"
    DESTINATION licenses/lua
)
install(FILES "${CMAKE_CURRENT_SOURCE_DIR}/third_party/ImGuiColorTextEdit/LICENSE"
    DESTINATION licenses/ImGuiColorTextEdit
)

set(CPACK_GENERATOR "ZIP")
set(CPACK_PACKAGE_NAME "psl")
set(CPACK_PACKAGE_VENDOR "PixShade Labs")
set(CPACK_PACKAGE_DESCRIPTION_SUMMARY "PixShade Labs / PSL")
set(CPACK_PACKAGE_VERSION "${PROJECT_VERSION}")
set(CPACK_PACKAGE_FILE_NAME "psl-${PROJECT_VERSION}-win64")
set(CPACK_PACKAGE_INSTALL_DIRECTORY "psl-${PROJECT_VERSION}-win64")
set(CPACK_INCLUDE_TOPLEVEL_DIRECTORY ON)
set(CPACK_PACKAGE_DIRECTORY "${CMAKE_BINARY_DIR}")
include(CPack)
