#include "Window.h"
#include "VulkanContext.h"
#include "Renderer.h"

#include <spdlog/spdlog.h>
#include <spdlog/sinks/stdout_color_sinks.h>
#include <spdlog/sinks/basic_file_sink.h>

#include <filesystem>
#include <chrono>
#include <format>

void InitLogging()
{
	auto consoleSink = std::make_shared<spdlog::sinks::stdout_color_sink_mt>();
	auto fileSink = std::make_shared<spdlog::sinks::basic_file_sink_mt>("log.txt", true);

	auto logger = std::make_shared<spdlog::logger>(
		"main", spdlog::sinks_init_list{ consoleSink, fileSink });
	logger->set_level(spdlog::level::info);
	logger->flush_on(spdlog::level::warn);

	spdlog::set_default_logger(logger);
	spdlog::flush_every(std::chrono::seconds(1));
}

int Run()
{
	Window window(1280, 720, "Vulkan Renderer | 0 FPS | 0 ms");
	if (!window.Init())
	{
		spdlog::error("Window init failed.");
		return -1;
	}

	VulkanContext vulkanContext;
	if (!vulkanContext.Init(window))
	{
		spdlog::error("Vulkan context init failed.");
		return -1;
	}

	Renderer renderer(vulkanContext);
	if (!renderer.Initialize())
	{
		spdlog::error("[Renderer] Initilization failed");
		return 0;
	}

	if (!renderer.SetMesh(CreateCubeMeshData()))
	{
		spdlog::error("[Renderer] Failed to upload cube mesh");
		return 1;
	}
	
	double lastTime = glfwGetTime();
	uint32_t frameCount = 0;

	while (!window.ShouldClose())
	{
		window.PollEvents();
		renderer.Update();
		renderer.DrawFrame();

		++frameCount;
		double now = glfwGetTime();
		double elapsed = now - lastTime;
		if (elapsed >= 0.5)
		{
			double fps = frameCount / elapsed;
			double ms = (elapsed * 1000.0f) / frameCount;
			window.SetTitle(std::format("Vulkan Renderer | {:.0f} FPS | {:.2f} ms", fps, ms));
			frameCount = 0;
			lastTime = now;
		}
	}

	vulkanContext.WaitIdle();
	return 0;
}

int main()
{
	InitLogging();
	spdlog::info("Log file: {}", std::filesystem::absolute("log.txt").string());

	int result = Run();

	spdlog::shutdown();
	return result;
}