/* Lazy Vulkan loader shim for the single-EXE WhisperLive-vulkan build.
 *
 * ggml-vulkan resolves every Vulkan entry point through vulkan-hpp's dynamic
 * dispatcher, seeded from the one exported symbol vkGetInstanceProcAddr.
 * Linking vulkan-1.dll directly would make the EXE refuse to start on a PC
 * without a Vulkan driver.  This shim provides that one symbol, resolving it
 * with LoadLibrary at first use, so a missing vulkan-1.dll just means "no GPU
 * backend" and the app falls back to CPU. */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <vulkan/vulkan_core.h>

static HMODULE g_mod;
static int g_tried;

static void *wl_vk_sym(const char *name) {
    if (!g_tried) {
        g_mod = LoadLibraryExW(L"vulkan-1.dll", NULL, LOAD_LIBRARY_SEARCH_SYSTEM32);
        g_tried = 1;
    }
    return g_mod ? (void *)GetProcAddress(g_mod, name) : NULL;
}

VKAPI_ATTR PFN_vkVoidFunction VKAPI_CALL
vkGetInstanceProcAddr(VkInstance instance, const char *name) {
    PFN_vkGetInstanceProcAddr f = (PFN_vkGetInstanceProcAddr)wl_vk_sym("vkGetInstanceProcAddr");
    return f ? f(instance, name) : NULL;
}

/* A few core entry points ggml-vulkan references directly (not via the dispatcher).
 * They are only reached after an instance/device exists, i.e. after vulkan-1.dll loaded. */
VKAPI_ATTR PFN_vkVoidFunction VKAPI_CALL
vkGetDeviceProcAddr(VkDevice device, const char *name) {
    PFN_vkGetDeviceProcAddr f = (PFN_vkGetDeviceProcAddr)wl_vk_sym("vkGetDeviceProcAddr");
    return f ? f(device, name) : NULL;
}

VKAPI_ATTR void VKAPI_CALL
vkGetPhysicalDeviceFeatures2(VkPhysicalDevice pd, VkPhysicalDeviceFeatures2 *f2) {
    PFN_vkGetPhysicalDeviceFeatures2 f = (PFN_vkGetPhysicalDeviceFeatures2)wl_vk_sym("vkGetPhysicalDeviceFeatures2");
    if (f) f(pd, f2);
}

VKAPI_ATTR void VKAPI_CALL
vkCmdCopyBuffer(VkCommandBuffer cb, VkBuffer src, VkBuffer dst, uint32_t n, const VkBufferCopy *r) {
    PFN_vkCmdCopyBuffer f = (PFN_vkCmdCopyBuffer)wl_vk_sym("vkCmdCopyBuffer");
    if (f) f(cb, src, dst, n, r);
}
