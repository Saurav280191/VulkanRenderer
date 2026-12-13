#pragma once
#include <vector>
#include <vulkan/vulkan.h>
#include "Window.h"
#include <optional>

struct QueueFamilyIndices
{
	std::optional<uint32_t> graphics;
	std::optional<uint32_t> present;
	// Later: compute and transfer, for async compute and background uploads

	bool IsComplete() const
	{
		return graphics.has_value() && present.has_value();
	}
};

class VulkanContext
{
public:
	VulkanContext() = default;
	// Destroys all Vulkan objects in reverse order of creation
	~VulkanContext();
	VulkanContext(const VulkanContext&) = delete;
	VulkanContext& operator=(const VulkanContext&) = delete;

	// Creates everything from instance to render pass
	bool Init(Window& _window);
	// Blocks the CPU until the GPU has finished all work
	void WaitIdle();
	
	// Creates a buffer and allocates + binds memory of the requested type
	bool CreateBuffer(VkDeviceSize _size, 
		VkBufferUsageFlags _usage,
		VkMemoryPropertyFlags _properties, 
		VkBuffer& _buffer, 
		VkDeviceMemory& _bufferMemory);

	bool RecreateSwapchain();

#pragma region Getters
	VkDevice GetDevice() const { return mDevice; }
	VkQueue GetGraphicsQueue() const { return mGraphicsQueue; }
	VkQueue GetPresentQueue() const { return mPresentQueue; }
	VkSurfaceKHR GetSurface() const { return mSurface; }
	VkSwapchainKHR GetSwapchain() const { return mSwapChain; }
	VkRenderPass GetRenderPass() const { return mRenderPass; }
	VkPhysicalDevice GetPhysicalDevice() const { return mPhysicalDevice; }
	VkExtent2D GetSwapchainExtent() const { return mSwapchainExtent; }
	VkFormat GetSwapchainFormat() const { return mSwapchainFormat; }
	const std::vector<VkImage>& GetSwapchainImages() const { return mSwapchainImages; }
	const std::vector<VkImageView>& GetSwapchainImageViews() const { return mSwapchainImageViews; }
	uint32_t GetGraphicsQueueFamily() const { return mGraphicsQueueFamily; }
	uint32_t GetPresentQueueFamily() const { return mPresentQueueFamily; }

	Window& GetWindow() { return *mWindow; }
#pragma endregion

private:
	// Opens the app's connection to vulkan
	bool CreateInstance();
	
	// Created the messenger that sends validation messages to our callback
	bool SetupDebugMessenger();

	// Creates the surface that connects Vulkan to the GLFW window
	bool CreateSurface(Window& _window);

	// Picks graphics and present families for a GPU, preferring one family for both
	QueueFamilyIndices FindQueueFamilies(VkPhysicalDevice _device) const;

	// Returns true if the GPU has the queue families, extensions and swapchain support we need
	bool IsDeviceSuitable(VkPhysicalDevice _device) const;

	// Returns true if the GPU supports every extension in kDeviceExtensions
	bool CheckDeviceExtensionSupport(VkPhysicalDevice _device) const;

	// Chooses the GPU that supports graphics and presenting to the surface
	bool PickPhysicalDevice();

	// Creates the logical device and gets the graphics and present queues
	// The logical device is our app's configured connection to the GPU
	bool CreateDevice();
	
	// Creates the swapchain images and one image view per image
	bool CreateSwapchain();
	
	// Describes the color attachment and how it is loaded, stored and transitioned
	bool CreateRenderPass();
	
	// Helper function to find a memory type index that matches the filter and required properties
	uint32_t FindMemoryType(uint32_t _typeFilter, VkMemoryPropertyFlags _properties);
	
	void DestroySwapchainResources();

#pragma region Validation Layer Functions and Variables
	
	// Returns true if VK_LAYER_KHRONOS_validation is installed
	bool CheckValidationLayerSupport() const;
	
	// Fills the messenger settings (severities, types, callback); used for instance pNext and the real messenger
	static void PopulateDebugMessengerCreateInfo(VkDebugUtilsMessengerCreateInfoEXT& _createInfo);
	
	// Called by the validation layer for each message; forwards it to spdlog
	static VKAPI_ATTR VkBool32 VKAPI_CALL DebugCallback(
		VkDebugUtilsMessageSeverityFlagBitsEXT _severity,
		VkDebugUtilsMessageTypeFlagsEXT _type,
		const VkDebugUtilsMessengerCallbackDataEXT* _pCallbackData,
		void* _pUserData);

#ifdef NDEBUG
	static constexpr bool kEnableValidation = false;
#else
	static constexpr bool kEnableValidation = true;
#endif
	static constexpr const char* kValidationLayerName = "VK_LAYER_KHRONOS_validation";

	bool mValidationEnabled = false;
	VkDebugUtilsMessengerEXT mDebugMessenger = VK_NULL_HANDLE;
#pragma endregion
	
	inline static const std::vector<const char*> kDeviceExtensions = { 
		VK_KHR_SWAPCHAIN_EXTENSION_NAME };

	VkInstance mInstance = VK_NULL_HANDLE;
	VkPhysicalDevice mPhysicalDevice = VK_NULL_HANDLE;
	VkDevice mDevice = VK_NULL_HANDLE;
	VkQueue mGraphicsQueue = VK_NULL_HANDLE;
	VkQueue mPresentQueue = VK_NULL_HANDLE;
	VkSurfaceKHR mSurface = VK_NULL_HANDLE;
	VkSwapchainKHR mSwapChain = VK_NULL_HANDLE;
	VkRenderPass mRenderPass = VK_NULL_HANDLE;
	VkExtent2D mSwapchainExtent{};
	VkFormat mSwapchainFormat = VK_FORMAT_UNDEFINED;
	std::vector<VkImage> mSwapchainImages;
	std::vector<VkImageView> mSwapchainImageViews;
	uint32_t mGraphicsQueueFamily = 0;
	uint32_t mPresentQueueFamily = 0;

	Window* mWindow = nullptr;
};

