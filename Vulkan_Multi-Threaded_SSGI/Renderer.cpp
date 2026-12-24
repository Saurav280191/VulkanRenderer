#define _CRT_SECURE_NO_WARNINGS

#include "Renderer.h"
#include <array>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <spdlog/spdlog.h>
#include <vulkan/vk_enum_string_helper.h>

Renderer::Renderer(VulkanContext& _context)
	: mContext(_context)
{

}

Renderer::~Renderer()
{
	mContext.WaitIdle();
	
	VkDevice device = mContext.GetDevice();

	for (FrameData& frame : mFrames)
	{
		vkDestroySemaphore(device, frame.imageAvailable, nullptr);
		vkDestroyFence(device, frame.inFlightFence, nullptr);
	}

	DestroyRenderFinishedSemaphores();
	
	DestroyMesh(mMesh);

	if (mCommandPool != VK_NULL_HANDLE)
	{
		vkDestroyCommandPool(device, mCommandPool, nullptr);
	}
	
	DestroyFramebuffers();

	if (mPipeline != VK_NULL_HANDLE)
	{
		vkDestroyPipeline(device, mPipeline, nullptr);
	}

	if (mPipelineLayout != VK_NULL_HANDLE)
	{
		vkDestroyPipelineLayout(device, mPipelineLayout, nullptr);
	}

	if (vertModule != VK_NULL_HANDLE)
	{
		vkDestroyShaderModule(device, vertModule, nullptr);
	}

	if (fragModule != VK_NULL_HANDLE)
	{
		vkDestroyShaderModule(device, fragModule, nullptr);
	}
}

bool Renderer::Initialize()
{
	// Find the shader files
	auto shaderDir = std::filesystem::current_path() / "Resources" / "Shaders";
	mVertShaderGlslPath = shaderDir / "Basic.vert";
	mFragShaderGlslPath = shaderDir / "Basic.frag";
	mVertShaderSpvPath = shaderDir / "Basic.vert.spv";
	mFragShaderSpvPath = shaderDir / "Basic.frag.spv";

	if (!std::filesystem::exists(mVertShaderGlslPath) || !std::filesystem::exists(mFragShaderGlslPath))
	{
		spdlog::error("[Renderer] Shader files not found in {}", shaderDir.string());
		return false;
	}

	// Remember when the shader files were last saved
	mLastVertTimestamp = std::filesystem::last_write_time(mVertShaderGlslPath);
	mLastFragTimestamp = std::filesystem::last_write_time(mFragShaderGlslPath);

	// Build the pipeline: how to draw
	if (!CreateGraphicsPipeline())
	{
		return false;
	}

	// Build the framebuffers: where to draw(one per swapchain)
	if (!CreateFramebuffers())
	{
		return false;
	}

	// Create the command pool: memory for command buffers
	if (!CreateCommandPool())
	{
		return false;
	}

	// Allocate the command buffers that each frame records into
	if (!CreateCommandBuffers())
	{
		return false;
	}

	// Create the sync object: the semaphores and fence that make CPU, GPU, and screen take turns.
	if (!CreateSyncObjects())
	{
		return false;
	}

	return true;
}

void Renderer::Update()
{
	// Make sure paths are not empty
	if (mVertShaderGlslPath.empty() || mFragShaderGlslPath.empty())
	{
		return;
	}

	// Check shader timestamps
	if (!CheckShaderTimestamps())
	{
		return;
	}

	spdlog::info("[HotReload] Change detected. Compiling shaders...");

	if (!CompileShaders())
	{
		spdlog::warn("[HotReload] Compile failed. Keeping existing pipeline.");
		return;
	}

	ReloadShadersAndPipeline();

	// Update timestamps after successful reload
	std::error_code errorCode;
	mLastVertTimestamp = std::filesystem::last_write_time(mVertShaderGlslPath, errorCode);
	mLastFragTimestamp = std::filesystem::last_write_time(mFragShaderGlslPath, errorCode);

	spdlog::info("[HotReload] Shaders reloaded successfully.");
}

void Renderer::DrawFrame()
{
	VkDevice device = mContext.GetDevice();
	FrameData& frame = mFrames[mCurrentFrame];

	// 1. Wait for the previous frame using this slot to finish executing on the GPU
	vkWaitForFences(device, 1, &frame.inFlightFence, VK_TRUE, UINT64_MAX);

	// 2. Acquire the next available swapchain image and signal imageAvailable when ready
	uint32_t imageIndex = 0;
	VkResult result = vkAcquireNextImageKHR(device, mContext.GetSwapchain(), UINT64_MAX,
		frame.imageAvailable, VK_NULL_HANDLE, &imageIndex);

	// Rebuild the swapchain early if the window surface is no longer compatible
	if (result == VK_ERROR_OUT_OF_DATE_KHR)
	{
		RecreateSwapchain();
		return;
	}

	if (result != VK_SUCCESS && result != VK_SUBOPTIMAL_KHR)
	{
		spdlog::error("[Vulkan] vkAcquireNextImageKHR failed: {}", string_VkResult(result));
		return;
	}


	// 3. Reset and record drawing commands for the acquired swapchain image
	vkResetCommandBuffer(frame.commandBuffer, 0);
	if (!RecordCommandBuffer(frame.commandBuffer, imageIndex))
	{
		return;
	}

	// 4. Configure queue submission: wait for image acquisition before 
	// writing colors, then signal renderFinished once rendering completes
	VkSemaphore renderFinished = mRenderFinished[imageIndex];
	VkPipelineStageFlags waitStage = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;

	VkSubmitInfo submitInfo{};
	submitInfo.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
	submitInfo.waitSemaphoreCount = 1;
	submitInfo.pWaitSemaphores = &frame.imageAvailable;
	submitInfo.pWaitDstStageMask = &waitStage;
	submitInfo.commandBufferCount = 1;
	submitInfo.pCommandBuffers = &frame.commandBuffer;
	submitInfo.signalSemaphoreCount = 1;
	submitInfo.pSignalSemaphores = &renderFinished;

	// Reset the CPU-GPU fence so it can be signaled again by this frame's work
	vkResetFences(device, 1, &frame.inFlightFence);

	// 5. Submit the recorded command buffer to the 
	// graphics queue and signal the fence on completion
	result = vkQueueSubmit(mContext.GetGraphicsQueue(), 1, &submitInfo, frame.inFlightFence);

	if (result != VK_SUCCESS)
	{
		spdlog::error("[Vulkan] vkQueueSubmit failed: {}", string_VkResult(result));
		return;
	}

	// 6. Present the rendered image to the screen once renderFinished is signaled
	VkSwapchainKHR swapchain = mContext.GetSwapchain();

	VkPresentInfoKHR presentInfo{};
	presentInfo.sType = VK_STRUCTURE_TYPE_PRESENT_INFO_KHR;
	presentInfo.waitSemaphoreCount = 1;
	presentInfo.pWaitSemaphores = &renderFinished;
	presentInfo.swapchainCount = 1;
	presentInfo.pSwapchains = &swapchain;
	presentInfo.pImageIndices = &imageIndex;

	VkResult presentResult = vkQueuePresentKHR(mContext.GetPresentQueue(), &presentInfo);

	// Handle window resizes or suboptimal swapchain state after presentation
	Window& window = mContext.GetWindow();

	if (presentResult == VK_ERROR_OUT_OF_DATE_KHR || presentResult == VK_SUBOPTIMAL_KHR || window.WasResized())
	{
		window.ResetResizedFlag();
		RecreateSwapchain();
	}
	else if (presentResult != VK_SUCCESS)
	{
		spdlog::error("[Vulkan] vkQueuePresentKHR failed: {}", string_VkResult(presentResult));
	}

	// 7. Advance to the next frame-in-flight slot
	mCurrentFrame = (mCurrentFrame + 1) % kMaxFramesInFlight;
}

bool Renderer::SetMesh(const MeshData& _data)
{
	mContext.WaitIdle();
	DestroyMesh(mMesh);
	return UploadMesh(_data, mMesh);
}

void Renderer::RecreateSwapchain()
{
	mContext.WaitIdle();
	DestroyFramebuffers();

	if (!mContext.RecreateSwapchain())
	{
		return;
	}

	CreateFramebuffers();

	if (mRenderFinished.size() != mContext.GetSwapchainImages().size())
	{
		DestroyRenderFinishedSemaphores();
		CreateRenderFinishedSemaphores();
	}
}

void Renderer::DestroyMesh(Mesh& _mesh)
{
	VkDevice device = mContext.GetDevice();

	if (_mesh.vertexBuffer != VK_NULL_HANDLE)
	{
		vkDestroyBuffer(device, _mesh.vertexBuffer, nullptr);
	}

	if (_mesh.vertexMemory != VK_NULL_HANDLE)
	{
		vkFreeMemory(device, _mesh.vertexMemory, nullptr);
	}

	if (_mesh.indexBuffer != VK_NULL_HANDLE)
	{
		vkDestroyBuffer(device, _mesh.indexBuffer, nullptr);
	}

	if (_mesh.indexMemory != VK_NULL_HANDLE)
	{
		vkFreeMemory(device, _mesh.indexMemory, nullptr);
	}

	_mesh = Mesh{};
}

bool Renderer::UploadMesh(const MeshData& _data, Mesh& _mesh)
{
	if (_data.vertices.empty() || _data.indices.empty())
	{
		spdlog::error("[Renderer] UploadMesh: mesh data is empty");
		return false;
	}

	VkDeviceSize vertexSize = sizeof(Vertex) * _data.vertices.size();
	if (!CreateDeviceLocalBuffer(_data.vertices.data(), vertexSize, VK_BUFFER_USAGE_VERTEX_BUFFER_BIT,
		_mesh.vertexBuffer, _mesh.vertexMemory))
	{
		return false;
	}

	VkDeviceSize indexSize = sizeof(uint32_t) * _data.indices.size();
	if (!CreateDeviceLocalBuffer(_data.indices.data(), indexSize, VK_BUFFER_USAGE_INDEX_BUFFER_BIT, 
		_mesh.indexBuffer, _mesh.indexMemory))
	{
		DestroyMesh(_mesh);
		return false;
	}

	_mesh.indexCount = static_cast<uint32_t>(_data.indices.size());
	return true;
}

bool Renderer::CreateGraphicsPipeline()
{
	if (!Helper::Vulkan::Shader::LoadShaderModule(mContext.GetDevice(), mVertShaderSpvPath, vertModule))
	{
		vertModule = VK_NULL_HANDLE;
		return false;
	}

	if (!Helper::Vulkan::Shader::LoadShaderModule(mContext.GetDevice(), mFragShaderSpvPath, fragModule))
	{
		if (vertModule != VK_NULL_HANDLE)
		{
			vkDestroyShaderModule(mContext.GetDevice(), vertModule, nullptr);
			vertModule = VK_NULL_HANDLE;
		}
		return false;
	}

	// Destroy old pipeline layout if we will recreate it
	if (mPipelineLayout != VK_NULL_HANDLE)
	{
		vkDestroyPipelineLayout(mContext.GetDevice(), mPipelineLayout, nullptr);
		mPipelineLayout = VK_NULL_HANDLE;
	}

	VkPushConstantRange pushRange{};
	pushRange.stageFlags = VK_SHADER_STAGE_VERTEX_BIT;
	pushRange.offset = 0;
	pushRange.size = sizeof(PushConstants);

	VkPipelineLayoutCreateInfo pipelineLayoutInfo{};
	pipelineLayoutInfo.sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO;
	pipelineLayoutInfo.pushConstantRangeCount = 1;
	pipelineLayoutInfo.pPushConstantRanges = &pushRange;

	if (vkCreatePipelineLayout(mContext.GetDevice(), &pipelineLayoutInfo, nullptr, &mPipelineLayout) != VK_SUCCESS)
	{
		// Cleanup shader modules on failure
		if (vertModule != VK_NULL_HANDLE)
		{
			vkDestroyShaderModule(mContext.GetDevice(), vertModule, nullptr);
			vertModule = VK_NULL_HANDLE;
		}

		if (fragModule != VK_NULL_HANDLE)
		{
			vkDestroyShaderModule(mContext.GetDevice(), fragModule, nullptr);
			fragModule = VK_NULL_HANDLE;
		}

		return false;
	}

	VkPipelineShaderStageCreateInfo shaderStages[2]{};

	shaderStages[0].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
	shaderStages[0].stage = VK_SHADER_STAGE_VERTEX_BIT;
	shaderStages[0].module = vertModule;
	shaderStages[0].pName = "main";

	shaderStages[1].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
	shaderStages[1].stage = VK_SHADER_STAGE_FRAGMENT_BIT;
	shaderStages[1].module = fragModule;
	shaderStages[1].pName = "main";

	VkVertexInputBindingDescription bindingDesc{};
	bindingDesc.binding = 0;
	bindingDesc.stride = sizeof(Vertex);
	bindingDesc.inputRate = VK_VERTEX_INPUT_RATE_VERTEX;

	std::array<VkVertexInputAttributeDescription, 2> attributeDescs{};
	attributeDescs[0].binding = 0;
	attributeDescs[0].location = 0;
	attributeDescs[0].format = VK_FORMAT_R32G32B32_SFLOAT;
	attributeDescs[0].offset = offsetof(Vertex, position);

	attributeDescs[1].binding = 0;
	attributeDescs[1].location = 1;
	attributeDescs[1].format = VK_FORMAT_R32G32B32_SFLOAT;
	attributeDescs[1].offset = offsetof(Vertex, color);

	VkPipelineVertexInputStateCreateInfo vertexInputInfo{};
	vertexInputInfo.sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO;
	vertexInputInfo.vertexBindingDescriptionCount = 1;
	vertexInputInfo.pVertexBindingDescriptions = &bindingDesc;
	vertexInputInfo.vertexAttributeDescriptionCount = static_cast<uint32_t>(attributeDescs.size());
	vertexInputInfo.pVertexAttributeDescriptions = attributeDescs.data();

	VkPipelineInputAssemblyStateCreateInfo inputAssembly{};
	inputAssembly.sType = VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO;
	inputAssembly.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
	inputAssembly.primitiveRestartEnable = VK_FALSE;

	VkPipelineViewportStateCreateInfo viewportState{};
	viewportState.sType = VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO;
	viewportState.viewportCount = 1;
	viewportState.scissorCount = 1;

	std::array<VkDynamicState, 2> dynamicStates = { VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR };
	VkPipelineDynamicStateCreateInfo dynamicState{};
	dynamicState.sType = VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO;
	dynamicState.dynamicStateCount = static_cast<uint32_t>(dynamicStates.size());
	dynamicState.pDynamicStates = dynamicStates.data();

	VkPipelineRasterizationStateCreateInfo rasterizer{};
	rasterizer.sType = VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO;
	rasterizer.depthClampEnable = VK_FALSE;
	rasterizer.rasterizerDiscardEnable = VK_FALSE;
	rasterizer.polygonMode = VK_POLYGON_MODE_FILL;
	rasterizer.lineWidth = 1.0f;
	rasterizer.cullMode = VK_CULL_MODE_BACK_BIT;
	rasterizer.frontFace = VK_FRONT_FACE_COUNTER_CLOCKWISE;
	rasterizer.depthBiasEnable = VK_FALSE;

	VkPipelineMultisampleStateCreateInfo multisampling{};
	multisampling.sType = VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO;
	multisampling.sampleShadingEnable = VK_FALSE;
	multisampling.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;

	VkPipelineColorBlendAttachmentState colorBlendAttachment{};
	colorBlendAttachment.colorWriteMask = VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT | VK_COLOR_COMPONENT_B_BIT | VK_COLOR_COMPONENT_A_BIT;
	colorBlendAttachment.blendEnable = VK_FALSE;

	VkPipelineColorBlendStateCreateInfo colorBlending{};
	colorBlending.sType = VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO;
	colorBlending.logicOpEnable = VK_FALSE;
	colorBlending.attachmentCount = 1;
	colorBlending.pAttachments = &colorBlendAttachment;

	VkGraphicsPipelineCreateInfo pipelineInfo{};
	pipelineInfo.sType = VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO;
	pipelineInfo.stageCount = static_cast<uint32_t>(std::size(shaderStages));
	pipelineInfo.pStages = shaderStages;
	pipelineInfo.pVertexInputState = &vertexInputInfo;
	pipelineInfo.pInputAssemblyState = &inputAssembly;
	pipelineInfo.pViewportState = &viewportState;
	pipelineInfo.pRasterizationState = &rasterizer;
	pipelineInfo.pMultisampleState = &multisampling;
	pipelineInfo.pColorBlendState = &colorBlending;
	pipelineInfo.pDynamicState = &dynamicState;
	pipelineInfo.layout = mPipelineLayout;
	pipelineInfo.renderPass = mContext.GetRenderPass();
	pipelineInfo.subpass = 0;
	
	VkResult pipelineResult = vkCreateGraphicsPipelines(
		mContext.GetDevice(),	// VkDevice                                    device,
		VK_NULL_HANDLE,			// VkPipelineCache                             pipelineCache,
		1,						// uint32_t                                    createInfoCount,
		&pipelineInfo,			// const VkGraphicsPipelineCreateInfo*         pCreateInfos,
		nullptr,				// const VkAllocationCallbacks*                pAllocator,
		&mPipeline);			// VkPipeline*                                 pPipelines

	return pipelineResult == VK_SUCCESS;
}

bool Renderer::CreateFramebuffers()
{
	mFramebuffers.resize(mContext.GetSwapchainImageViews().size());

	for (size_t i = 0; i < mContext.GetSwapchainImageViews().size(); ++i)
	{
		VkImageView attachments[] = { mContext.GetSwapchainImageViews()[i] };
		VkFramebufferCreateInfo framebufferInfo{};
		framebufferInfo.sType = VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO;
		framebufferInfo.renderPass = mContext.GetRenderPass();
		framebufferInfo.attachmentCount = 1;
		framebufferInfo.pAttachments = attachments;
		framebufferInfo.width = mContext.GetSwapchainExtent().width;
		framebufferInfo.height = mContext.GetSwapchainExtent().height;
		framebufferInfo.layers = 1;

		if (vkCreateFramebuffer(mContext.GetDevice(), &framebufferInfo, nullptr, &mFramebuffers[i]) != VK_SUCCESS)
		{
			return false;
		}
	}

	return true;
}

bool Renderer::CreateCommandPool()
{
	VkCommandPoolCreateInfo poolInfo{};
	poolInfo.sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO;
	poolInfo.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
	poolInfo.queueFamilyIndex = mContext.GetGraphicsQueueFamily();

	return vkCreateCommandPool(mContext.GetDevice(), &poolInfo, nullptr, &mCommandPool) == VK_SUCCESS;
}

bool Renderer::CreateCommandBuffers()
{
	std::array<VkCommandBuffer, kMaxFramesInFlight> commandBuffers{};

	VkCommandBufferAllocateInfo allocInfo{};
	allocInfo.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
	allocInfo.commandPool = mCommandPool;
	allocInfo.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
	allocInfo.commandBufferCount = kMaxFramesInFlight;

	VkResult result = vkAllocateCommandBuffers(mContext.GetDevice(), &allocInfo, commandBuffers.data());
	if (result != VK_SUCCESS)
	{
		spdlog::error("[Vulkan] vkAllocateCommandBuffers failed: {}", string_VkResult(result));
		return false;
	}

	for (uint32_t i = 0; i < kMaxFramesInFlight; ++i)
	{
		mFrames[i].commandBuffer = commandBuffers[i];
	}

	return true;
}

bool Renderer::CreateSyncObjects()
{
	VkDevice device = mContext.GetDevice();

	VkSemaphoreCreateInfo semaphoreInfo{};
	semaphoreInfo.sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO;

	VkFenceCreateInfo fenceInfo{};
	fenceInfo.sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO;
	// Start signaled so the first frame's vkWaitForFences() returns immediately
	fenceInfo.flags = VK_FENCE_CREATE_SIGNALED_BIT;

	for (FrameData& frame : mFrames)
	{
		if (vkCreateSemaphore(device, &semaphoreInfo, nullptr, &frame.imageAvailable) != VK_SUCCESS)
		{
			spdlog::error("[Vulkan] Failed to create imageAvailable semaphore");
			return false;
		}

		if (vkCreateFence(device, &fenceInfo, nullptr, &frame.inFlightFence) != VK_SUCCESS)
		{
			spdlog::error("[Vulkan] Failed to create inFlight fence");
			return false;
		}
	}

	return CreateRenderFinishedSemaphores();
}

bool Renderer::CreateRenderFinishedSemaphores()
{
	VkSemaphoreCreateInfo semaphoreInfo{};
	semaphoreInfo.sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO;

	size_t imageCount = mContext.GetSwapchainImages().size();
	mRenderFinished.resize(imageCount, VK_NULL_HANDLE);

	for (VkSemaphore& semaphore : mRenderFinished)
	{
		if (vkCreateSemaphore(mContext.GetDevice(), &semaphoreInfo, nullptr, &semaphore) != VK_SUCCESS)
		{
			spdlog::error("[Vulkan] Failed to create renderFinished semaphore");
			return false;
		}
	}

	return true;
}

void Renderer::DestroyFramebuffers()
{
	for (VkFramebuffer framebuffer : mFramebuffers)
	{
		if (framebuffer != VK_NULL_HANDLE)
		{
			vkDestroyFramebuffer(mContext.GetDevice(), framebuffer, nullptr);
		}
	}

	mFramebuffers.clear();
}

void Renderer::DestroyRenderFinishedSemaphores()
{
	for (VkSemaphore& semaphore : mRenderFinished)
	{
		vkDestroySemaphore(mContext.GetDevice(), semaphore, nullptr);
	}

	mRenderFinished.clear();
}

bool Renderer::RecordCommandBuffer(VkCommandBuffer _commandBuffer, uint32_t _imageIndex)
{
	VkCommandBufferBeginInfo beginInfo{};
	beginInfo.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
	beginInfo.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;

	VkResult result = vkBeginCommandBuffer(_commandBuffer, &beginInfo);
	if (result != VK_SUCCESS)
	{
		spdlog::error("[Vulkan] vkBeginCommandBuffer failed: {}", string_VkResult(result));
		return false;
	}

	VkExtent2D extent = mContext.GetSwapchainExtent();

	VkClearValue clearColor{};
	clearColor.color = { { 0.0f, 0.0f, 0.0f, 1.0f } };

	VkRenderPassBeginInfo renderPassInfo{};
	renderPassInfo.sType = VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO;
	renderPassInfo.renderPass = mContext.GetRenderPass();
	renderPassInfo.framebuffer = mFramebuffers[_imageIndex];
	renderPassInfo.renderArea.offset = { 0, 0 };
	renderPassInfo.renderArea.extent = extent;
	renderPassInfo.clearValueCount = 1;
	renderPassInfo.pClearValues = &clearColor;

	vkCmdBeginRenderPass(_commandBuffer, &renderPassInfo, VK_SUBPASS_CONTENTS_INLINE);
	vkCmdBindPipeline(_commandBuffer, VK_PIPELINE_BIND_POINT_GRAPHICS, mPipeline);

	VkViewport viewport{};
	viewport.width = static_cast<float>(extent.width);
	viewport.height = static_cast<float>(extent.height);
	viewport.maxDepth = 1.0f;
	vkCmdSetViewport(_commandBuffer, 0, 1, &viewport);

	VkRect2D scissor{};
	scissor.extent = extent;
	vkCmdSetScissor(_commandBuffer, 0, 1, &scissor);

	if (mMesh.indexCount > 0)
	{
		VkBuffer vertexBuffers[] = { mMesh.vertexBuffer };
		VkDeviceSize offsets[] = { 0 };
		vkCmdBindVertexBuffers(_commandBuffer, 0, 1, vertexBuffers, offsets);
		vkCmdBindIndexBuffer(_commandBuffer, mMesh.indexBuffer, 0, VK_INDEX_TYPE_UINT32);

		float time = std::chrono::duration<float>(std::chrono::steady_clock::now() - mStartTime).count();

		glm::mat4 model = glm::rotate(glm::mat4(1.0f), time * glm::radians(45.0f), glm::vec3(0.0f, 1.0f, 0.0f));
		model = glm::rotate(model, time * glm::radians(25.0f), glm::vec3(1.0f, 0.0f, 0.0f));

		glm::mat4 view = glm::lookAt(glm::vec3(0.0f, 0.0f, 3.0f), glm::vec3(0.0f, 0.0f, 0.0f), glm::vec3(0.0f, 1.0f, 0.0f));

		float aspect = static_cast<float>(extent.width) / static_cast<float>(extent.height);
		glm::mat4 proj = glm::perspective(glm::radians(45.0f), aspect, 0.1f, 100.0f);
		proj[1][1] *= -1.0f;// Vulkan's screen Y points down and GLM assumes up

		PushConstants push{};
		push.mvp = proj * view * model;
		vkCmdPushConstants(_commandBuffer, mPipelineLayout, VK_SHADER_STAGE_VERTEX_BIT, 0, sizeof(PushConstants), &push);

		vkCmdDrawIndexed(_commandBuffer, mMesh.indexCount, 1, 0, 0, 0);
	}

	vkCmdEndRenderPass(_commandBuffer);

	result = vkEndCommandBuffer(_commandBuffer);
	if (result != VK_SUCCESS)
	{
		spdlog::error("[Vulkan] vkEndCommandBuffer failed: {}", string_VkResult(result));
		return false;
	}

	return true;
}

bool Renderer::CreateDeviceLocalBuffer(const void* _data, VkDeviceSize _size, VkBufferUsageFlags _usage,
	VkBuffer& _buffer, VkDeviceMemory& _memory)
{
	VkDevice device = mContext.GetDevice();

	// Create staging buffer
	VkBuffer stagingBuffer = VK_NULL_HANDLE;
	VkDeviceMemory stagingMemory = VK_NULL_HANDLE;
	if (!mContext.CreateBuffer(_size,
		VK_BUFFER_USAGE_TRANSFER_SRC_BIT,
		VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT,
		stagingBuffer,
		stagingMemory))
	{
		return false;
	}

	void* mapped = nullptr;
	if (vkMapMemory(device, stagingMemory, 0, _size, 0, &mapped) != VK_SUCCESS)
	{
		vkDestroyBuffer(device, stagingBuffer, nullptr);
		vkFreeMemory(device, stagingMemory, nullptr);
		return false;
	}
	std::memcpy(mapped, _data, static_cast<size_t>(_size));
	vkUnmapMemory(device, stagingMemory);

	bool success = false;
	VkCommandBuffer cmd = VK_NULL_HANDLE;

	// Map and copy vertex data
	void* data = nullptr;
	vkMapMemory(device, stagingMemory, 0, _size, 0, &data);
	std::memcpy(data, _data, static_cast<size_t>(_size));
	vkUnmapMemory(device, stagingMemory);

	// Create device-local vertex buffer
	if (mContext.CreateBuffer(_size,
		VK_BUFFER_USAGE_TRANSFER_DST_BIT | _usage,
		VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT,
		_buffer,
		_memory))
	{
		// Copy staging -> vertex buffer using a one-time command buffer
		VkCommandBufferAllocateInfo allocInfo{};
		allocInfo.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
		allocInfo.commandPool = mCommandPool;
		allocInfo.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
		allocInfo.commandBufferCount = 1;

		if (vkAllocateCommandBuffers(device, &allocInfo, &cmd) == VK_SUCCESS)
		{
			VkCommandBufferBeginInfo beginInfo{};
			beginInfo.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
			beginInfo.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
			vkBeginCommandBuffer(cmd, &beginInfo);

			VkBufferCopy copyRegion{};
			copyRegion.size = _size;
			vkCmdCopyBuffer(cmd, stagingBuffer, _buffer, 1, &copyRegion);

			vkEndCommandBuffer(cmd);

			VkSubmitInfo submitInfo{};
			submitInfo.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
			submitInfo.commandBufferCount = 1;
			submitInfo.pCommandBuffers = &cmd;

			if (vkQueueSubmit(mContext.GetGraphicsQueue(), 1, &submitInfo, VK_NULL_HANDLE) == VK_SUCCESS)
			{
				vkQueueWaitIdle(mContext.GetGraphicsQueue());
				success = true;
			}

			vkFreeCommandBuffers(device, mCommandPool, 1, &cmd);
		}
	}

	vkDestroyBuffer(device, stagingBuffer, nullptr);
	vkFreeMemory(device, stagingMemory, nullptr);

	if (!success)
	{
		spdlog::error("[Vulkan] Failed to upload device-local buffer");
		
		if (_buffer != VK_NULL_HANDLE)
		{
			vkDestroyBuffer(device, _buffer, nullptr);
			_buffer = VK_NULL_HANDLE;
		}

		if (_memory != VK_NULL_HANDLE)
		{
			vkFreeMemory(device, _memory, nullptr);
			_memory = VK_NULL_HANDLE;
		}
	}

	return success;
}

bool Renderer::CompileShaders()
{
	std::string out;
	auto absVert = std::filesystem::absolute(mVertShaderGlslPath).string();
	auto absFrag = std::filesystem::absolute(mFragShaderGlslPath).string();
	auto absVertSpv = std::filesystem::absolute(mVertShaderSpvPath).string();
	auto absFragSpv = std::filesystem::absolute(mFragShaderSpvPath).string();

	const char* sdkEnv = std::getenv("VULKAN_SDK");
	if (!sdkEnv)
	{
		spdlog::error("[HotReload] VULKAN_SDK environment variable not set.");
		return false;
	}

	std::string glslang = std::string(sdkEnv) + "\\Bin\\glslangValidator.exe";

	// Vertex shader
	std::string cmdVert = "\"" + glslang + "\" -V \"" + absVert + "\" -o \"" + absVertSpv + "\"";

	int rc = Helper::Vulkan::RunCommandCaptureOutput(cmdVert, out);
	if (rc != 0)
	{
		spdlog::error("[HotReload] Vertex compile failed:\n{}", out);
		return false;
	}

	// Fragment shader
	std::string cmdFrag = "\"" + glslang + "\" -V \"" + absFrag + "\" -o \"" + absFragSpv + "\"";
	rc = Helper::Vulkan::RunCommandCaptureOutput(cmdFrag, out);
	if (rc != 0)
	{
		spdlog::error("[HotReload] Fragment compile failed:\n{}", out);
		return false;
	}

	return true;
}

bool Renderer::CheckShaderTimestamps()
{
	std::error_code errorCode;
	auto vertWriteTime = std::filesystem::last_write_time(mVertShaderGlslPath, errorCode);
	if (errorCode)
	{
		return false;
	}

	auto fragWriteTime = std::filesystem::last_write_time(mFragShaderGlslPath, errorCode);
	if (errorCode)
	{
		return false;
	}

	return (vertWriteTime != mLastVertTimestamp) || (fragWriteTime != mLastFragTimestamp);
}

void Renderer::ReloadShadersAndPipeline()
{
	// Wait for GPU
	mContext.WaitIdle();

	// Destroy old pipeline
	if (mPipeline != VK_NULL_HANDLE)
	{
		vkDestroyPipeline(mContext.GetDevice(), mPipeline, nullptr);
		mPipeline = VK_NULL_HANDLE;
	}

	// Destroy old shader modules (only here)
	if (vertModule != VK_NULL_HANDLE)
	{
		vkDestroyShaderModule(mContext.GetDevice(), vertModule, nullptr);
		vertModule = VK_NULL_HANDLE;
	}
	if (fragModule != VK_NULL_HANDLE)
	{
		vkDestroyShaderModule(mContext.GetDevice(), fragModule, nullptr);
		fragModule = VK_NULL_HANDLE;
	}

	// Destroy pipeline layout. CreateGraphicsPipeline will recreate it
	if (mPipelineLayout != VK_NULL_HANDLE)
	{
		vkDestroyPipelineLayout(mContext.GetDevice(), mPipelineLayout, nullptr);
		mPipelineLayout = VK_NULL_HANDLE;
	}

	// Recreate pipeline (this will load the new .spv into vertModule/fragModule)
	if (!CreateGraphicsPipeline())
	{
		spdlog::error("[HotReload] Failed to recreate pipeline after shader compile.");
		return;
	}

	// Write timestamps on successful reload
	std::error_code errorCode;
	mLastVertTimestamp = std::filesystem::last_write_time(mVertShaderGlslPath, errorCode);
	mLastFragTimestamp = std::filesystem::last_write_time(mFragShaderGlslPath, errorCode);
}