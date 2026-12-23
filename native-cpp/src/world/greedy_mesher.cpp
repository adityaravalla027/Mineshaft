#include "mineshaft/world/greedy_mesher.hpp"

#include <bit>
#include <array>
#include <cstdint>
#include <stdexcept>

namespace mineshaft {
namespace {

struct FaceBasis final {
    std::uint8_t axis;
    std::uint8_t u_axis;
    std::uint8_t v_axis;
    bool positive;
    Face face;
};

constexpr std::array<FaceBasis, 6> kFaceBasis{{
    {0U, 1U, 2U, true,  Face::PositiveX},
    {0U, 1U, 2U, false, Face::NegativeX},
    {1U, 2U, 0U, true,  Face::PositiveY},
    {1U, 2U, 0U, false, Face::NegativeY},
    {2U, 0U, 1U, true,  Face::PositiveZ},
    {2U, 0U, 1U, false, Face::NegativeZ},
}};

struct FaceKey final {
    BlockStateId state{};
    std::uint16_t texture{};
    std::uint8_t light{};
    std::uint8_t ao{};
    std::uint8_t flags{};
    RenderPass pass{RenderPass::Opaque};
    friend bool operator==(const FaceKey&, const FaceKey&) = default;
};

[[nodiscard]] constexpr bool flag_set(std::uint8_t flags, MaterialFlags flag) noexcept {
    return (flags & static_cast<std::uint8_t>(flag)) != 0U;
}

[[nodiscard]] std::uint16_t texture_for_face(const BlockMaterial& material, Face face) noexcept {
    switch (face) {
    case Face::PositiveY: return material.texture_layers[0];
    case Face::NegativeY: return material.texture_layers[2];
    default: return material.texture_layers[1];
    }
}

[[nodiscard]] bool neighbour_hides_face(
    const VoxelCell& source, const VoxelCell& neighbour,
    std::span<const BlockMaterial> materials) {
    if (neighbour.state_id == 0U) return false;
    if (neighbour.state_id == source.state_id) return true;
    if (neighbour.state_id >= materials.size()) return false;
    const auto& neighbour_material = materials[neighbour.state_id];
    return flag_set(neighbour_material.flags, MaterialOccludes) &&
           neighbour_material.render_pass != RenderPass::Translucent;
}

[[nodiscard]] std::array<std::uint8_t, 3> cell_coordinates(
    const FaceBasis& basis, std::uint32_t slice, std::uint32_t u, std::uint32_t v) noexcept {
    std::array<std::uint8_t, 3> cell{};
    cell[basis.axis] = static_cast<std::uint8_t>(slice);
    cell[basis.u_axis] = static_cast<std::uint8_t>(u);
    cell[basis.v_axis] = static_cast<std::uint8_t>(v);
    return cell;
}

[[nodiscard]] std::array<std::uint8_t, 3> point_for_corner(
    const FaceBasis& basis, std::uint32_t slice, std::uint32_t u,
    std::uint32_t v, std::uint32_t width, std::uint32_t height,
    std::uint8_t corner) noexcept {
    std::array<std::uint8_t, 3> point{};
    point[basis.axis] = static_cast<std::uint8_t>(slice + (basis.positive ? 1U : 0U));
    const bool use_right = corner == 1U || corner == 2U;
    const bool use_top = corner == 2U || corner == 3U;
    point[basis.u_axis] = static_cast<std::uint8_t>(u + (use_right ? width : 0U));
    point[basis.v_axis] = static_cast<std::uint8_t>(v + (use_top ? height : 0U));
    return point;
}

} // namespace

MeshResult BinaryGreedyMesher::build(
    const ChunkSnapshot18& snapshot,
    std::span<const BlockMaterial> materials) {
    if (materials.empty()) throw std::invalid_argument("material registry must include air at state ID 0");

    MeshResult result{};
    for (const auto& basis : kFaceBasis) {
        for (std::uint32_t slice = 0U; slice < 16U; ++slice) {
            // Each row is a 64-bit occupancy mask; only low 16 bits are used.
            std::array<std::uint64_t, 16> occupancy{};
            std::array<std::array<FaceKey, 16>, 16> keys{};

            for (std::uint32_t v = 0U; v < 16U; ++v) {
                for (std::uint32_t u = 0U; u < 16U; ++u) {
                    const auto source_cell = cell_coordinates(basis, slice, u, v);
                    std::array<std::uint32_t, 3> src{
                        static_cast<std::uint32_t>(source_cell[0]) + 1U,
                        static_cast<std::uint32_t>(source_cell[1]) + 1U,
                        static_cast<std::uint32_t>(source_cell[2]) + 1U,
                    };
                    auto neighbour = src;
                    const auto neighbour_delta = basis.positive ? 1 : -1;
                    neighbour[basis.axis] = static_cast<std::uint32_t>(
                        static_cast<std::int32_t>(neighbour[basis.axis]) + neighbour_delta);

                    const VoxelCell& source = snapshot.at(src[0], src[1], src[2]);
                    if (source.state_id == 0U || source.state_id >= materials.size()) continue;
                    const auto& material = materials[source.state_id];
                    if (!flag_set(material.flags, MaterialRenderable)) continue;
                    const VoxelCell& adjacent = snapshot.at(neighbour[0], neighbour[1], neighbour[2]);
                    if (neighbour_hides_face(source, adjacent, materials)) continue;

                    const std::uint8_t sky = static_cast<std::uint8_t>(source.packed_light & 0x0FU);
                    const std::uint8_t block = static_cast<std::uint8_t>((source.packed_light >> 4U) & 0x0FU);
                    const auto combined_light = static_cast<std::uint8_t>(sky | (block << 4U));
                    const auto ao = static_cast<std::uint8_t>(source.packed_ao_flags & 0x03U);
                    const FaceKey key{
                        .state = source.state_id,
                        .texture = texture_for_face(material, basis.face),
                        .light = combined_light,
                        .ao = ao,
                        .flags = material.flags,
                        .pass = material.render_pass,
                    };
                    occupancy[v] |= (std::uint64_t{1} << u);
                    keys[v][u] = key;
                }
            }

            for (std::uint32_t row = 0U; row < 16U; ++row) {
                while (occupancy[row] != 0U) {
                    const auto col = static_cast<std::uint32_t>(std::countr_zero(occupancy[row]));
                    const FaceKey key = keys[row][col];
                    std::uint32_t width = 1U;
                    while (col + width < 16U &&
                           ((occupancy[row] >> (col + width)) & 1U) != 0U &&
                           keys[row][col + width] == key) {
                        ++width;
                    }
                    const std::uint64_t run_mask = ((std::uint64_t{1} << width) - 1U) << col;
                    std::uint32_t height = 1U;
                    while (row + height < 16U && (occupancy[row + height] & run_mask) == run_mask) {
                        bool same_material = true;
                        for (std::uint32_t u = 0U; u < width; ++u) {
                            if (!(keys[row + height][col + u] == key)) { same_material = false; break; }
                        }
                        if (!same_material) break;
                        ++height;
                    }

                    for (std::uint32_t v = 0U; v < height; ++v) occupancy[row + v] &= ~run_mask;

                    auto& output = result.pass(key.pass);
                    const auto first_index = static_cast<std::uint32_t>(output.vertices.size());
                    for (std::uint8_t corner = 0U; corner < 4U; ++corner) {
                        const auto p = point_for_corner(basis, slice, col, row, width, height, corner);
                        output.vertices.push_back(PackedVertex::encode(
                            p[0], p[1], p[2], basis.face, corner, key.ao,
                            static_cast<std::uint8_t>(key.light & 0x0FU),
                            static_cast<std::uint8_t>((key.light >> 4U) & 0x0FU),
                            key.texture, key.flags));
                    }
                    if (basis.positive) {
                        output.indices.insert(output.indices.end(), {
                            first_index, first_index + 1U, first_index + 2U,
                            first_index, first_index + 2U, first_index + 3U,
                        });
                    } else {
                        output.indices.insert(output.indices.end(), {
                            first_index, first_index + 2U, first_index + 1U,
                            first_index, first_index + 3U, first_index + 2U,
                        });
                    }
                }
            }
        }
    }
    return result;
}

} // namespace mineshaft
