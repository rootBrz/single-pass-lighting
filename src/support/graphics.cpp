#include "support/graphics.hpp"

#include <d3d9.h>

#include <cstdint>

#include "support/log.hpp"

// DXVK's ID3D9VkInteropDevice (2.0 and later; d3d9_interfaces.h): its first method after IUnknown's. Not in the anonymous
// namespace: nothing here implements it, so the compiler would take the call for unreachable and drop it.
struct InteropDevice : IUnknown {
    virtual void STDMETHODCALLTYPE GetVulkanHandles(void** instance, void** physicalDevice, void** device) = 0;
};

namespace {

constexpr GUID kInteropDevice = {0x2EAA4B89, 0x0107, 0x4BDB, {0x87, 0xF7, 0x0F, 0x54, 0x1C, 0x49, 0x3C, 0xE0}};

// The start of VkPhysicalDeviceProperties; the whole is about 800 bytes.
struct VulkanProperties {
    uint32_t apiVersion, driverVersion, vendorId, deviceId, deviceType;
    char name[256];
    uint8_t rest[4096];
};

// The card's own name: DXVK reports every Intel card, and some others, as an AMD one by default (d3d9.hideIntelGpu).
bool VulkanCard(IDirect3DDevice9* device, VulkanProperties& card) {
    InteropDevice* interop = nullptr;
    if (FAILED(device->QueryInterface(kInteropDevice, reinterpret_cast<void**>(&interop))) || !interop)
        return false;
    void *instance = nullptr, *physicalDevice = nullptr, *logicalDevice = nullptr;
    interop->GetVulkanHandles(&instance, &physicalDevice, &logicalDevice);
    interop->Release();
    HMODULE vulkan = GetModuleHandleA("winevulkan.dll"); // DXVK's order: this one under Wine and Proton
    if (!vulkan)
        vulkan = GetModuleHandleA("vulkan-1.dll");
    using GetAddress = void*(WINAPI*)(void*, const char*);
    using GetProperties = void(WINAPI*)(void*, VulkanProperties*);
    auto* getAddress = reinterpret_cast<GetAddress>(
        reinterpret_cast<void*>(vulkan ? GetProcAddress(vulkan, "vkGetInstanceProcAddr") : nullptr));
    auto* getProperties = reinterpret_cast<GetProperties>(
        getAddress && instance ? getAddress(instance, "vkGetPhysicalDeviceProperties") : nullptr);
    if (!physicalDevice || !getProperties)
        return false;
    getProperties(physicalDevice, &card);
    return true;
}

} // namespace

void LogGraphics(void* d3dDevice) {
    auto* device = static_cast<IDirect3DDevice9*>(d3dDevice);
    D3DDEVICE_CREATION_PARAMETERS created = {};
    D3DADAPTER_IDENTIFIER9 adapter = {};
    IDirect3D9* direct3d = nullptr;
    device->GetCreationParameters(&created);
    if (SUCCEEDED(device->GetDirect3D(&direct3d)) && direct3d) {
        direct3d->GetAdapterIdentifier(created.AdapterOrdinal, 0, &adapter);
        direct3d->Release();
    }
    static VulkanProperties card;
    const uint64_t version = adapter.DriverVersion.QuadPart;
    if (version != INT64_MAX) { // what every DXVK version reports, and no real driver
        Log("Graphics: %s (%04X:%04X), driver %s %u.%u.%u.%u, DXVK: no\n", adapter.Description, adapter.VendorId,
            adapter.DeviceId, adapter.Driver, static_cast<unsigned>(version >> 48),
            static_cast<unsigned>(version >> 32 & 0xFFFF), static_cast<unsigned>(version >> 16 & 0xFFFF),
            static_cast<unsigned>(version & 0xFFFF));
    } else if (VulkanCard(device, card)) {
        Log("Graphics: %s (%04X:%04X), DXVK: yes, which reports it as %s\n", card.name, card.vendorId, card.deviceId,
            adapter.Description);
    } else {
        Log("Graphics: %s (%04X:%04X), DXVK: yes, which may hide the real card\n", adapter.Description,
            adapter.VendorId, adapter.DeviceId);
    }
    D3DCAPS9 caps = {};
    device->GetDeviceCaps(&caps);
    Log("Driver limits: %u instruction slots for ps_3_0, %u for vs_3_0\n", caps.MaxPixelShader30InstructionSlots,
        caps.MaxVertexShader30InstructionSlots);
}
