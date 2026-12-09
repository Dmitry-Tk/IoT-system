cmake_minimum_required(VERSION 3.14)
project(project_name)

set(CMAKE_CXX_STANDARD 17)

# Ищем установленные в системе OpenGL и GLFW
find_package(OpenGL REQUIRED)
find_package(glfw3 REQUIRED)

# Получаем чистый абсолютный путь к внешним библиотекам на уровень выше
get_filename_component(EXTERNAL_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../external" ABSOLUTE)
# Указываем пути к файлам ImGui и ImPlot
set(IMGUI_DIR ${EXTERNAL_DIR}/imgui)
set(IMPLOT_DIR ${EXTERNAL_DIR}/implot)
set(IMPLOT3D_DIR ${EXTERNAL_DIR}/implot3d)

# Собираем исходники библиотек
set(IMGUI_SOURCES
    ${IMGUI_DIR}/imgui.cpp
    ${IMGUI_DIR}/imgui_draw.cpp
    ${IMGUI_DIR}/imgui_tables.cpp
    ${IMGUI_DIR}/imgui_widgets.cpp
    ${IMGUI_DIR}/imgui_demo.cpp
    # Бэкенды для GLFW и OpenGL3:
    ${IMGUI_DIR}/backends/imgui_impl_glfw.cpp
    ${IMGUI_DIR}/backends/imgui_impl_opengl3.cpp
)

set(IMPLOT_SOURCES
    ${IMPLOT_DIR}/implot.cpp
    ${IMPLOT_DIR}/implot_items.cpp
    ${IMPLOT_DIR}/implot_demo.cpp
)

set(IMPLOT3D_SOURCES
    ${IMPLOT3D_DIR}/implot3d.cpp
    ${IMPLOT3D_DIR}/implot3d_items.cpp
    ${IMPLOT3D_DIR}/implot3d_meshes.cpp
    ${IMPLOT3D_DIR}/implot3d_demo.cpp
)

# Создаем исполняемый файл
add_executable(${PROJECT_NAME} main.cpp ${IMGUI_SOURCES} ${IMPLOT_SOURCES} ${IMPLOT3D_SOURCES})

# Подключаем заголовочные файлы
target_include_directories(${PROJECT_NAME} PRIVATE 
    ${IMGUI_DIR} 
    ${IMGUI_DIR}/backends 
    ${IMPLOT_DIR}
    ${IMPLOT3D_DIR}
)

# Линкуем библиотеки
target_link_libraries(${PROJECT_NAME} PRIVATE OpenGL::GL glfw dl)

