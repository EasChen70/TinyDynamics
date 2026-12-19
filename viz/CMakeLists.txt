# td_viz: raylib + Dear ImGui/ImPlot visualizer. Only configured when the root
# is configured with -DTD_BUILD_VIZ=ON; the first configure downloads the deps.
#
#   cmake -S . -B build-viz -DTD_BUILD_VIZ=ON -DTD_BUILD_TESTS=OFF
#   cmake --build build-viz --config Debug --target td_viz

include(FetchContent)

# Pins (tag -> commit at time of pinning, so the build can be reproduced).
#   raylib  6.2      0256645
#   imgui   v1.92.7  dac0719
#   implot  v1.1     819f200
#   rlImGui main     5c17e70e98ae9f50ca94bdcad0e3b3536b46a203
FetchContent_Declare(raylib
    GIT_REPOSITORY https://github.com/raysan5/raylib.git
    GIT_TAG        6.2
    GIT_SHALLOW    TRUE
)
FetchContent_Declare(imgui
    GIT_REPOSITORY https://github.com/ocornut/imgui.git
    GIT_TAG        v1.92.7
    GIT_SHALLOW    TRUE
    SOURCE_SUBDIR  no-cmake-here   # download only: imgui has no CMake build
)
FetchContent_Declare(implot
    GIT_REPOSITORY https://github.com/epezent/implot.git
    GIT_TAG        v1.1
    GIT_SHALLOW    TRUE
    SOURCE_SUBDIR  no-cmake-here
)
FetchContent_Declare(rlimgui
    GIT_REPOSITORY https://github.com/raylib-extras/rlImGui.git
    GIT_TAG        5c17e70e98ae9f50ca94bdcad0e3b3536b46a203
    SOURCE_SUBDIR  no-cmake-here
)

set(BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
FetchContent_MakeAvailable(raylib imgui implot rlimgui)

# One static lib for imgui + implot + the rlImGui backend. Demo files are left
# out on purpose (faster builds).
add_library(td_imgui STATIC
    ${imgui_SOURCE_DIR}/imgui.cpp
    ${imgui_SOURCE_DIR}/imgui_draw.cpp
    ${imgui_SOURCE_DIR}/imgui_tables.cpp
    ${imgui_SOURCE_DIR}/imgui_widgets.cpp
    ${implot_SOURCE_DIR}/implot.cpp
    ${implot_SOURCE_DIR}/implot_items.cpp
    ${rlimgui_SOURCE_DIR}/rlImGui.cpp
)
target_include_directories(td_imgui SYSTEM PUBLIC
    ${imgui_SOURCE_DIR}
    ${implot_SOURCE_DIR}
    ${rlimgui_SOURCE_DIR}
)
target_link_libraries(td_imgui PUBLIC raylib)
# Third-party code: never let its warnings fail the build.
set_target_properties(td_imgui PROPERTIES COMPILE_WARNING_AS_ERROR OFF)

add_executable(td_viz
    main.cpp
    playground/PlaygroundScene.cpp
)
target_include_directories(td_viz PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(td_viz PRIVATE tinydynamics raylib td_imgui)
if(MSVC)
    target_compile_options(td_viz PRIVATE /W4 /utf-8)
    target_compile_options(td_imgui PRIVATE /utf-8)
endif()
