export module airship.gfx:device;

import std;
import vulkan;
import :retire;

// Not exported: visible to the other files of this module only.
namespace airship::gfx {

// Destroys the device's GPU memory allocator. The allocator's real type belongs
// to a third-party library that only memory.cpp includes, so here it is an
// untyped pointer, and this is how the Device still cleans it up on time.
struct AllocatorDeleter {
  void operator()(void *allocator) const noexcept;
};

} // namespace airship::gfx

export namespace airship::gfx {

// Thrown when Vulkan refuses a request.
class Error : public std::runtime_error {
public:
  using std::runtime_error::runtime_error;
};

// Thrown when the machine lacks something the request needs: a Vulkan driver, a
// GPU capable of running the game, or the validation layers when they were
// required. The message says which, in words fit to show a player.
class Unavailable : public Error {
public:
  using Error::Error;
};

// The validation layers are a debugging aid that checks every Vulkan call against
// the specification. They are installed separately from the GPU driver, so they
// may not be present on a player's machine.
enum class Validation {
  Off,
  // Use the layers if they are installed, carry on without them otherwise.
  IfAvailable,
  // Fail if the layers are not installed. For tests and CI.
  Required,
};

// How the device gets a window to draw to, without this module knowing which
// windowing library made the window. airship.platform's Window provides both parts.
struct SurfaceSource {
  // The Vulkan instance extensions the windowing system needs.
  std::vector<std::string> instance_extensions;
  // Given the VkInstance, returns a VkSurfaceKHR for the window. Both are passed
  // as untyped pointers. The device takes ownership of the surface.
  std::function<void *(void *instance)> create;
};

struct DeviceOptions {
  std::string application_name = "Airship Delivery";
  Validation validation = Validation::IfAvailable;
  // Set this to draw to a window. Without it the device can only render off screen.
  std::optional<SurfaceSource> surface = std::nullopt;
  // Whether to switch ray queries on where the GPU has them (see
  // Device::traces_rays). Off is for seeing, on a GPU that has them, what
  // the game does on one that has not.
  bool trace_rays = true;
};

enum class DeviceKind { Discrete, Integrated, Virtual, Software, Other };

struct DeviceInfo {
  std::string name;
  DeviceKind kind = DeviceKind::Other;
  // The Vulkan version the GPU's driver supports, such as "1.4.312".
  std::string api_version;
  bool validation_enabled = false;
  // Whether the driver can say when it has finished showing a frame (see
  // Device::present_fences).
  bool present_fences = false;
  // Whether a shader can ask what a line through the scene meets (see
  // Device::traces_rays).
  bool traces_rays = false;
};

// The connection to one GPU. It loads Vulkan, picks the most capable GPU that
// meets the game's requirements, and opens it. Everything else in this module
// will be created from a Device and must be destroyed before it.
//
// docs/notes/vulkan.md explains the Vulkan terms used here.
class Device {
public:
  explicit Device(const DeviceOptions &options = {});
  // Waits for the GPU to finish, then destroys whatever was retired and is
  // still waiting.
  ~Device();

  // The validation callback holds a pointer into this object, so it stays put.
  Device(const Device &) = delete;
  Device &operator=(const Device &) = delete;

  [[nodiscard]] const DeviceInfo &info() const { return m_info; }

  // How many warnings and errors the validation layers have reported so far.
  // A correct program keeps this at zero.
  [[nodiscard]] std::uint64_t validation_message_count() const { return m_validation_messages; }

  // Whether showing a frame ("presenting" it) can be given a fence, signalled
  // once the work that the present queued is done. Only then is it known for
  // certain that a replaced swapchain and its semaphores are no longer in use
  // and may be destroyed; a frame's own fence speaks for the drawing only.
  //
  // It is an extension, VK_EXT_swapchain_maintenance1, which most current
  // desktop drivers have and which is switched on when it is there. Without
  // it the swapchain falls back to waiting for the GPU (Swapchain::recreate).
  [[nodiscard]] bool present_fences() const { return m_info.present_fences; }

  // Whether a shader can follow a line through the scene and be told what it
  // meets first: a "ray query" (docs/notes/vulkan.md, "Following rays").
  // Graphics cards have had the hardware for it since 2018 or so (Nvidia's
  // RTX 20 series, AMD's RX 6000, Intel's Arc), and it is a group of
  // extensions that is switched on when it is there. Nothing may rely on
  // it: whatever uses it has another way for the GPUs without.
  [[nodiscard]] bool traces_rays() const { return m_info.traces_rays; }

  // The Vulkan handles, for the rest of airship.gfx. Code outside this module has
  // no use for them. The surface is empty unless the device was given a window.
  [[nodiscard]] const vk::raii::PhysicalDevice &physical_device() const {
    return m_physical_device;
  }
  [[nodiscard]] const vk::raii::Device &handle() const { return m_device; }
  [[nodiscard]] const vk::raii::SurfaceKHR &surface() const { return m_surface; }
  [[nodiscard]] const vk::raii::Queue &queue() const { return m_queue; }
  [[nodiscard]] std::uint32_t queue_family() const { return m_queue_family; }
  [[nodiscard]] const vk::raii::Instance &instance() const { return m_instance; }
  // The Vulkan version the instance was created for, in Vulkan's packed form.
  [[nodiscard]] std::uint32_t api_version() const;
  // The GPU memory allocator, for memory.cpp, which knows its real type.
  [[nodiscard]] void *allocator() const { return m_allocator.get(); }

  // Where GPU objects go to be destroyed once no frame in flight can still be
  // using them (see retire.cppm). An object made from this device hands itself
  // over here when it is done with; the Renderer says when frames are
  // submitted and finished. Without a renderer, as in the tests, nothing is
  // ever in flight: flush() then destroys what is waiting.
  //
  // Like the allocator, it is reached through a const Device, because every
  // object keeps one and retiring something does not change the device.
  [[nodiscard]] DeletionQueue &retired() const { return m_retired; }

private:
  // The validation callback writes to this counter, and Vulkan can call it while
  // the handles below are being destroyed, for example to report an object that
  // was never released. Declaring the counter first makes it the last member to
  // be destroyed, so it is still alive for those calls.
  std::atomic<std::uint64_t> m_validation_messages = 0;

  // These are vk::raii handles: each destroys its Vulkan object in its destructor.
  // Members are destroyed in reverse order of declaration, which is the order
  // Vulkan requires: the device before the instance, the instance before the loader.
  // The ones built with nullptr start empty and are filled in by the constructor.
  vk::raii::Context m_context;
  vk::raii::Instance m_instance{nullptr};
  vk::raii::DebugUtilsMessengerEXT m_messenger{nullptr};
  // Vulkan's view of the window. Empty unless the device was given one.
  vk::raii::SurfaceKHR m_surface{nullptr};
  vk::raii::PhysicalDevice m_physical_device{nullptr};
  vk::raii::Device m_device{nullptr};
  vk::raii::Queue m_queue{nullptr};
  std::uint32_t m_queue_family = 0;
  // Hands out GPU memory for buffers (see memory.cppm). Declared after the
  // device because it must be destroyed before it.
  std::unique_ptr<void, AllocatorDeleter> m_allocator;
  // Declared after the allocator, so that what is still waiting is destroyed
  // before the allocator its memory came from.
  mutable DeletionQueue m_retired;

  DeviceInfo m_info;
};

} // namespace airship::gfx

// Not exported: visible to the other files of this module only.
namespace airship::gfx {

// Call this from inside a `catch (...)` block. It rethrows the exception being
// handled, turning Vulkan-Hpp's exception types into airship::gfx::Error so that
// code outside this module never needs to know Vulkan's. `action` completes the
// sentence "Vulkan failed while ...".
[[noreturn]] void rethrow_as_gfx_error(std::string_view action);

// The format of the depth image: one 32-bit float per pixel. Depth is reversed
// (docs/notes/maths.md), and it is floats that make that worthwhile. A GPU that
// cannot draw to this format is rejected when the device is chosen.
inline constexpr vk::Format depth_format = vk::Format::eD32Sfloat;

// The format of the image the scene is drawn to before it is brought to the
// window: a 16-bit float each for red, green, blue and alpha. A window's
// image keeps 8 bits a colour and nothing brighter than 1; this keeps light
// in its real range ("high dynamic range", HDR), up to some 65,000, with
// about three decimal digits of precision at every brightness. Every Vulkan
// GPU can draw to it and read it back in a shader.
inline constexpr vk::Format scene_colour_format = vk::Format::eR16G16B16A16Sfloat;

// Sets up the GPU memory allocator for a device. Defined in memory.cpp.
[[nodiscard]] void *create_allocator(const vk::raii::Instance &instance,
                                     const vk::raii::PhysicalDevice &gpu,
                                     const vk::raii::Device &device, std::uint32_t api_version,
                                     bool buffer_addresses);

} // namespace airship::gfx
