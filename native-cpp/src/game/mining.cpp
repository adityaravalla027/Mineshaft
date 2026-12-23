#include "mineshaft/game/mining.hpp"
#include "mineshaft/game/block_registry.hpp"

#include <algorithm>
#include <cmath>

namespace mineshaft::game {

MiningTool mining_tool_for_item(ItemId item) noexcept {
    switch (item) {
    case ItemId::WoodenPickaxe: return {MiningToolTier::Wood, 2.0F};
    case ItemId::GoldPickaxe: return {MiningToolTier::Gold, 12.0F};
    case ItemId::StonePickaxe: return {MiningToolTier::Stone, 4.0F};
    case ItemId::CopperPickaxe: return {MiningToolTier::Copper, 5.0F};
    case ItemId::IronPickaxe: return {MiningToolTier::Iron, 6.0F};
    case ItemId::DiamondPickaxe: return {MiningToolTier::Diamond, 8.0F};
    case ItemId::NetheritePickaxe: return {MiningToolTier::Netherite, 9.0F};
    case ItemId::None:
    case ItemId::Stone:
    case ItemId::Dirt:
    case ItemId::Grass:
    case ItemId::Sand:
    case ItemId::Snow:
    case ItemId::Sandstone:
    case ItemId::Cobblestone:
    case ItemId::Snowball:
    default: return MiningTool{};
    }
}

bool mining_profile(BlockStateId state, float& hardness,
                    MiningToolTier& minimum_tier, bool& requires_tool) noexcept {
    const auto* definition = block_definition(state);
    if (definition == nullptr || !definition->mineable()) {
        hardness = -1.0F;
        minimum_tier = MiningToolTier::Hand;
        requires_tool = false;
        return false;
    }
    hardness = definition->hardness;
    minimum_tier = static_cast<MiningToolTier>(definition->minimum_tool_tier);
    requires_tool = definition->requires_tool;
    return true;
}

MiningEvent MiningController::update(bool held, bool target_valid,
                                    MiningTarget target, MiningTool tool,
                                    double delta_seconds) noexcept {
    if (!held || !target_valid || target.state == 0U) {
        reset();
        return MiningEvent::Inactive;
    }
    if (!std::isfinite(delta_seconds) || delta_seconds <= 0.0) {
        return snapshot_.active && snapshot_.target == target
            ? MiningEvent::Progressing : MiningEvent::Inactive;
    }
    if (!std::isfinite(tool.speed) || tool.speed <= 0.0F ||
        static_cast<std::uint8_t>(tool.tier) > static_cast<std::uint8_t>(MiningToolTier::Netherite)) {
        tool = MiningTool{};
    }

    float hardness = 0.0F;
    MiningToolTier minimum_tier = MiningToolTier::Hand;
    bool requires_tool = false;
    if (!mining_profile(target.state, hardness, minimum_tier, requires_tool) ||
        !std::isfinite(hardness) || hardness <= 0.0F) {
        reset();
        return MiningEvent::Unbreakable;
    }

    if (!snapshot_.active || snapshot_.target != target) {
        snapshot_ = MiningSnapshot{};
        snapshot_.active = true;
        snapshot_.target = target;
    }

    const bool meets_tier = static_cast<std::uint8_t>(tool.tier) >=
                            static_cast<std::uint8_t>(minimum_tier);
    snapshot_.harvestable = !requires_tool || meets_tier;
    const double divisor = requires_tool && !meets_tier ? 100.0 : 30.0;
    const double speed = static_cast<double>(tool.speed);
    const double break_seconds = static_cast<double>(hardness) * divisor / (speed * 20.0);
    const double dt = std::clamp(delta_seconds, 0.0, 0.25);
    const double increment = dt / std::max(break_seconds, 0.001);
    snapshot_.progress = static_cast<float>(std::clamp(
        static_cast<double>(snapshot_.progress) + increment, 0.0, 1.0));
    snapshot_.damage_stage = static_cast<std::uint8_t>(std::min(
        9, static_cast<int>(snapshot_.progress * 10.0F)));

    if (snapshot_.progress >= 1.0F) {
        snapshot_.damage_stage = 9U;
        return MiningEvent::BlockBroken;
    }
    return MiningEvent::Progressing;
}

void MiningController::reset() noexcept {
    snapshot_ = MiningSnapshot{};
}

} // namespace mineshaft::game
