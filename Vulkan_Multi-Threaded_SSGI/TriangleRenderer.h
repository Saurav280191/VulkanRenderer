#pragma once
#include <filesystem>
#include <vector>
#include <glm/glm.hpp>
#include "VulkanContext.h"
#include "Helper.h"
#include <array>

struct Vertex
{
    float pos[2];
    // TODO: Add color later
    // float color[3];
};

class TriangleRenderer
{
public:
    // Creates the pipeline, framebuffers, commands, vertex buffer and sync objects
    explicit TriangleRenderer(VulkanContext& _context);
    // Waits for the GPU, then destroys everything this renderer created
    ~TriangleRenderer();

    // Creates all renderer resources; returns false if any step fails
    bool Initialize();
    // Checks for shader changes and hot reloads the pipeline if needed
    void Update();
    // Acquires an image, records and submits the draw, then presents it
    void DrawFrame();

private:
    static constexpr uint32_t kMaxFramesInFlight = 2;

    struct FrameData
    {
        VkCommandBuffer commandBuffer = VK_NULL_HANDLE;
        VkFence inFlightFence = VK_NULL_HANDLE;
        VkSemaphore imageAvailable = VK_NULL_HANDLE;
    };

    // Loads the SPIR-V shaders and builds the pipeline layout and graphics pipeline
    bool CreateGraphicsPipeline();
    // Creates one framebuffer per swapchain image view
    bool CreateFramebuffers();
    // Creates the command pool of the graphics queue family
    bool CreateCommandPool();
    // Uploads the vertices to a device-local buffer through a staging buffer
    bool CreateVertexBuffer();
    // Allocates the command buffer used to record each frame
    bool CreateCommandBuffers();
    // Creates the per-frame fences and imageAvailable semaphores, plus the renderFinished semaphores
    bool CreateSyncObjects();

    // Creates one renderFinished semaphore per swapchain image
    bool CreateRenderFinishedSemaphores();
    // Destroys the renderFinished semaphores and clears the list
    void DestroyRenderFinishedSemaphores();

    // Records the draw commands for one frame into the given command buffer
    bool RecordCommandBuffer(VkCommandBuffer _commandBuffer, uint32_t _imageIndex);

    // Compiles the GLSL shaders to SPIR-V with glslangValidator
    bool CompileShaders();
    // Returns true if the vertex or fragment GLSL file changed since the last reload
    bool CheckShaderTimestamps();
    // Destroys the old pipeline and shader modules, then builds new ones from the new SPIR-V
    void ReloadShadersAndPipeline();

    void DestroyFramebuffers();
    void RecreateSwapchain();

    std::array<FrameData, kMaxFramesInFlight> mFrames{};
    std::vector<VkSemaphore> mRenderFinished;
    uint32_t mCurrentFrame = 0;

    VulkanContext&                  mContext;
    VkPipelineLayout                mPipelineLayout = VK_NULL_HANDLE;
    VkPipeline                      mPipeline = VK_NULL_HANDLE;
    VkCommandPool                   mCommandPool = VK_NULL_HANDLE;
    std::vector<VkFramebuffer>      mFramebuffers;
    VkBuffer                        mVertexBuffer = VK_NULL_HANDLE;
    VkDeviceMemory                  mVertexBufferMemory = VK_NULL_HANDLE;

    std::vector<Vertex> mVertices = {};

    // Variables for hot reload
    VkShaderModule vertModule = VK_NULL_HANDLE;
    VkShaderModule fragModule = VK_NULL_HANDLE;
    
    std::filesystem::path mVertShaderGlslPath;
    std::filesystem::path mFragShaderGlslPath;
    std::filesystem::path mVertShaderSpvPath;
    std::filesystem::path mFragShaderSpvPath;

    std::filesystem::file_time_type mLastVertTimestamp;
    std::filesystem::file_time_type mLastFragTimestamp;
};
