**What does the instance connect you to, and what two kinds of things do you choose when creating it?**

- The instance connects us to Vulkan Loader. We need choose the Vulkan version, instance extensions(GLFW's surface extensions + debug utils), and layers(validation) 

**Why does the surface have to exist before you choose a GPU?**

- We need something to present to before we choose a GPU. Present support is checked per queue family, for a specific surface.

**What does OGLDEV's messenger setup miss that yours covers, and why**

- The real debug messenger needs an existing instance, so it can't watch vkCreateinstance or vkDestroyInstance.
Chaining a VkDebugUtilsMessengerCreateInfoEXT into the instance's pNext creates a temporary messenger for those two calls. 

- OGLDEV skips this, so his validation is active but messages during instance creation/destruction aren't reported.

**Physical Device And Logical Device**

- The physical device is the GPU we query.

- The logical devices is the configuration connection to it(queues, extensions, features), and it creates and owns almost every other object.