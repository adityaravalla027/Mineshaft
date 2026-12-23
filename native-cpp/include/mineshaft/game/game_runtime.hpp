#pragma once

#include "mineshaft/generation/terrain_generator.hpp"
#include "mineshaft/game/survival.hpp"

#include <cstdint>
#include <vector>

namespace mineshaft::game {

struct GameInput final {
    float move_forward{}; // -1..1
    float move_strafe{};  // -1..1
    float look_yaw{};     // radians for this update
    float look_pitch{};   // radians for this update
    bool jump{};
    bool sprint{};
};

struct PlayerState final {
    double x{};
    double y{}; // feet position
    double z{};
    float yaw{};
    float pitch{};
    double vertical_velocity{};
    bool grounded{};
};

// Interleaved position + RGB vertex. Kept renderer-neutral so the same mesh can
// feed GLES, Vulkan, a desktop preview, or deterministic offline tests.
struct TerrainVertex final {
    float x{};
    float y{};
    float z{};
    float r{};
    float g{};
    float b{};
};

class GameRuntime final {
public:
    explicit GameRuntime(std::uint64_t world_seed);

    void update(const GameInput& input, double delta_seconds) noexcept;
    [[nodiscard]] const PlayerState& player() const noexcept { return player_; }
    [[nodiscard]] PlayerState& player_for_restore() noexcept { return player_; }
    [[nodiscard]] std::uint64_t world_seed() const noexcept { return world_seed_; }
    [[nodiscard]] const SurvivalState& survival() const noexcept { return survival_; }
    [[nodiscard]] SurvivalState& survival_for_restore() noexcept { return survival_; }
    void respawn() noexcept;
    [[nodiscard]] generation::TerrainSample sample(std::int64_t x, std::int64_t z) const noexcept;
    [[nodiscard]] double walkable_surface(double x, double z) const noexcept;
    [[nodiscard]] std::vector<TerrainVertex> build_terrain_mesh(
        std::int32_t center_x, std::int32_t center_z, std::uint32_t radius) const;

private:
    static void append_quad(std::vector<TerrainVertex>& output,
        const TerrainVertex& a, const TerrainVertex& b,
        const TerrainVertex& c, const TerrainVertex& d);

    std::uint64_t world_seed_{};
    generation::TerrainGenerator terrain_;
    PlayerState player_{};
    SurvivalState survival_{};
    double survival_time_remainder_{};
};

} // namespace mineshaft::game
