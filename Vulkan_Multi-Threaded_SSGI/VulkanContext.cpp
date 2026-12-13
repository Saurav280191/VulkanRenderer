#include "VulkanContext.h"
#include <vector>
#include <set>
#include <iostream>
#include <algorithm>

#include <cstring>
#include <vulkan/vk_enum_string_helper.h>
#include <spdlog/spdlog.h>

VulkanContext::~VulkanContext()
{
    if (mDevice != VK_NULL_HANDLE)
    {
        vkDeviceWaitIdle(mDevice);

        if (mRenderPass != VK_NULL_HANDLE)
        {
            vkDestroyRenderPass(mDevice, mRenderPass, nullptr);
        }

        DestroySwapchainResources();

        vkDestroyDevice(mDevice, nullptr);
    }

    if (mInstance != VK_NULL_HANDLE)
    {
        if (mSurface != VK_NULL_HANDLE)
        {
            vkDestroySurfaceKHR(mInstance, mSurface, nullptr);
        }

        if (mDebugMessenger != VK_NULL_HANDLE)
        {
            auto destroyFunc = reinterpret_cast<PFN_vkDestroyDebugUtilsMessengerEXT>(
                vkGetInstanceProcAddr(mInstance, "vkDestroyDebugUtilsMessengerEXT"));
            if (destroyFunc != nullptr)
            {
                destroyFunc(mInstance, mDebugMessenger, nullptr);
            }
        }

        vkDestroyInstance(mInstance, nullptr);
    }
}

bool VulkanContext::Init(Window& _window)
{
    mWindow = &_window;

    if (!CreateInstance())
    {
        return false;
    }

    if (!SetupDebugMessenger())
    {
        return false;
    }

    if (!CreateSurface(_window))
    {
        return false;
    }

    if (!PickPhysicalDevice())
    {
        return false;
    }

    if (!CreateDevice())
    {
        return false;
    }

    if (!CreateSwapchain())
    {
        return false;
    }

    if (!CreateRenderPass())
    {
        return false;
    }

    return true;
}

void VulkanContext::WaitIdle()
{
    if (mDevice != VK_NULL_HANDLE)
    {
        vkDeviceWaitIdle(mDevice);
    }
}

bool VulkanContext::CreateBuffer(VkDeviceSize _size, 
    VkBufferUsageFlags _usage, 
    VkMemoryPropertyFlags _properties, 
    VkBuffer& _buffer, 
    VkDeviceMemory& _bufferMemory)
{
    VkBufferCreateInfo bufferInfo{};
    bufferInfo.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
    bufferInfo.size = _size;
    bufferInfo.usage = _usage;
    bufferInfo.sharingMode = VK_SHARING_MODE_EXCLUSIVE;

    if (vkCreateBuffer(mDevice, &bufferInfo, nullptr, &_buffer) != VK_SUCCESS)
    {
        return false;
    }

    VkMemoryRequirements memRequirements{};
    vkGetBufferMemoryRequirements(mDevice, _buffer, &memRequirements);

    VkMemoryAllocateInfo allocInfo{};
    allocInfo.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
    allocInfo.allocationSize = memRequirements.size;
    allocInfo.memoryTypeIndex = FindMemoryType(memRequirements.memoryTypeBits, _properties);

    if (vkAllocateMemory(mDevice, &allocInfo, nullptr, &_bufferMemory) != VK_SUCCESS)
    {
        return false;
    }

    if (vkBindBufferMemory(mDevice, _buffer, _bufferMemory, 0) != VK_SUCCESS)
    {
        return false;
    }

    return true;
}

bool VulkanContext::SetupDebugMessenger()
{
    if (!mValidationEnabled)
    {
        return true;
    }

    VkDebugUtilsMessengerCreateInfoEXT createInfo{};
    PopulateDebugMessengerCreateInfo(createInfo);

    auto createFunc = reinterpret_cast<PFN_vkCreateDebugUtilsMessengerEXT>(
        vkGetInstanceProcAddr(mInstance, "vkCreateDebugUtilsMessengerEXT"));
    if (createFunc == nullptr)
    {
        spdlog::error("[Vulkan] vkCreateDebugUtilsMessengerEXT not found.");
        return false;
    }

    VkResult result = createFunc(mInstance, &createInfo, nullptr, &mDebugMessenger);
    if (result != VK_SUCCESS)
    {
        spdlog::error("[Vulkan] vkCreateDebugUtilsMessengerEXT failed: {}", string_VkResult(result));
        return false;
    }

    return true;
}

bool VulkanContext::CreateInstance()
{
    mValidationEnabled = kEnableValidation && CheckValidationLayerSupport();
    if (kEnableValidation && !mValidationEnabled)
    {        
        spdlog::warn("[Vulkan] Validation layer not found. Continuing without validation.");
    }

    VkApplicationInfo appInfo{};
    appInfo.sType = VK_STRUCTURE_TYPE_APPLICATION_INFO;
    appInfo.pApplicationName = "Vulkan_Multi-Threaded_SSGI";
    appInfo.applicationVersion = VK_MAKE_VERSION(1, 0, 0);
    appInfo.pEngineName = "Vulkan_Multi-Threaded_SSGI";
    appInfo.engineVersion = VK_MAKE_VERSION(1, 0, 0);
    appInfo.apiVersion = VK_API_VERSION_1_3;
    
    uint32_t glfwExtensionCount = 0;
    const char** glfwExtensions = glfwGetRequiredInstanceExtensions(&glfwExtensionCount);
    std::vector<const char*> extensions(glfwExtensions, glfwExtensions + glfwExtensionCount);
    if (mValidationEnabled)
    {
        extensions.push_back(VK_EXT_DEBUG_UTILS_EXTENSION_NAME);
    }

    VkDebugUtilsMessengerCreateInfoEXT debugCreateInfo{};
    PopulateDebugMessengerCreateInfo(debugCreateInfo);

    VkInstanceCreateInfo instanceInfo{};
    instanceInfo.sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO;
    instanceInfo.pApplicationInfo = &appInfo;
    instanceInfo.enabledExtensionCount = static_cast<uint32_t>(extensions.size());
    instanceInfo.ppEnabledExtensionNames = extensions.data();

    if (mValidationEnabled)
    {
        instanceInfo.enabledLayerCount = 1;
        instanceInfo.ppEnabledLayerNames = &kValidationLayerName;
        instanceInfo.pNext = &debugCreateInfo;
    }

    for (const char* ext : extensions)
    {
        spdlog::info("[Vulkan] Instance extension: {}", ext);
    }

    VkResult result = vkCreateInstance(&instanceInfo, nullptr, &mInstance);
    if (result != VK_SUCCESS)
    {
        spdlog::error("[Vulkan] vkCreateInstance failed: {}", string_VkResult(result));
        return false;
    }

    return true;
}

bool VulkanContext::CreateSurface(Window& _window)
{
    return glfwCreateWindowSurface(mInstance, _window.GetHandle(), nullptr, &mSurface) == VK_SUCCESS;
}

QueueFamilyIndices VulkanContext::FindQueueFamilies(VkPhysicalDevice _device) const
{
    QueueFamilyIndices indices;

    // Fetch queueFamilyCount
    uint32_t queueFamilyCount = 0;
    vkGetPhysicalDeviceQueueFamilyProperties(_device, &queueFamilyCount, nullptr);

    // Fetch all the queueFamilyProperties
    std::vector<VkQueueFamilyProperties> queueFamilyProperties(queueFamilyCount);
    vkGetPhysicalDeviceQueueFamilyProperties(_device, &queueFamilyCount, queueFamilyProperties.data());

    for (uint32_t i = 0; i < queueFamilyCount; ++i)
    {
        bool hasGraphics = (queueFamilyProperties[i].queueFlags & VK_QUEUE_GRAPHICS_BIT) != 0;
        
        VkBool32 presentSupported = VK_FALSE;
        vkGetPhysicalDeviceSurfaceSupportKHR(_device, i, mSurface, &presentSupported);

        spdlog::debug("[Vulkan] Queue family {}: {} queue(s), present: {}, flags: {}",
            i,
            queueFamilyProperties[i].queueCount,
            presentSupported ? "yes" : "no",
            string_VkQueueFlags(queueFamilyProperties[i].queueFlags));

        // Best case: one family does both, so stop searching
        if (hasGraphics && presentSupported)
        {
            indices.graphics = i;
            indices.present = i;
            break;
        }

        // Otherwise remember the first family for each role as a fallback
        if (hasGraphics && !indices.graphics.has_value())
        {
            indices.graphics = i;
        }

        if (presentSupported && !indices.present.has_value())
        {
            indices.present = i;
        }
    }

    return indices;
}

bool VulkanContext::IsDeviceSuitable(VkPhysicalDevice _device) const
{
    QueueFamilyIndices indices = FindQueueFamilies(_device);
    if (!indices.IsComplete())
    {
        return false;
    }

    if (!CheckDeviceExtensionSupport(_device))
    {
        return false;
    }

    uint32_t formatCount = 0;
    vkGetPhysicalDeviceSurfaceFormatsKHR(_device, mSurface, &formatCount, nullptr);

    uint32_t presentModeCount = 0;
    vkGetPhysicalDeviceSurfacePresentModesKHR(_device, mSurface, &presentModeCount, nullptr);

    return formatCount > 0 && presentModeCount > 0;
}

bool VulkanContext::CheckDeviceExtensionSupport(VkPhysicalDevice _device) const
{
    uint32_t extensionCount = 0;
    vkEnumerateDeviceExtensionProperties(_device, nullptr, &extensionCount, nullptr);

    std::vector<VkExtensionProperties> availableExtensions(extensionCount);
    vkEnumerateDeviceExtensionProperties(_device, nullptr, &extensionCount, availableExtensions.data());

    for (const char* required : kDeviceExtensions)
    {
        bool found = false;
        for (const VkExtensionProperties& available : availableExtensions)
        {
            if (std::strcmp(required, available.extensionName) == 0)
            {
                found = true;
                break;
            }
        }

        if (!found)
        {
            spdlog::warn("[Vulkan] Device extension missing: {}", required);
            return false;
        }
    }

    return true;
}

bool VulkanContext::PickPhysicalDevice()
{
    // Fetch GPU devices count
    uint32_t deviceCount = 0;
    vkEnumeratePhysicalDevices(mInstance, &deviceCount, nullptr);
  
    if (deviceCount == 0)
    {
        spdlog::error("[Vulkan] No GPU with Vulkan support found.");
        return false;
    }

    // Fetch GPU devices
    std::vector<VkPhysicalDevice> devices(deviceCount);
    vkEnumeratePhysicalDevices(mInstance, &deviceCount, devices.data());

    VkPhysicalDevice chosenDevice = VK_NULL_HANDLE;

    // Prefer a suitable discrete GPU, otherwise any suitable GPU
    for (VkPhysicalDevice  device : devices)
    {
        VkPhysicalDeviceProperties properties{};
        vkGetPhysicalDeviceProperties(device, &properties);

        bool suitable = IsDeviceSuitable(device);
        spdlog::info("[Vulkan] GPU: {} ({}){}",
            properties.deviceName,
            string_VkPhysicalDeviceType(properties.deviceType),
            suitable ? "" : " - not suitable");

        if (!suitable)
        {
            continue;
        }

        // Prefer a discrete GPU; integrated, virtual or CPU devices are only fallbacks
        if (properties.deviceType == VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU)
        {
            chosenDevice = device;
            break; // Comment out to log every GPU (a later discrete GPU would then be chosen instead)
        }

        if (chosenDevice == VK_NULL_HANDLE)
        {
            chosenDevice = device;
        }
    }

    if (chosenDevice == VK_NULL_HANDLE)
    {
        spdlog::error("[Vulkan] No suitable GPU found.");
        return false;
    }

    mPhysicalDevice = chosenDevice;

    QueueFamilyIndices indices = FindQueueFamilies(mPhysicalDevice);
    mGraphicsQueueFamily = indices.graphics.value();
    mPresentQueueFamily = indices.present.value();

    VkPhysicalDeviceProperties chosenProperties{};
    vkGetPhysicalDeviceProperties(mPhysicalDevice, &chosenProperties);
    spdlog::info("[Vulkan] Selected GPU: {}", chosenProperties.deviceName);

    return true;
}

bool VulkanContext::CreateDevice()
{ 
    // One queue per unique family; graphics and present are often the same family
    std::set<uint32_t> uniqueFamilies = { mGraphicsQueueFamily, mPresentQueueFamily };

    std::vector<VkDeviceQueueCreateInfo> queueCreateInfos;
    float priority = 1.0f;
    
    for (uint32_t family : uniqueFamilies)
    {
        VkDeviceQueueCreateInfo queueInfo{};
        queueInfo.sType = VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO;
        queueInfo.queueFamilyIndex = family;
        queueInfo.queueCount = 1;   // One queue is enough for now. 
                                    // Can be extended to take advantage of parallelism later.
        queueInfo.pQueuePriorities = &priority;
        queueCreateInfos.push_back(queueInfo);
    }

    VkDeviceCreateInfo deviceInfo{};
    deviceInfo.sType = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO;
    deviceInfo.queueCreateInfoCount = static_cast<uint32_t>(queueCreateInfos.size());
    deviceInfo.pQueueCreateInfos = queueCreateInfos.data();
    deviceInfo.enabledExtensionCount = static_cast<uint32_t>(kDeviceExtensions.size());
    deviceInfo.ppEnabledExtensionNames = kDeviceExtensions.data();

    VkResult result = vkCreateDevice(mPhysicalDevice, &deviceInfo, nullptr, &mDevice);
    if (result != VK_SUCCESS)
    {
        spdlog::error("[Vulkan] vkCreateDevice failed: {}", string_VkResult(result));
        return false;
    }

    vkGetDeviceQueue(mDevice, mGraphicsQueueFamily, 0, &mGraphicsQueue);
    vkGetDeviceQueue(mDevice, mPresentQueueFamily, 0, &mPresentQueue);

    return true;
}

bool VulkanContext::CreateSwapchain()
{
    // Fetch the surface's capabilities: image count limits, current size, transform
    VkSurfaceCapabilitiesKHR capabilities{};
    vkGetPhysicalDeviceSurfaceCapabilitiesKHR(mPhysicalDevice, mSurface, &capabilities);

    // Fetch surface format count
    uint32_t formatCount = 0;
    vkGetPhysicalDeviceSurfaceFormatsKHR(mPhysicalDevice, mSurface, &formatCount, nullptr);
    // Fetch all the surface formats
    std::vector<VkSurfaceFormatKHR> formats(formatCount);
    vkGetPhysicalDeviceSurfaceFormatsKHR(mPhysicalDevice, mSurface, &formatCount, formats.data());
    
    // Prefer 8-bit BGRA with sRGB encoding (SDR) so colors are gamma-correct on screen
    VkSurfaceFormatKHR surfaceFormat = formats[0];
    for (const auto& format : formats)
    {
        if (format.format == VK_FORMAT_B8G8R8A8_SRGB 
            && format.colorSpace == VK_COLOR_SPACE_SRGB_NONLINEAR_KHR)
        {
            surfaceFormat = format;
            break;
        }
    }

    // Fetch present mode count
    uint32_t presentModeCount = 0;
    vkGetPhysicalDeviceSurfacePresentModesKHR(mPhysicalDevice, mSurface, &presentModeCount, nullptr);
    // Fetch all the present modes
    std::vector<VkPresentModeKHR> presentModes(presentModeCount);
    vkGetPhysicalDeviceSurfacePresentModesKHR(mPhysicalDevice, mSurface, &presentModeCount, presentModes.data());

    // FIFO (classic vsync) is always available, so use it as the fallback
    VkPresentModeKHR presentMode = VK_PRESENT_MODE_FIFO_KHR;
    // Prefer MAILBOX if available: no tearing, low latency
    // If a newer frame finishes before the next refresh, 
    // it replaces the waiting one (the older frame is never shown)
    for (const auto& mode : presentModes)
    {
        if (mode == VK_PRESENT_MODE_MAILBOX_KHR)
        {
            presentMode = mode;
            break;
        }
    }

    // UINT32_MAX means the window lets us choose the size (TODO: use the real framebuffer size)
    VkExtent2D extent = capabilities.currentExtent;
    if (capabilities.currentExtent.width == UINT32_MAX)
    {
        int width = 0;
        int height = 0;
        glfwGetFramebufferSize(mWindow->GetHandle(), &width, &height);

        extent.width = std::clamp(static_cast<uint32_t>(width),
            capabilities.minImageExtent.width, capabilities.maxImageExtent.width);
        extent.height = std::clamp(static_cast<uint32_t>(height),
            capabilities.minImageExtent.height, capabilities.maxImageExtent.height);
    }

    // One more than the minimum so we don't wait on the driver; 0 max means no limit
    uint32_t imageCount = capabilities.minImageCount + 1;
    if (capabilities.maxImageCount > 0 && imageCount > capabilities.maxImageCount)
    {
        imageCount = capabilities.maxImageCount;
    }

    VkSwapchainCreateInfoKHR createInfo{};
    createInfo.sType = VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR;
    createInfo.surface = mSurface;
    createInfo.minImageCount = imageCount;
    createInfo.imageFormat = surfaceFormat.format;
    createInfo.imageColorSpace = surfaceFormat.colorSpace;
    createInfo.imageExtent = extent;
    createInfo.imageArrayLayers = 1;
    createInfo.imageUsage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT;
    createInfo.preTransform = capabilities.currentTransform;
    createInfo.compositeAlpha = VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR;
    createInfo.presentMode = presentMode;
    createInfo.clipped = VK_TRUE;
    createInfo.oldSwapchain = VK_NULL_HANDLE;

    // Exclusive is faster; concurrent is only needed when two queue families use the images
    uint32_t queueFamilyIndices[] = { mGraphicsQueueFamily, mPresentQueueFamily };
    if (mGraphicsQueueFamily != mPresentQueueFamily)
    {
        createInfo.imageSharingMode = VK_SHARING_MODE_CONCURRENT;
        createInfo.queueFamilyIndexCount = 2;
        createInfo.pQueueFamilyIndices = queueFamilyIndices;
    }
    else
    {
        createInfo.imageSharingMode = VK_SHARING_MODE_EXCLUSIVE;
    }

    VkResult result = vkCreateSwapchainKHR(mDevice, &createInfo, nullptr, &mSwapChain);
    if (result != VK_SUCCESS)
    {
        spdlog::error("[Vulkan] vkCreateSwapchainKHR failed: {}", string_VkResult(result));
        return false;
    }

    // The driver may create more images than requested, so read the real count back
    vkGetSwapchainImagesKHR(mDevice, mSwapChain, &imageCount, nullptr);
    mSwapchainImages.resize(imageCount);
    vkGetSwapchainImagesKHR(mDevice, mSwapChain, &imageCount, mSwapchainImages.data());

    mSwapchainFormat = surfaceFormat.format;
    mSwapchainExtent = extent;

    mSwapchainImageViews.resize(mSwapchainImages.size());

    // One view per image: how shaders and attachments see it. 
    // The swapchain owns the images, we own the views
    for (size_t i = 0; i < mSwapchainImages.size(); ++i)
    {
        VkImageViewCreateInfo viewInfo{};
        viewInfo.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
        viewInfo.image = mSwapchainImages[i];
        viewInfo.viewType = VK_IMAGE_VIEW_TYPE_2D;
        viewInfo.format = mSwapchainFormat;
        viewInfo.components.r = VK_COMPONENT_SWIZZLE_IDENTITY;
        viewInfo.components.g = VK_COMPONENT_SWIZZLE_IDENTITY;
        viewInfo.components.b = VK_COMPONENT_SWIZZLE_IDENTITY;
        viewInfo.components.a = VK_COMPONENT_SWIZZLE_IDENTITY;
        viewInfo.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
        viewInfo.subresourceRange.baseMipLevel = 0;
        viewInfo.subresourceRange.levelCount = 1;
        viewInfo.subresourceRange.baseArrayLayer = 0;
        viewInfo.subresourceRange.layerCount = 1;

        if (vkCreateImageView(mDevice, &viewInfo, nullptr, &mSwapchainImageViews[i]) != VK_SUCCESS)
        {
            return false;
        }
    }

    return true;
}

bool VulkanContext::CreateRenderPass()
{
    VkAttachmentDescription colorAttachment{};
    colorAttachment.format = mSwapchainFormat;
    colorAttachment.samples = VK_SAMPLE_COUNT_1_BIT;
    colorAttachment.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
    colorAttachment.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
    colorAttachment.stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
    colorAttachment.stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
    colorAttachment.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    colorAttachment.finalLayout = VK_IMAGE_LAYOUT_PRESENT_SRC_KHR;

    VkAttachmentReference colorAttachmentRef{};
    colorAttachmentRef.attachment = 0;
    colorAttachmentRef.layout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;

    VkSubpassDescription subpass{};
    subpass.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
    subpass.colorAttachmentCount = 1;
    subpass.pColorAttachments = &colorAttachmentRef;

    VkSubpassDependency dependency{};
    dependency.srcSubpass = VK_SUBPASS_EXTERNAL;
    dependency.dstSubpass = 0;
    dependency.srcStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
    dependency.srcAccessMask = 0;
    dependency.dstStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
    dependency.dstAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;

    VkRenderPassCreateInfo renderPassInfo{};
    renderPassInfo.sType = VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO;
    renderPassInfo.attachmentCount = 1;
    renderPassInfo.pAttachments = &colorAttachment;
    renderPassInfo.subpassCount = 1;
    renderPassInfo.pSubpasses = &subpass;
    renderPassInfo.dependencyCount = 1;
    renderPassInfo.pDependencies = &dependency;

    return vkCreateRenderPass(mDevice, &renderPassInfo, nullptr, &mRenderPass) == VK_SUCCESS;
}

uint32_t VulkanContext::FindMemoryType(uint32_t _typeFilter, VkMemoryPropertyFlags _properties)
{
    VkPhysicalDeviceMemoryProperties memProperties{};
    vkGetPhysicalDeviceMemoryProperties(mPhysicalDevice, &memProperties);

    for (uint32_t i = 0; i < memProperties.memoryTypeCount; ++i)
    {
        if ((_typeFilter & (1u << i)) &&
            (memProperties.memoryTypes[i].propertyFlags & _properties) == _properties)
        {
            return i;
        }
    }

    throw std::runtime_error("Failed to find suitable memory type!");
}

void VulkanContext::DestroySwapchainResources()
{
    for (VkImageView view : mSwapchainImageViews)
    {
        if (view != VK_NULL_HANDLE)
        {
            vkDestroyImageView(mDevice, view, nullptr);
        }
    }

    mSwapchainImageViews.clear();
    mSwapchainImages.clear();

    if (mSwapChain != VK_NULL_HANDLE)
    {
        vkDestroySwapchainKHR(mDevice, mSwapChain, nullptr);
        mSwapChain = VK_NULL_HANDLE;
    }
}

bool VulkanContext::RecreateSwapchain()
{
    int width = 0;
    int height = 0;
    
    glfwGetFramebufferSize(mWindow->GetHandle(), &width, &height);
    
    while (width == 0 || height == 0)
    {
        if (mWindow->ShouldClose())
        {
            return false;
        }
    
        glfwWaitEvents();
        glfwGetFramebufferSize(mWindow->GetHandle(), &width, &height);
    }

    WaitIdle();
    DestroySwapchainResources();
    
    return CreateSwapchain();
}

#pragma region Validation Layer Functions and Variables

bool VulkanContext::CheckValidationLayerSupport() const
{
    uint32_t layerCount = 0;
    vkEnumerateInstanceLayerProperties(&layerCount, nullptr);
    std::vector<VkLayerProperties> layers(layerCount);
    vkEnumerateInstanceLayerProperties(&layerCount, layers.data());

    for (const auto& layer : layers)
    {
        if (std::strcmp(layer.layerName, kValidationLayerName) == 0)
        {
            return true;
        }
    }

    return false;
}

void VulkanContext::PopulateDebugMessengerCreateInfo(VkDebugUtilsMessengerCreateInfoEXT& _createInfo)
{
    _createInfo = {};
    _createInfo.sType = VK_STRUCTURE_TYPE_DEBUG_UTILS_MESSENGER_CREATE_INFO_EXT;
    
    _createInfo.messageSeverity =
        VK_DEBUG_UTILS_MESSAGE_SEVERITY_VERBOSE_BIT_EXT |
        VK_DEBUG_UTILS_MESSAGE_SEVERITY_INFO_BIT_EXT |
        VK_DEBUG_UTILS_MESSAGE_SEVERITY_WARNING_BIT_EXT |
        VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT;
    
    _createInfo.messageType =
        VK_DEBUG_UTILS_MESSAGE_TYPE_GENERAL_BIT_EXT |
        VK_DEBUG_UTILS_MESSAGE_TYPE_VALIDATION_BIT_EXT |
        VK_DEBUG_UTILS_MESSAGE_TYPE_PERFORMANCE_BIT_EXT;
    
    _createInfo.pfnUserCallback = DebugCallback;
}

VKAPI_ATTR VkBool32 VKAPI_CALL VulkanContext::DebugCallback(
    VkDebugUtilsMessageSeverityFlagBitsEXT _severity,
    VkDebugUtilsMessageTypeFlagsEXT _type,
    const VkDebugUtilsMessengerCallbackDataEXT* _pCallbackData,
    void* _pUserData)
{
    switch (_severity)
    {
        case VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT:
        {
            spdlog::error("[Vulkan] {}", _pCallbackData->pMessage);
            break;
        }
        case VK_DEBUG_UTILS_MESSAGE_SEVERITY_WARNING_BIT_EXT:
        {
            spdlog::warn("[Vulkan] {}", _pCallbackData->pMessage);
            break;
        }
        case VK_DEBUG_UTILS_MESSAGE_SEVERITY_INFO_BIT_EXT:
        {
            spdlog::debug("[Vulkan] {}", _pCallbackData->pMessage);
            break;
        }
        default:
        {
            spdlog::trace("[Vulkan] {}", _pCallbackData->pMessage);
            break;
        }
    }

    return VK_FALSE;
}

#pragma endregion