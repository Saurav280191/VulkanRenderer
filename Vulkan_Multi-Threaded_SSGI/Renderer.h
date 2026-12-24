#pragma once
#include <filesystem>
#include <vector>
#include <glm/glm.hpp>
#include "VulkanContext.h"
#include "Helper.h"
#include <array>
#include "Geometry.h"
#include <glm/gtc/matrix_transform.hpp>
#include <chrono>

struct Mesh
{
    VkBuffer vertexBuffer = VK_NULL_HANDLE;
    VkDeviceMemory vertexMemory = VK_NULL_HANDLE;
    VkBuffer indexBuffer = VK_NULL_HANDLE;
    VkDeviceMemory indexMemory = VK_NULL_HANDLE;
    uint32_t indexCount = 0;
};

struct PushConstants
{
    glm::mat4 mvp;
};

class Renderer
{
public:
    // Creates the pipeline, framebuffers, commands, vertex buffer and sync objects
    explicit Renderer(VulkanContext& _context);
    // Waits for the GPU, then destroys everything this renderer created
    ~Renderer();

    // Creates all renderer resources; returns false if any step fails
    bool Initialize();
    // Checks for shader changes and hot reloads the pipeline if needed
    void Update();
    // Acquires an image, records and submits the draw, then presents it
    void DrawFrame();

    // Uploads the mesh to draw, replacing any previous one
    bool SetMesh(const MeshData& _data);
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
    bool CreateDeviceLocalBuffer(const void* _data, VkDeviceSize _size, VkBufferUsageFlags _usage,
        VkBuffer& _buffer, VkDeviceMemory& _memory);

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

    // Uploads mesh data to device-local vertex and index buffers
    bool UploadMesh(const MeshData& _data, Mesh& _mesh);

    // Destroys the vertex and index buffers of a mesh
    void DestroyMesh(Mesh& _mesh);

    std::array<FrameData, kMaxFramesInFlight> mFrames{};
    std::vector<VkSemaphore> mRenderFinished;
    uint32_t mCurrentFrame = 0;

    VulkanContext&                  mContext;
    VkPipelineLayout                mPipelineLayout = VK_NULL_HANDLE;
    VkPipeline                      mPipeline = VK_NULL_HANDLE;
    VkCommandPool                   mCommandPool = VK_NULL_HANDLE;
    std::vector<VkFramebuffer>      mFramebuffers;

    Mesh mMesh;

    // Variables for hot reload
    VkShaderModule vertModule = VK_NULL_HANDLE;
    VkShaderModule fragModule = VK_NULL_HANDLE;
    
    std::filesystem::path mVertShaderGlslPath;
    std::filesystem::path mFragShaderGlslPath;
    std::filesystem::path mVertShaderSpvPath;
    std::filesystem::path mFragShaderSpvPath;

    std::filesystem::file_time_type mLastVertTimestamp;
    std::filesystem::file_time_type mLastFragTimestamp;

    std::chrono::steady_clock::time_point mStartTime = std::chrono::steady_clock::now();
};
