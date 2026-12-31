#include "GpuDeviceImpl.h"

#include <Glassier/Render/GpuDevice.h>
#include <Glassier/Runtime/Timing.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <future>
#include <mutex>
#include <span>
#include <thread>
#include <vector>

namespace Glassier::Platform {

namespace {

//@own: zero-initialised Vulkan structure with its sType and pNext
template <class T>
T Init(VkStructureType type, const void* next = nullptr) {
    T value{};
    value.sType = type;
    value.pNext = const_cast<void*>(next);
    return value;
}

std::atomic<int> g_validationErrors{0};
std::atomic<int> g_validationWarnings{0};

//@own: error text naming the failing call and its VkResult
bool FailVk(std::string& error, const char* call, VkResult result) {
    char text[160];
    std::snprintf(text, sizeof(text), "%s failed: VkResult %d", call, static_cast<int>(result));
    error = text;
    return false;
}

//@own: error text for a failure that has no result code
bool FailText(std::string& error, const std::string& what) {
    error = what;
    return false;
}

#define GLASSIER_VK(expr, call)                               \
    do {                                                      \
        const VkResult r_ = (expr);                           \
        if (r_ != VK_SUCCESS) return FailVk(error, call, r_); \
    } while (0)

//@own: Vulkan validation layer message counter
VKAPI_ATTR VkBool32 VKAPI_CALL OnValidation(VkDebugUtilsMessageSeverityFlagBitsEXT severity, VkDebugUtilsMessageTypeFlagsEXT,
                                            const VkDebugUtilsMessengerCallbackDataEXT* data, void*) {
    const bool isError = (severity & VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT) != 0;
    (isError ? g_validationErrors : g_validationWarnings) += 1;
    std::fprintf(stderr, "validation %s: %s\n", isError ? "error" : "warning", data->pMessage);
    return VK_FALSE;
}

//@own: whether the opt-in validation layer was asked for
bool ValidationRequested() {
    const char* value = std::getenv("GLASSIER_VULKAN_VALIDATION");
    return value != nullptr && std::strcmp(value, "1") == 0;
}

//@own: one-time loading of the Vulkan loader through volk
bool LoadVulkanLoader(std::string& error) {
    static std::once_flag once;
    static VkResult result = VK_SUCCESS;
    std::call_once(once, [] { result = volkInitialize(); });
    return result == VK_SUCCESS ? true : FailVk(error, "volkInitialize", result);
}

} // namespace

//@own: release of the Vulkan device and instance (the platform's own objects go with `native`), the pipeline cache written to its file first
GpuDevice::Impl::~Impl() {
    StopSaver();
    if (device != VK_NULL_HANDLE) {
        vkDeviceWaitIdle(device);
        if (cache != VK_NULL_HANDLE) {
            std::string error;
            if (!SaveCache(&error)) std::fprintf(stderr, "GpuDevice: the pipeline cache was not kept: %s\n", error.c_str());
            vkDestroyPipelineCache(device, cache, nullptr);
        }
        vkDestroyDevice(device, nullptr);
    }
    if (instance != VK_NULL_HANDLE) {
        if (messenger != VK_NULL_HANDLE) vkDestroyDebugUtilsMessengerEXT(instance, messenger, nullptr);
        vkDestroyInstance(instance, nullptr);
    }
}

// The physical device the platform names (ChoosePhysical), Vulkan 1.4, one graphics queue.
//@own: Vulkan 1.4 instance and device, with dynamic rendering local read
bool GpuDevice::Impl::CreateVulkan(std::string& error) {
    if (!LoadVulkanLoader(error)) return false;
    const bool validate = ValidationRequested();

    VkApplicationInfo application = Init<VkApplicationInfo>(VK_STRUCTURE_TYPE_APPLICATION_INFO);
    application.pApplicationName = "Glassier";
    application.apiVersion = VK_API_VERSION_1_4;
    std::vector<const char*> layers, extensions;
    if (validate) {
        layers.push_back("VK_LAYER_KHRONOS_validation");
        extensions.push_back(VK_EXT_DEBUG_UTILS_EXTENSION_NAME);
    }
    for (const char* extension : InstanceExtensions()) extensions.push_back(extension);
    VkInstanceCreateInfo instanceInfo = Init<VkInstanceCreateInfo>(VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO);
    instanceInfo.pApplicationInfo = &application;
    instanceInfo.enabledLayerCount = static_cast<uint32_t>(layers.size());
    instanceInfo.ppEnabledLayerNames = layers.data();
    instanceInfo.enabledExtensionCount = static_cast<uint32_t>(extensions.size());
    instanceInfo.ppEnabledExtensionNames = extensions.data();
    GLASSIER_VK(vkCreateInstance(&instanceInfo, nullptr, &instance), "vkCreateInstance");
    volkLoadInstance(instance);
    if (validate) {
        VkDebugUtilsMessengerCreateInfoEXT messengerInfo = Init<VkDebugUtilsMessengerCreateInfoEXT>(VK_STRUCTURE_TYPE_DEBUG_UTILS_MESSENGER_CREATE_INFO_EXT);
        messengerInfo.messageSeverity = VK_DEBUG_UTILS_MESSAGE_SEVERITY_WARNING_BIT_EXT | VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT;
        messengerInfo.messageType = VK_DEBUG_UTILS_MESSAGE_TYPE_GENERAL_BIT_EXT | VK_DEBUG_UTILS_MESSAGE_TYPE_VALIDATION_BIT_EXT |
                                    VK_DEBUG_UTILS_MESSAGE_TYPE_PERFORMANCE_BIT_EXT;
        messengerInfo.pfnUserCallback = OnValidation;
        GLASSIER_VK(vkCreateDebugUtilsMessengerEXT(instance, &messengerInfo, nullptr, &messenger), "vkCreateDebugUtilsMessengerEXT");
    }

    uint32_t count = 0;
    vkEnumeratePhysicalDevices(instance, &count, nullptr);
    std::vector<VkPhysicalDevice> devices(count);
    vkEnumeratePhysicalDevices(instance, &count, devices.data());
    physical = ChoosePhysical(devices, error);
    if (physical == VK_NULL_HANDLE) return false;
    VkPhysicalDeviceProperties chosen{};
    vkGetPhysicalDeviceProperties(physical, &chosen);
    apiVersion = chosen.apiVersion;
    name = chosen.deviceName;
    identity.vendorId = chosen.vendorID;
    identity.deviceId = chosen.deviceID;
    std::memcpy(identity.uuid, chosen.pipelineCacheUUID, VK_UUID_SIZE);
    if (apiVersion < VK_API_VERSION_1_4) return FailText(error, "the Vulkan device " + name + " is below Vulkan 1.4");

    VkPhysicalDeviceVulkan14Features has14 = Init<VkPhysicalDeviceVulkan14Features>(VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_4_FEATURES);
    VkPhysicalDeviceVulkan13Features has13 = Init<VkPhysicalDeviceVulkan13Features>(VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES, &has14);
    VkPhysicalDeviceFeatures2 has = Init<VkPhysicalDeviceFeatures2>(VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2, &has13);
    vkGetPhysicalDeviceFeatures2(physical, &has);
    if (!has14.dynamicRenderingLocalRead) return FailText(error, "the Vulkan device " + name + " lacks dynamicRenderingLocalRead");
    // A kernel's discard_fragment: the pixel is dropped and its quad keeps computing derivatives, which is SPIR-V's demote.
    if (!has13.shaderDemoteToHelperInvocation) return FailText(error, "the Vulkan device " + name + " lacks shaderDemoteToHelperInvocation");
    // The kernels compute in half as Apple's _lph kernels do: 16-bit arithmetic, 16-bit members in their storage buffers, and
    // every 16-bit operation rounded to nearest even (Metal's half), which the kernels request with RoundingModeRTE.
    VkPhysicalDeviceVulkan11Features has11 = Init<VkPhysicalDeviceVulkan11Features>(VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_1_FEATURES);
    VkPhysicalDeviceVulkan12Features has12 = Init<VkPhysicalDeviceVulkan12Features>(VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES, &has11);
    VkPhysicalDeviceFeatures2 hasHalf = Init<VkPhysicalDeviceFeatures2>(VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2, &has12);
    vkGetPhysicalDeviceFeatures2(physical, &hasHalf);
    if (!has12.shaderFloat16) return FailText(error, "the Vulkan device " + name + " lacks shaderFloat16");
    if (!has11.storageBuffer16BitAccess) return FailText(error, "the Vulkan device " + name + " lacks storageBuffer16BitAccess");
    VkPhysicalDeviceVulkan12Properties rounding = Init<VkPhysicalDeviceVulkan12Properties>(VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_PROPERTIES);
    VkPhysicalDeviceProperties2 roundingProperties = Init<VkPhysicalDeviceProperties2>(VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2, &rounding);
    vkGetPhysicalDeviceProperties2(physical, &roundingProperties);
    if (!rounding.shaderRoundingModeRTEFloat16) return FailText(error, "the Vulkan device " + name + " lacks shaderRoundingModeRTEFloat16");
    // The glass host's compositing kernels compute the CPU's floats bit for bit (Material/Kernels/GlassTexels.glsl): 32-bit
    // denormals kept, signed zeros, infinities and NaNs kept, every operation rounded to nearest even, as SSE computes them.
    if (!rounding.shaderDenormPreserveFloat32) return FailText(error, "the Vulkan device " + name + " lacks shaderDenormPreserveFloat32");
    if (!rounding.shaderSignedZeroInfNanPreserveFloat32)
        return FailText(error, "the Vulkan device " + name + " lacks shaderSignedZeroInfNanPreserveFloat32");
    if (!rounding.shaderRoundingModeRTEFloat32) return FailText(error, "the Vulkan device " + name + " lacks shaderRoundingModeRTEFloat32");

    uint32_t families = 0;
    vkGetPhysicalDeviceQueueFamilyProperties(physical, &families, nullptr);
    std::vector<VkQueueFamilyProperties> familyProperties(families);
    vkGetPhysicalDeviceQueueFamilyProperties(physical, &families, familyProperties.data());
    family = UINT32_MAX;
    for (uint32_t i = 0; i < families; ++i) {
        if (familyProperties[i].queueFlags & VK_QUEUE_GRAPHICS_BIT) {
            family = i;
            break;
        }
    }
    if (family == UINT32_MAX) return FailText(error, "no Vulkan graphics queue family");

    uint32_t extensionCount = 0;
    vkEnumerateDeviceExtensionProperties(physical, nullptr, &extensionCount, nullptr);
    std::vector<VkExtensionProperties> available(extensionCount);
    vkEnumerateDeviceExtensionProperties(physical, nullptr, &extensionCount, available.data());
    const std::span<const char* const> required = DeviceExtensions();
    for (const char* extension : required) {
        const bool found = std::any_of(available.begin(), available.end(),
                                       [&](const VkExtensionProperties& e) { return std::strcmp(e.extensionName, extension) == 0; });
        if (!found) return FailText(error, std::string("the Vulkan device lacks ") + extension);
    }
    std::vector<const char*> enabled(required.begin(), required.end());
    const std::span<const char* const> wanted = WantedExtensions();
    if (std::ranges::all_of(wanted, [&](const char* extension) {
            return std::ranges::any_of(available, [&](const VkExtensionProperties& e) { return std::strcmp(e.extensionName, extension) == 0; });
        }))
        enabled.insert(enabled.end(), wanted.begin(), wanted.end());

    VkPhysicalDeviceVulkan14Features features14 = Init<VkPhysicalDeviceVulkan14Features>(VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_4_FEATURES);
    features14.dynamicRenderingLocalRead = VK_TRUE;
    VkPhysicalDeviceVulkan13Features features13 = Init<VkPhysicalDeviceVulkan13Features>(VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES, &features14);
    features13.synchronization2 = VK_TRUE;
    features13.dynamicRendering = VK_TRUE;
    features13.shaderDemoteToHelperInvocation = VK_TRUE;
    VkPhysicalDeviceVulkan12Features features12 = Init<VkPhysicalDeviceVulkan12Features>(VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES, &features13);
    features12.timelineSemaphore = VK_TRUE;
    features12.shaderFloat16 = VK_TRUE;
    VkPhysicalDeviceVulkan11Features features11 = Init<VkPhysicalDeviceVulkan11Features>(VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_1_FEATURES, &features12);
    features11.storageBuffer16BitAccess = VK_TRUE;
    VkPhysicalDeviceFeatures2 features = Init<VkPhysicalDeviceFeatures2>(VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2, &features11);
    const float priority = 1.0f;
    VkDeviceQueueCreateInfo queueInfo = Init<VkDeviceQueueCreateInfo>(VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO);
    queueInfo.queueFamilyIndex = family;
    queueInfo.queueCount = 1;
    queueInfo.pQueuePriorities = &priority;
    VkDeviceCreateInfo deviceInfo = Init<VkDeviceCreateInfo>(VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO, &features);
    deviceInfo.queueCreateInfoCount = 1;
    deviceInfo.pQueueCreateInfos = &queueInfo;
    deviceInfo.enabledExtensionCount = static_cast<uint32_t>(enabled.size());
    deviceInfo.ppEnabledExtensionNames = enabled.data();
    GLASSIER_VK(vkCreateDevice(physical, &deviceInfo, nullptr, &device), "vkCreateDevice");
    volkLoadDevice(device);
    vkGetDeviceQueue(device, family, 0, &queue);
    localRead = true;
    CreateCache();
    return true;
}

// A launch after a rebuild found the driver's own cache cold (it is kept per executable) and made every glass pipeline again:
// GlassierDemo --liquid-glass --startup-trace, draw.pipeline 161 ms for 7 pipelines against 0.9 ms warm.
//@own: the pipeline cache, from the file when it fits this device and driver (data the driver refuses is dropped and the cache made empty)
void GpuDevice::Impl::CreateCache() {
    Timing::Scope timing("gpu.cacheLoad");
    cachePath = PipelineCachePath();
    std::vector<std::uint8_t> initial = cachePath.empty() ? std::vector<std::uint8_t>{} : ReadPipelineCache(cachePath, identity);
    VkPipelineCacheCreateInfo info = Init<VkPipelineCacheCreateInfo>(VK_STRUCTURE_TYPE_PIPELINE_CACHE_CREATE_INFO);
    info.initialDataSize = initial.size();
    info.pInitialData = initial.empty() ? nullptr : initial.data();
    if (vkCreatePipelineCache(device, &info, nullptr, &cache) != VK_SUCCESS && !initial.empty()) {
        initial.clear();
        info.initialDataSize = 0;
        info.pInitialData = nullptr;
        if (vkCreatePipelineCache(device, &info, nullptr, &cache) != VK_SUCCESS) cache = VK_NULL_HANDLE;
    }
    loadedBytes = initial.size();
    written = std::move(initial);
}

//@own: the cache's data written to its file when it changed since it was read or last written
bool GpuDevice::Impl::SaveCache(std::string* error) {
    if (cache == VK_NULL_HANDLE || cachePath.empty()) return true;
    std::lock_guard<std::mutex> lock(saveMutex);
    Timing::Scope timing("gpu.cacheSave");
    std::string message;
    std::size_t size = 0;
    if (const VkResult r = vkGetPipelineCacheData(device, cache, &size, nullptr); r != VK_SUCCESS) {
        FailVk(message, "vkGetPipelineCacheData", r);
        if (error != nullptr) *error = message;
        return false;
    }
    std::vector<std::uint8_t> data(size);
    if (const VkResult r = vkGetPipelineCacheData(device, cache, &size, data.data()); r != VK_SUCCESS && r != VK_INCOMPLETE) {
        FailVk(message, "vkGetPipelineCacheData", r);
        if (error != nullptr) *error = message;
        return false;
    }
    data.resize(size);
    if (data == written) return true;
    if (!WritePipelineCache(cachePath, data, error)) return false;
    written = std::move(data);
    return true;
}

//@own: the write half a second after the last request, on the device's saver thread (started on the first request)
void GpuDevice::Impl::RequestSave() {
    if (cache == VK_NULL_HANDLE || cachePath.empty()) return;
    std::lock_guard<std::mutex> lock(saverMutex);
    if (saverStop) return;
    saveWanted = true;
    saveDue = std::chrono::steady_clock::now() + std::chrono::milliseconds(500);
    if (!saver.joinable()) {
        saver = std::thread([this] {
            std::unique_lock<std::mutex> held(saverMutex);
            for (;;) {
                saverSignal.wait(held, [this] { return saveWanted || saverStop; });
                if (saverStop) return;
                if (saverSignal.wait_until(held, saveDue, [this] { return saverStop; })) return;
                if (std::chrono::steady_clock::now() < saveDue) continue; // a later request moved the write
                saveWanted = false;
                held.unlock();
                std::string error;
                if (!SaveCache(&error)) std::fprintf(stderr, "GpuDevice: the pipeline cache was not kept: %s\n", error.c_str());
                held.lock();
            }
        });
    }
    saverSignal.notify_one();
}

//@own: the saver thread ends before the device goes (the destructor writes what is left)
void GpuDevice::Impl::StopSaver() {
    {
        std::lock_guard<std::mutex> lock(saverMutex);
        saverStop = true;
    }
    saverSignal.notify_one();
    if (saver.joinable()) saver.join();
}

//@own: private constructor of the device
GpuDevice::GpuDevice() : impl_(std::make_unique<Impl>()) {}

//@own: destructor defined where Impl is complete
GpuDevice::~GpuDevice() = default;

//@own: device creation, no Apple counterpart; one at a time in the process, since volk's loading of the instance's and the device's functions writes its global table (a device may be made on a worker thread while another thread makes one)
std::shared_ptr<GpuDevice> GpuDevice::Create(void* window, std::string* error) {
    static std::mutex creation;
    std::lock_guard<std::mutex> lock(creation);
    Timing::Scope timing("gpu.create");
    std::string message;
    std::shared_ptr<GpuDevice> device(new GpuDevice());
    bool made = device->impl_->FindNative(window, message);
    if (made) {
        // The platform's own device and Vulkan's need nothing of each other, only the adapter: on Windows each is some 60 ms of the
        // driver's, and they are made at once.
        std::string nativeMessage;
        std::future<bool> native = std::async(std::launch::async, [&] {
            Timing::Scope nativeTiming("gpu.native");
            return device->impl_->CreateNative(nativeMessage);
        });
        {
            Timing::Scope vulkanTiming("gpu.vulkan");
            made = device->impl_->CreateVulkan(message);
        }
        if (!native.get()) made = false, message = nativeMessage;
    }
    if (!made) {
        if (error != nullptr) *error = message;
        return nullptr;
    }
    return device;
}

// A device takes some 160 ms to make, and making one rewrites volk's global table under the windows that draw meanwhile.
//@own: one device for the process's windows
std::shared_ptr<GpuDevice> GpuDevice::Shared(std::string* error) {
    static std::mutex mutex;
    static std::weak_ptr<GpuDevice> shared;
    std::lock_guard<std::mutex> lock(mutex);
    if (std::shared_ptr<GpuDevice> held = shared.lock(); held && !held->Lost()) return held;
    std::shared_ptr<GpuDevice> made = Create(nullptr, error);
    shared = made;
    return made;
}

//@own: accessor
VkInstance GpuDevice::Instance() const { return impl_->instance; }
//@own: accessor
VkPhysicalDevice GpuDevice::Physical() const { return impl_->physical; }
//@own: accessor
VkDevice GpuDevice::Device() const { return impl_->device; }
//@own: accessor
VkQueue GpuDevice::Queue() const { return impl_->queue; }
//@own: accessor
uint32_t GpuDevice::QueueFamily() const { return impl_->family; }
//@own: accessor
uint32_t GpuDevice::ApiVersion() const { return impl_->apiVersion; }
//@own: accessor
bool GpuDevice::HasLocalRead() const { return impl_->localRead; }
//@own: accessor
bool GpuDevice::Lost() const { return impl_->refused || impl_->Lost(); }
//@own: a submit to the queue under the device's lock
VkResult GpuDevice::Submit(const VkSubmitInfo2& submit, VkFence fence) const {
    std::lock_guard<std::mutex> lock(impl_->queueLock);
    const VkResult answer = vkQueueSubmit2(impl_->queue, 1, &submit, fence);
    if (answer == VK_ERROR_DEVICE_LOST) impl_->refused = true;
    return answer;
}
//@own: a present on the queue under the device's lock
VkResult GpuDevice::Present(const VkPresentInfoKHR& present) const {
    std::lock_guard<std::mutex> lock(impl_->queueLock);
    return vkQueuePresentKHR(impl_->queue, &present);
}
//@own: the queue's work waited for under the device's lock
VkResult GpuDevice::WaitIdle() const {
    std::lock_guard<std::mutex> lock(impl_->queueLock);
    return vkQueueWaitIdle(impl_->queue);
}
//@own: accessor
std::string GpuDevice::Name() const { return impl_->name; }
//@own: accessor
VkPipelineCache GpuDevice::PipelineCache() const { return impl_->cache; }
//@own: accessor
PipelineCacheIdentity GpuDevice::CacheIdentity() const { return impl_->identity; }
//@own: accessor
std::size_t GpuDevice::PipelineCacheLoadedBytes() const { return impl_->loadedBytes; }
//@own: the pipeline cache written now
bool GpuDevice::SavePipelineCache(std::string* error) { return impl_->SaveCache(error); }
//@own: the pipeline cache written half a second after the last request
void GpuDevice::RequestPipelineCacheSave() { impl_->RequestSave(); }
//@own: the Vulkan memory type for a requirement
uint32_t GpuDevice::MemoryType(uint32_t bits, VkMemoryPropertyFlags want, bool required) const {
    VkPhysicalDeviceMemoryProperties properties;
    vkGetPhysicalDeviceMemoryProperties(impl_->physical, &properties);
    for (uint32_t i = 0; i < properties.memoryTypeCount; ++i) {
        if ((bits & (1u << i)) && (properties.memoryTypes[i].propertyFlags & want) == want) return i;
    }
    if (!required) {
        for (uint32_t i = 0; i < properties.memoryTypeCount; ++i) {
            if (bits & (1u << i)) return i;
        }
    }
    return UINT32_MAX;
}

//@own: validation message counts
ValidationCounts GetValidationCounts() {
    return {g_validationErrors.load(), g_validationWarnings.load()};
}

} // namespace Glassier::Platform
