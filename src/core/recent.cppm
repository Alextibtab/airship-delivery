export module airship.core:recent;

import std;

export namespace airship::core {

// The last `Count` numbers put in, oldest first: for a graph of the last few
// seconds of something that is measured every frame. Until `Count` have been
// put in, it holds as many as have been. Putting in another when it is full
// lets the oldest go.
//
// The numbers are kept in one block, written round and round, and handed out
// in order as a second block (`in_order`), which is what a graph wants.
template <typename T, std::size_t Count>
  requires(Count > 0)
class Recent {
public:
  void put(T value) {
    m_ring[m_next] = value;
    m_next = (m_next + 1) % Count;
    m_size = std::min(m_size + 1, Count);
  }

  [[nodiscard]] std::size_t size() const { return m_size; }

  // The numbers, oldest first.
  [[nodiscard]] std::span<const T> in_order() {
    // The oldest is where the next goes, once the block has been filled.
    const std::size_t oldest = m_size < Count ? 0 : m_next;
    for (std::size_t i = 0; i < m_size; ++i) {
      m_ordered[i] = m_ring[(oldest + i) % Count];
    }
    return std::span<const T>{m_ordered}.first(m_size);
  }

  // The largest of them, or T{} if there are none.
  [[nodiscard]] T largest() const {
    const auto kept = std::span<const T>{m_ring}.first(m_size);
    return kept.empty() ? T{} : std::ranges::max(kept);
  }

private:
  std::array<T, Count> m_ring{};
  std::array<T, Count> m_ordered{};
  std::size_t m_next = 0;
  std::size_t m_size = 0;
};

} // namespace airship::core
