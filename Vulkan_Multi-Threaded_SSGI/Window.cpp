#include "Window.h"
#include <spdlog/spdlog.h>

Window::Window(int _width, int _height, const std::string& _title) :
	mWidth(_width),
	mHeight(_height),
	mTitle(_title)
{

}

Window::~Window()
{
	if (mWindowPtr != nullptr)
	{
		glfwDestroyWindow(mWindowPtr);
	}
	glfwTerminate();
}

bool Window::Init()
{
	if (!glfwInit())
	{
		spdlog::error("glfwInit failed.");
		return false;
	}

	glfwWindowHint(GLFW_CLIENT_API, GLFW_NO_API);
	mWindowPtr = glfwCreateWindow(mWidth, mHeight, mTitle.c_str(), nullptr, nullptr);
	if (mWindowPtr == nullptr)
	{
		spdlog::error("glfwCreateWindow failed.");
		return false;
	}

	glfwSetWindowUserPointer(mWindowPtr, this);
	glfwSetFramebufferSizeCallback(mWindowPtr, FramebufferResizeCallback);

	return (mWindowPtr != nullptr);
}

void Window::PollEvents()
{
	glfwPollEvents();
}

bool Window::ShouldClose() const
{
	return glfwWindowShouldClose(mWindowPtr);
}

void Window::FramebufferResizeCallback(GLFWwindow* _window, int _width, int _height)
{
	Window* self = static_cast<Window*>(glfwGetWindowUserPointer(_window));
	self->mResized = true;
}

void Window::SetTitle(const std::string& _title)
{
	glfwSetWindowTitle(mWindowPtr, _title.c_str());
}
