#include <imgui.h>
#include <backends/imgui_impl_glfw.h>
#include <backends/imgui_impl_opengl2.h>
#include <implot.h>

#include <GLFW/glfw3.h>

#include <cmath>
#include <vector>

int main()
{
    if (!glfwInit())
        return 1;

    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 2);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 0);
    // Create a windowed mode window and its OpenGL context
    GLFWwindow* window = glfwCreateWindow(1000, 400, "ImGui + ImPlot Demo",
                                            nullptr, nullptr);

    if (!window)
    {
        // Window or OpenGL context creation failed
        glfwTerminate();
        return 1;
    }
    // Make the window's context current
    glfwMakeContextCurrent(window);
    // Enable vsync
    glfwSwapInterval(1);
    // Initialize ImGui and ImPlot
    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImPlot::CreateContext();
    // Enable keyboard controls
    ImGuiIO& io = ImGui::GetIO();
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
    // Setup Dear ImGui style
    ImGui::StyleColorsDark();
    ImGui_ImplGlfw_InitForOpenGL(window, true);
    // Setup Platform/Renderer backends
    ImGui_ImplOpenGL2_Init();

    float amplitude = 1.0f;
    float frequency = 1.0f;
    float phase = 0.0f;
    // Default plot color (cyan)
    ImVec4 plotColor = ImVec4(0.2f, 0.8f, 1.0f, 1.0f);

    std::vector<float> x(400);
    std::vector<float> y(400);

    while (!glfwWindowShouldClose(window))
    {
        // Poll and handle events (inputs, window resize, etc.)
        glfwPollEvents();
        // Start the Dear ImGui frame
        ImGui_ImplOpenGL2_NewFrame();
        ImGui_ImplGlfw_NewFrame();
        ImGui::NewFrame();
        // Set the main window to cover the entire viewport
        const ImGuiViewport* viewport = ImGui::GetMainViewport();
        ImGui::SetNextWindowPos(viewport->WorkPos);
        ImGui::SetNextWindowSize(viewport->WorkSize);
        // Set window flags to remove title bar, resize, and move options
        constexpr ImGuiWindowFlags hostWindowFlags =
            ImGuiWindowFlags_NoTitleBar |
            ImGuiWindowFlags_NoCollapse |
            ImGuiWindowFlags_NoResize |
            ImGuiWindowFlags_NoMove |
            ImGuiWindowFlags_NoBringToFrontOnFocus |
            ImGuiWindowFlags_NoNavFocus;
        // Push style variables to remove window rounding and border
        ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0.0f);
        ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
        // Begin the main application window
        ImGui::Begin("Application", nullptr, hostWindowFlags);
        // Pop the style variables after the window is created
        ImGui::PopStyleVar(2);
        // Create a child window for settings on the left side
        ImGui::BeginChild("Settings", ImVec2(260, 0), true);
        // Add sliders for amplitude, frequency, and phase
        ImGui::SliderFloat("Amplitude", &amplitude, 0.1f, 3.0f);
        ImGui::SliderFloat("Frequency", &frequency, 0.1f, 5.0f);
        ImGui::SliderFloat("Phase", &phase, 0.0f, 6.28f);
        // Add a color picker for the plot line color
        ImGui::ColorEdit4("Plot Color", &plotColor.x);
        // Display the current frames per second (FPS)
        ImGui::Text("FPS: %.1f", io.Framerate);
        ImGui::EndChild();
        // Create a child window for the plot on the right side
        ImGui::SameLine();
        ImGui::BeginChild("Plot", ImVec2(0, 0), true);

        for (size_t i = 0; i < x.size(); ++i)
        {
            x[i] = static_cast<float>(i) / 50.0f;
            y[i] = amplitude * std::sin(frequency * x[i] + phase);
        }
        
        // ImFont* plotFont = io.Fonts->AddFontFromFileTTF("/usr/share/fonts/truetype/freefont/FreeSans.ttf", 18.0f);
        ImFont* plotFont = io.Fonts->AddFontFromFileTTF("/usr/share/fonts/truetype/freefont/FreeSerif.ttf", 18.0f);
        // ImFont* plotFont = io.Fonts->AddFontFromFileTTF("/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf", 18.0f);
        ImGui::PushFont(plotFont);
        if (ImPlot::BeginPlot("Sine Wave", ImVec2(-1, -1)))
        {
            ImPlot::SetupAxes("X", "Y");
            ImPlotSpec lineSpec;
            lineSpec.LineColor = plotColor;
            ImPlot::PlotLine("sin(x)", x.data(), y.data(), static_cast<int>(x.size()), lineSpec);
            ImPlot::EndPlot();
        }
        ImGui::PopFont();

        ImGui::EndChild();
        ImGui::End();
        // Render the ImGui frame
        ImGui::Render();

        int displayWidth;
        int displayHeight;
        // Get the framebuffer size to handle high-DPI displays correctly
        glfwGetFramebufferSize(window, &displayWidth, &displayHeight);
        // Set the OpenGL viewport to match the framebuffer size
        glViewport(0, 0, displayWidth, displayHeight);
        // Clear the screen with a dark background color
        glClearColor(0.1f, 0.1f, 0.12f, 1.0f);
        glClear(GL_COLOR_BUFFER_BIT);
        // Render the ImGui draw data using the OpenGL2 backend
        ImGui_ImplOpenGL2_RenderDrawData( ImGui::GetDrawData() );
        // Swap front and back buffers to display the rendered frame
        glfwSwapBuffers( window );
    }

    ImGui_ImplOpenGL2_Shutdown();
    ImGui_ImplGlfw_Shutdown();

    ImPlot::DestroyContext();
    ImGui::DestroyContext();

    glfwDestroyWindow( window );
    glfwTerminate();

    return 0;
}