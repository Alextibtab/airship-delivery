module airship.gfx;

import std;
import vulkan;

namespace airship::gfx {

namespace {

constexpr const char *validation_layer = "VK_LAYER_KHRONOS_validation";

// The game is written against Vulkan 1.4. Current drivers provide it for GPUs
// going back roughly a decade.
constexpr std::uint32_t required_api_version = vk::ApiVersion14;

std::string version_string(std::uint32_t version) {
  return std::format("{}.{}.{}", vk::apiVersionMajor(version), vk::apiVersionMinor(version),
                     vk::apiVersionPatch(version));
}

vk::raii::Context load_vulkan() {
  try {
    return vk::raii::Context{};
  } catch (const std::exception &error) {
    throw Unavailable{std::format(
        "Vulkan is not available on this system. Install a current graphics driver. ({})",
        error.what())};
  }
}

// Called by the validation layers for each problem they find.
vk::Bool32 on_validation_message(vk::DebugUtilsMessageSeverityFlagBitsEXT severity,
                                 vk::DebugUtilsMessageTypeFlagsEXT,
                                 const vk::DebugUtilsMessengerCallbackDataEXT *data, void *user) {
  auto &count = *static_cast<std::atomic<std::uint64_t> *>(user);
  ++count;
  std::println(std::cerr, "[vulkan {}] {}", vk::to_string(severity), data->pMessage);
  // False tells Vulkan to carry on with the call that triggered the message.
  return vk::False;
}

bool has_validation_layer(const vk::raii::Context &context) {
  return std::ranges::any_of(context.enumerateInstanceLayerProperties(), [](const auto &layer) {
    return std::string_view{layer.layerName.data()} == validation_layer;
  });
}

DeviceKind kind_of(vk::PhysicalDeviceType type) {
  switch (type) {
  case vk::PhysicalDeviceType::eDiscreteGpu:
    return DeviceKind::Discrete;
  case vk::PhysicalDeviceType::eIntegratedGpu:
    return DeviceKind::Integrated;
  case vk::PhysicalDeviceType::eVirtualGpu:
    return DeviceKind::Virtual;
  case vk::PhysicalDeviceType::eCpu:
    return DeviceKind::Software;
  default:
    return DeviceKind::Other;
  }
}

// Higher is better. A dedicated graphics card beats a processor's built-in
// graphics, which beats a software renderer.
int preference(DeviceKind kind) {
  switch (kind) {
  case DeviceKind::Discrete:
    return 4;
  case DeviceKind::Integrated:
    return 3;
  case DeviceKind::Virtual:
    return 2;
  case DeviceKind::Software:
    return 1;
  case DeviceKind::Other:
    return 0;
  }
  return 0;
}

// The index of a queue family that can run both drawing commands and compute
// shaders and, when there is a surface, show the result on it. A queue is the
// channel through which commands are submitted to the GPU, and a family is a
// group of queues that can do the same things. The game submits everything to
// one queue, so that one has to do it all. A family that draws need not run
// compute shaders, so both are asked about. Vulkan promises that where
// anything draws there is a family that does both, but not on which GPU, nor
// that it can show images in this window.
std::optional<std::uint32_t> shared_queue_family(const vk::raii::PhysicalDevice &gpu,
                                                 const vk::raii::SurfaceKHR &surface) {
  const auto families = gpu.getQueueFamilyProperties();
  for (std::uint32_t index = 0; index < families.size(); ++index) {
    const bool draws{families[index].queueFlags & vk::QueueFlagBits::eGraphics};
    const bool computes{families[index].queueFlags & vk::QueueFlagBits::eCompute};
    const bool presents = *surface == nullptr || gpu.getSurfaceSupportKHR(index, *surface);
    if (draws && computes && presents) {
      return index;
    }
  }
  return std::nullopt;
}

bool has_extension(const vk::raii::PhysicalDevice &gpu, std::string_view name) {
  return std::ranges::any_of(gpu.enumerateDeviceExtensionProperties(),
                             [name](const auto &extension) {
                               return std::string_view{extension.extensionName.data()} == name;
                             });
}

// Why a GPU cannot run the game, or nothing if it can. Checking the version
// covers three of the features switched on below: every Vulkan 1.3 or later
// driver must provide dynamic rendering, synchronization2 and maintenance4.
// Shader draw parameters and the depth format are optional in every version and
// are asked about.
std::optional<std::string> reason_unsuitable(const vk::raii::PhysicalDevice &gpu,
                                             const vk::raii::SurfaceKHR &surface) {
  const auto properties = gpu.getProperties();
  if (properties.apiVersion < required_api_version) {
    return std::format("supports only Vulkan {}", version_string(properties.apiVersion));
  }
  // Features are reported in a chain of structs, one per Vulkan version. The
  // template arguments name the ones wanted, and get<> picks one out.
  const auto features =
      gpu.getFeatures2<vk::PhysicalDeviceFeatures2, vk::PhysicalDeviceVulkan11Features>();
  if (!features.get<vk::PhysicalDeviceVulkan11Features>().shaderDrawParameters) {
    return "cannot run the game's shaders (it lacks shader draw parameters)";
  }
  if (!features.get<vk::PhysicalDeviceFeatures2>().features.samplerAnisotropy) {
    return "cannot keep textures sharp at an angle (it lacks anisotropic filtering)";
  }
  const auto depth = gpu.getFormatProperties(depth_format).optimalTilingFeatures;
  if (!(depth & vk::FormatFeatureFlagBits::eDepthStencilAttachment)) {
    return "cannot use 32-bit floating point depth";
  }
  // The sun's map is a depth image that a shader reads, through a sampler
  // that compares. A depth format a shader can read at all can be read that
  // way: Vulkan has required it since 1.3 ("Depth Comparison Format
  // Support"). The feature for blending between pixels is not asked for. It
  // is about blending the values read, and a sampler that compares blends
  // its answers, which a GPU may do with or without that feature.
  if (!(depth & vk::FormatFeatureFlagBits::eSampledImage)) {
    return "cannot read depth images in a shader, which shadows need";
  }
  const bool windowed = *surface != nullptr;
  if (windowed && !has_extension(gpu, vk::KHRSwapchainExtensionName)) {
    return "cannot show images in a window";
  }
  if (!shared_queue_family(gpu, surface)) {
    return windowed ? "has no queue that can draw to this window and run compute shaders"
                    : "has no queue that can both draw and run compute shaders";
  }
  return std::nullopt;
}

} // namespace

Device::~Device() {
  try {
    m_device.waitIdle();
  } catch (...) { // NOLINT(bugprone-empty-catch)
    // Only fails if the GPU itself has failed, and a destructor must not throw.
  }
  m_retired.flush();
}

std::uint32_t Device::api_version() const {
  return required_api_version;
}

void rethrow_as_gfx_error(std::string_view action) {
  // A bare `throw` rethrows the exception the caller is handling, which lets the
  // translation be written once here instead of at every call into Vulkan.
  try {
    throw;
  } catch (const Error &) {
    throw;
  } catch (const vk::SystemError &error) {
    throw Error{std::format("Vulkan failed while {}: {}", action, error.what())};
  }
}

Device::Device(const DeviceOptions &options) try : m_context{load_vulkan()} {
  if (m_context.enumerateInstanceVersion() < required_api_version) {
    throw Unavailable{std::format("Vulkan {} is required, but this system provides {}. "
                                  "Install a current graphics driver.",
                                  version_string(required_api_version),
                                  version_string(m_context.enumerateInstanceVersion()))};
  }

  const bool validation_available = has_validation_layer(m_context);
  if (options.validation == Validation::Required && !validation_available) {
    throw Unavailable{"The Vulkan validation layers were required but are not installed."};
  }
  const bool validation = options.validation != Validation::Off && validation_available;

  // The instance is the program's connection to the Vulkan loader.
  std::vector<const char *> layers;
  std::vector<const char *> extensions;
  if (validation) {
    layers.push_back(validation_layer);
    extensions.push_back(vk::EXTDebugUtilsExtensionName);
  }
  // Present fences (Device::present_fences) are a device extension that needs
  // these two instance extensions switched on first. All three are optional.
  bool surface_maintenance = false;
  if (options.surface) {
    for (const std::string &name : options.surface->instance_extensions) {
      extensions.push_back(name.c_str());
    }
    const auto offered = m_context.enumerateInstanceExtensionProperties();
    const auto has = [&offered](std::string_view name) {
      return std::ranges::any_of(offered, [name](const auto &extension) {
        return std::string_view{extension.extensionName.data()} == name;
      });
    };
    if (has(vk::KHRGetSurfaceCapabilities2ExtensionName) &&
        has(vk::EXTSurfaceMaintenance1ExtensionName)) {
      surface_maintenance = true;
      for (const char *name :
           {vk::KHRGetSurfaceCapabilities2ExtensionName, vk::EXTSurfaceMaintenance1ExtensionName}) {
        // The window may have asked for one of them already.
        const bool listed = std::ranges::any_of(
            extensions, [name](const char *other) { return std::string_view{other} == name; });
        if (!listed) {
          extensions.push_back(name);
        }
      }
    }
  }
  const vk::ApplicationInfo application{
      .pApplicationName = options.application_name.c_str(),
      .apiVersion = required_api_version,
  };
  m_instance = vk::raii::Instance{
      m_context, vk::InstanceCreateInfo{
                     .pApplicationInfo = &application,
                     .enabledLayerCount = static_cast<std::uint32_t>(layers.size()),
                     .ppEnabledLayerNames = layers.data(),
                     .enabledExtensionCount = static_cast<std::uint32_t>(extensions.size()),
                     .ppEnabledExtensionNames = extensions.data(),
                 }};

  if (validation) {
    m_messenger = vk::raii::DebugUtilsMessengerEXT{
        m_instance, vk::DebugUtilsMessengerCreateInfoEXT{
                        .messageSeverity = vk::DebugUtilsMessageSeverityFlagBitsEXT::eWarning |
                                           vk::DebugUtilsMessageSeverityFlagBitsEXT::eError,
                        .messageType = vk::DebugUtilsMessageTypeFlagBitsEXT::eGeneral |
                                       vk::DebugUtilsMessageTypeFlagBitsEXT::eValidation |
                                       vk::DebugUtilsMessageTypeFlagBitsEXT::ePerformance,
                        .pfnUserCallback = &on_validation_message,
                        .pUserData = &m_validation_messages,
                    }};
  }

  if (options.surface) {
    // A surface is Vulkan's view of the window. It has to exist before a GPU is
    // chosen, because not every GPU can necessarily show images on it.
    void *const surface = options.surface->create(static_cast<vk::Instance::CType>(*m_instance));
    if (surface == nullptr) {
      throw Error{"The window did not provide a Vulkan surface."};
    }
    m_surface = vk::raii::SurfaceKHR{m_instance, static_cast<vk::SurfaceKHR::CType>(surface)};
  }

  // Pick the best GPU that can run the game, remembering why the others cannot.
  std::string rejected;
  int best = -1;
  for (auto &gpu : m_instance.enumeratePhysicalDevices()) {
    const auto properties = gpu.getProperties();
    if (const auto reason = reason_unsuitable(gpu, m_surface)) {
      rejected += std::format("\n  {}: {}", properties.deviceName.data(), *reason);
      continue;
    }
    const DeviceKind kind = kind_of(properties.deviceType);
    if (preference(kind) > best) {
      best = preference(kind);
      m_physical_device = std::move(gpu);
      m_info = DeviceInfo{
          .name = properties.deviceName.data(),
          .kind = kind,
          .api_version = version_string(properties.apiVersion),
          .validation_enabled = validation,
      };
    }
  }
  if (best < 0) {
    throw Unavailable{std::format("No GPU on this system can run the game.{}",
                                  rejected.empty() ? " No Vulkan GPU was found." : rejected)};
  }

  // Open the GPU with one queue and the features the renderer is built
  // on: dynamic rendering (drawing without render pass objects), the simpler
  // synchronisation interface, and shader draw parameters, which the code the
  // Slang compiler produces relies on. maintenance4 is for the memory allocator:
  // it is told this is Vulkan 1.4, and from 1.3 it may ask what memory a buffer
  // would need before the buffer exists, which is part of that feature.
  const auto queue_family = shared_queue_family(m_physical_device, m_surface);
  if (!queue_family) {
    // The GPU was chosen for having one, so this would be a fault of ours.
    throw Error{"The chosen GPU has no queue that can draw and run compute shaders."};
  }
  m_queue_family = *queue_family;
  const float priority = 1.0F;
  const vk::DeviceQueueCreateInfo queue{
      .queueFamilyIndex = m_queue_family,
      .queueCount = 1,
      .pQueuePriorities = &priority,
  };
  // The swapchain, which shows images in a window, is an extension: Vulkan can
  // also run on machines with no display at all.
  std::vector<const char *> device_extensions;
  if (options.surface) {
    device_extensions.push_back(vk::KHRSwapchainExtensionName);
  }
  // Present fences, if this GPU has them. An extension's feature may only be
  // asked about when the extension is offered, so that is checked first.
  if (surface_maintenance &&
      has_extension(m_physical_device, vk::EXTSwapchainMaintenance1ExtensionName)) {
    const auto features =
        m_physical_device.getFeatures2<vk::PhysicalDeviceFeatures2,
                                       vk::PhysicalDeviceSwapchainMaintenance1FeaturesEXT>();
    m_info.present_fences =
        features.get<vk::PhysicalDeviceSwapchainMaintenance1FeaturesEXT>().swapchainMaintenance1 ==
        vk::True;
  }
  if (m_info.present_fences) {
    device_extensions.push_back(vk::EXTSwapchainMaintenance1ExtensionName);
  }
  // Ray queries, if this GPU has them and they were not turned down
  // (Device::traces_rays). Three extensions, and a feature of each of two of
  // them and one of Vulkan 1.2's, all or none: a query is asked of an
  // "acceleration structure", the scene sorted for searching; building one
  // is described by the addresses its triangles are kept at on the GPU
  // (bufferDeviceAddress); and the extension for building them names a third
  // extension as needed, though nothing of it is used here.
  const std::array ray_extensions{vk::KHRAccelerationStructureExtensionName,
                                  vk::KHRRayQueryExtensionName,
                                  vk::KHRDeferredHostOperationsExtensionName};
  if (options.trace_rays && std::ranges::all_of(ray_extensions, [&](const char *name) {
        return has_extension(m_physical_device, name);
      })) {
    const auto features =
        m_physical_device
            .getFeatures2<vk::PhysicalDeviceFeatures2, vk::PhysicalDeviceVulkan12Features,
                          vk::PhysicalDeviceAccelerationStructureFeaturesKHR,
                          vk::PhysicalDeviceRayQueryFeaturesKHR>();
    m_info.traces_rays =
        features.get<vk::PhysicalDeviceVulkan12Features>().bufferDeviceAddress == vk::True &&
        features.get<vk::PhysicalDeviceAccelerationStructureFeaturesKHR>().accelerationStructure ==
            vk::True &&
        features.get<vk::PhysicalDeviceRayQueryFeaturesKHR>().rayQuery == vk::True;
  }
  if (m_info.traces_rays) {
    device_extensions.insert(device_extensions.end(), ray_extensions.begin(), ray_extensions.end());
  }
  vk::StructureChain<
      vk::DeviceCreateInfo, vk::PhysicalDeviceFeatures2, vk::PhysicalDeviceVulkan11Features,
      vk::PhysicalDeviceVulkan12Features, vk::PhysicalDeviceVulkan13Features,
      vk::PhysicalDeviceSwapchainMaintenance1FeaturesEXT,
      vk::PhysicalDeviceAccelerationStructureFeaturesKHR, vk::PhysicalDeviceRayQueryFeaturesKHR>
      create{
          vk::DeviceCreateInfo{
              .queueCreateInfoCount = 1,
              .pQueueCreateInfos = &queue,
              .enabledExtensionCount = static_cast<std::uint32_t>(device_extensions.size()),
              .ppEnabledExtensionNames = device_extensions.data(),
          },
          vk::PhysicalDeviceFeatures2{.features = {.samplerAnisotropy = vk::True}},
          vk::PhysicalDeviceVulkan11Features{.shaderDrawParameters = vk::True},
          vk::PhysicalDeviceVulkan12Features{.bufferDeviceAddress = vk::True},
          vk::PhysicalDeviceVulkan13Features{
              .synchronization2 = vk::True, .dynamicRendering = vk::True, .maintenance4 = vk::True},
          vk::PhysicalDeviceSwapchainMaintenance1FeaturesEXT{.swapchainMaintenance1 = vk::True},
          vk::PhysicalDeviceAccelerationStructureFeaturesKHR{.accelerationStructure = vk::True},
          vk::PhysicalDeviceRayQueryFeaturesKHR{.rayQuery = vk::True},
  };
  if (!m_info.present_fences) {
    // A feature of an extension that is not switched on must not be asked for.
    // Unlinking takes that one structure out of the chain handed to Vulkan.
    create.unlink<vk::PhysicalDeviceSwapchainMaintenance1FeaturesEXT>();
  }
  if (!m_info.traces_rays) {
    create.unlink<vk::PhysicalDeviceVulkan12Features>();
    create.unlink<vk::PhysicalDeviceAccelerationStructureFeaturesKHR>();
    create.unlink<vk::PhysicalDeviceRayQueryFeaturesKHR>();
  }
  m_device = vk::raii::Device{m_physical_device, create.get<vk::DeviceCreateInfo>()};
  m_queue = vk::raii::Queue{m_device, m_queue_family, 0};
  m_allocator.reset(create_allocator(m_instance, m_physical_device, m_device, required_api_version,
                                     m_info.traces_rays));
} catch (const vk::IncompatibleDriverError &) {
  // The Vulkan loader is installed, but no driver is.
  throw Unavailable{"No Vulkan driver is installed. Install a current graphics driver."};
} catch (const vk::SystemError &error) {
  // Vulkan-Hpp turns Vulkan's error codes into exceptions. They are rethrown as
  // our own type so that code outside this module never needs to know Vulkan's.
  // (This "function try block" covers the whole constructor, members included.)
  throw Error{std::format("Vulkan failed while opening the GPU: {}", error.what())};
}

} // namespace airship::gfx
