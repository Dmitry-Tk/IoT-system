cmake_minimum_required(VERSION 3.14)
project(demo_ImGui_ImPlot3d)

set(CMAKE_CXX_STANDARD 17)

include(FetchContent)
FetchContent_Declare(imgui_docking
    GIT_REPOSITORY https://github.com/ocornut/imgui.git
    GIT_TAG docking
    GIT_SHALLOW TRUE
)
FetchContent_GetProperties(imgui_docking)
if(NOT imgui_docking_POPULATED)
    FetchContent_Populate(imgui_docking)
endif()

# Ищем установленные в системе OpenGL и GLFW
find_package(OpenGL REQUIRED)
find_package(glfw3 REQUIRED)

# Получаем чистый абсолютный путь к внешним библиотекам на уровень выше
get_filename_component(EXTERNAL_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../external" ABSOLUTE)
# Указываем пути к файлам ImGui и ImPlot
set(IMPLOT_DIR ${EXTERNAL_DIR}/implot)
set(IMPLOT3D_DIR ${EXTERNAL_DIR}/implot3d)
set(IMGUI_DIR ${imgui_docking_SOURCE_DIR})

# Собираем исходники библиотек
set(IMGUI_SOURCES
    ${IMGUI_DIR}/imgui.cpp
    ${IMGUI_DIR}/imgui_draw.cpp
    ${IMGUI_DIR}/imgui_tables.cpp
    ${IMGUI_DIR}/imgui_widgets.cpp
    # Бэкенды для GLFW и OpenGL3:
    ${IMGUI_DIR}/backends/imgui_impl_glfw.cpp
    ${IMGUI_DIR}/backends/imgui_impl_opengl3.cpp
)

set(IMPLOT3D_SOURCES
    ${IMPLOT3D_DIR}/implot3d.cpp
    ${IMPLOT3D_DIR}/implot3d_items.cpp)

# Создаем исполняемый файл
add_executable(${PROJECT_NAME} main.cpp ${IMGUI_SOURCES} ${IMPLOT3D_SOURCES})

# Подключаем заголовочные файлы
target_include_directories(${PROJECT_NAME} PRIVATE 
    ${IMGUI_DIR} 
    ${IMGUI_DIR}/backends 
    ${IMPLOT3D_DIR}
)

# Линкуем библиотеки
target_link_libraries(${PROJECT_NAME} PRIVATE OpenGL::GL glfw dl)

