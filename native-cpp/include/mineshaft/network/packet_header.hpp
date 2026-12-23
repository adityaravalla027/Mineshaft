#pragma once

#include <array>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <type_traits>

namespace mineshaft::network {

inline constexpr std::uint16_t kPacketMagic = 0x4D53U; // "SM" in little-endian byte order
inline constexpr std::uint8_t kProtocolVersion = 1U;

#pragma pack(push, 1)
struct PacketHeader final {
    std::uint16_t magic{kPacketMagic};
    std::uint8_t protocol_version{kProtocolVersion};
    std::uint8_t channel{};
    std::uint8_t flags{};
    std::uint8_t header_bytes{24U};
    std::uint16_t packet_id{};
    std::uint32_t sequence{};
    std::uint32_t acknowledgement{};
    std::uint32_t payload_bytes{};
    std::uint32_t server_tick_low{};
};
#pragma pack(pop)

static_assert(std::endian::native == std::endian::little, "wire v1 requires a little-endian host");
static_assert(sizeof(PacketHeader) == 24U);
static_assert(alignof(PacketHeader) == 1U);
static_assert(offsetof(PacketHeader, magic) == 0U);
static_assert(offsetof(PacketHeader, protocol_version) == 2U);
static_assert(offsetof(PacketHeader, channel) == 3U);
static_assert(offsetof(PacketHeader, flags) == 4U);
static_assert(offsetof(PacketHeader, header_bytes) == 5U);
static_assert(offsetof(PacketHeader, packet_id) == 6U);
static_assert(offsetof(PacketHeader, sequence) == 8U);
static_assert(offsetof(PacketHeader, acknowledgement) == 12U);
static_assert(offsetof(PacketHeader, payload_bytes) == 16U);
static_assert(offsetof(PacketHeader, server_tick_low) == 20U);
static_assert(std::is_trivially_copyable_v<PacketHeader>);

} // namespace mineshaft::network
