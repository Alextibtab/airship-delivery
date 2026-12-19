module airship.gfx;

import std;
import vulkan;

namespace airship::gfx {

PassTimer::PassTimer(const Device &device, std::uint32_t slots)
    : m_device{&device}, m_cleared(slots, false) {
  try {
    // A GPU that cannot time its work says so in two places: the length of a
    // tick for the device as a whole, and how many bits of a time each queue
    // family fills in. Either being nothing means no timing.
    const vk::PhysicalDeviceProperties properties = device.physical_device().getProperties();
    const auto families = device.physical_device().getQueueFamilyProperties();
    const std::uint32_t bits = families.at(device.queue_family()).timestampValidBits;
    if (bits == 0 || properties.limits.timestampPeriod <= 0.0F) {
      return;
    }
    m_pool = vk::raii::QueryPool{device.handle(), vk::QueryPoolCreateInfo{
                                                      .queryType = vk::QueryType::eTimestamp,
                                                      .queryCount = slots * stamps,
                                                  }};
    m_valid_mask = bits >= 64 ? ~std::uint64_t{0} : (std::uint64_t{1} << bits) - 1;
    m_period = static_cast<double>(properties.limits.timestampPeriod);
  } catch (const vk::SystemError &) {
    // The times are for looking at; a GPU that cannot spare the table draws
    // without them. m_period is still nothing, which is "not available".
    m_pool = vk::raii::QueryPool{nullptr};
  } catch (const std::bad_alloc &) {
    // Nor can a machine that cannot spare the memory to ask about it.
    m_pool = vk::raii::QueryPool{nullptr};
  }
}

void PassTimer::begin(const vk::raii::CommandBuffer &commands, std::uint32_t slot) {
  if (!available()) {
    return;
  }
  commands.resetQueryPool(*m_pool, slot * stamps, stamps);
  // Not to be read until these commands are known to have reached the GPU.
  m_cleared.at(slot) = false;
  // "None" as the stage: the time is written as soon as the GPU reaches this
  // point, before any of the frame's work has started.
  commands.writeTimestamp2(vk::PipelineStageFlagBits2::eNone, *m_pool, slot * stamps);
}

void PassTimer::end(const vk::raii::CommandBuffer &commands, std::uint32_t slot, Pass pass) {
  if (!available()) {
    return;
  }
  // "All commands" as the stage: the time is written once everything
  // recorded before it has finished, which is when the pass has.
  commands.writeTimestamp2(vk::PipelineStageFlagBits2::eAllCommands, *m_pool,
                           slot * stamps + 1 + static_cast<std::uint32_t>(pass));
}

void PassTimer::submitted(std::uint32_t slot) {
  if (available()) {
    m_cleared.at(slot) = true;
  }
}

std::optional<PassTimes> PassTimer::read(std::uint32_t slot) const {
  if (!available() || !m_cleared.at(slot)) {
    return std::nullopt;
  }
  // Read without waiting: "not ready" if any time is missing. Read into a
  // fixed array (getResult, not getResults, which allocates a list), so that
  // nothing here needs memory but Vulkan itself.
  std::array<std::uint64_t, stamps> ticks{};
  try {
    const auto [result, read] = m_pool.getResult<std::array<std::uint64_t, stamps>>(
        slot * stamps, stamps, sizeof(std::uint64_t), vk::QueryResultFlagBits::e64);
    if (result != vk::Result::eSuccess) {
      return std::nullopt;
    }
    ticks = read;
  } catch (const vk::OutOfHostMemoryError &) {
    // Times are for looking at: one that could not be read for want of
    // memory is skipped. Anything else, a lost device above all, is passed
    // on: and std::bad_alloc is not caught here, since it could stand for a
    // lost device whose error there was no memory to report.
    return std::nullopt;
  } catch (const vk::OutOfDeviceMemoryError &) {
    return std::nullopt;
  }
  const auto between = [&](std::size_t from, std::size_t to) {
    // Taken within the bits the GPU fills in, so that a clock that has gone
    // round past its top still gives the time between.
    const std::uint64_t elapsed = (ticks[to] - ticks[from]) & m_valid_mask;
    return static_cast<double>(elapsed) * m_period / 1.0e6;
  };
  PassTimes times;
  for (std::size_t pass = 0; pass < pass_count; ++pass) {
    times.passes[pass] = between(pass, pass + 1);
  }
  times.total = between(0, pass_count);
  return times;
}

} // namespace airship::gfx
