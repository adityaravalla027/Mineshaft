#pragma once

#include "mineshaft/core/types.hpp"
#include "mineshaft/game/inventory.hpp"

#include <cstdint>

namespace mineshaft::game {

enum class MiningToolTier : std::uint8_t {
    Hand = 0U,
    Wood = 1U,
    Stone = 2U,
    Iron = 3U,
    Diamond = 4U,
    Netherite = 5U,
    // Gold/wood and copper/stone share mining levels while retaining their own speed.
    Gold = 1U,
    Copper = 2U,
};

struct MiningTool final {
    MiningToolTier tier{MiningToolTier::Hand};
    float speed{1.0F};
};

struct MiningTarget final {
    std::int64_t x{};
    std::int32_t y{};
    std::int64_t z{};
    BlockStateId state{};
    friend constexpr bool operator==(const MiningTarget&, const MiningTarget&) noexcept = default;
};

struct MiningSnapshot final {
    bool active{};
    MiningTarget target{};
    float progress{};
    bool harvestable{};
    std::uint8_t damage_stage{};
};

enum class MiningEvent : std::uint8_t {
    Inactive = 0U,
    Progressing = 1U,
    BlockBroken = 2U,
    Unbreakable = 3U,
};

// Deterministic block-breaking progress. The caller supplies the current
// raycast target each frame; changing target or releasing the mining control
// clears progress. Progress is transient and intentionally not save-persisted.
class MiningController final {
public:
    [[nodiscard]] MiningEvent update(bool held, bool target_valid,
                                     MiningTarget target, MiningTool tool,
                                     double delta_seconds) noexcept;
    void reset() noexcept;
    [[nodiscard]] const MiningSnapshot& snapshot() const noexcept { return snapshot_; }

private:
    MiningSnapshot snapshot_{};
};

[[nodiscard]] MiningTool mining_tool_for_item(ItemId item) noexcept;

[[nodiscard]] bool mining_profile(BlockStateId state, float& hardness,
                                  MiningToolTier& minimum_tier,
                                  bool& requires_tool) noexcept;

} // namespace mineshaft::game
