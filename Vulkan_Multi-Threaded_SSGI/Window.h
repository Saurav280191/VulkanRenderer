#pragma once
#include <string>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#endif

#define GLFW_INCLUDE_VULKAN
#include <glfw3.h>

class Window
{
public:
	Window(int _width, int _height, const std::string& _title);
	~Window();
	Window(const Window&) = delete;
	Window& operator=(const Window&) = delete;

	bool Init();
	void PollEvents();
	bool ShouldClose() const;

	GLFWwindow* GetHandle() const 
	{
		return mWindowPtr;
	}

	bool WasResized() const { return mResized; }
	void ResetResizedFlag() { mResized = false; }

	void SetTitle(const std::string& _title);
private:

	int mWidth;
	int mHeight;
	std::string mTitle;
	GLFWwindow* mWindowPtr = nullptr;

	bool mResized = false;
	static void FramebufferResizeCallback(GLFWwindow* _window, int _width, int _height);
};