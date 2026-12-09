#include <GLFW/glfw3.h>
#include "imgui.h"
#include "imgui_impl_glfw.h"
#include "imgui_impl_opengl3.h"
#include "implot.h"
#include "implot3d.h"

int main() {
    // 1. Инициализация окна GLFW
    glfwInit();
    GLFWwindow* window = glfwCreateWindow(1280, 720, "ImGui + ImPlot + ImPlot3D", nullptr, nullptr);
    glfwMakeContextCurrent(window);

    // 2. Инициализация контекстов ImGui, ImPlot и ImPlot3D
    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImPlot::CreateContext();
    ImPlot3D::CreateContext();

    // Подключение бэкендов (ввод + рендеринг OpenGL 3)
    ImGui_ImplGlfw_InitForOpenGL(window, true);
    ImGui_ImplOpenGL3_Init("#version 330");

    // 3. Главный цикл приложения
    while (!glfwWindowShouldClose(window)) {
        glfwPollEvents();

        // Старт нового кадра
        ImGui_ImplOpenGL3_NewFrame();
        ImGui_ImplGlfw_NewFrame();
        ImGui::NewFrame();

        // ==========================================
        // ЗДЕСЬ ПИШЕТСЯ КОД ВАШИХ ОКНА, ВИДЖЕТОВ И ГРАФИКОВ
        // ==========================================

        // Отрисовка кадра на экран
        ImGui::Render();
        int display_w, display_h;
        glfwGetFramebufferSize(window, &display_w, &display_h);
        glViewport(0, 0, display_w, display_h);
        glClearColor(0.1f, 0.1f, 0.1f, 1.0f);
        glClear(GL_COLOR_BUFFER_BIT);
        ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());

        glfwSwapBuffers(window);
    }

    // 4. Очистка ресурсов
    ImGui_ImplOpenGL3_Shutdown();
    ImGui_ImplGlfw_Shutdown();
    ImPlot3D::DestroyContext();
    ImPlot::DestroyContext();
    ImGui::DestroyContext();
    glfwDestroyWindow(window);
    glfwTerminate();
    return 0;
}
