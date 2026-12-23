#include "mineshaft/core/simulation_clock.hpp"
#include "mineshaft/world/greedy_mesher.hpp"
#include "mineshaft/world/subchunk.hpp"

#include <array>
#include <cstdint>
#include <iostream>

int main() {
    using namespace mineshaft;

    SubChunkPool pool;
    SubChunk chunk{pool};
    const bool changed = chunk.set(8U, BlockStateId{1U});
    (void)changed;
    const auto block = chunk.get(8U);

    BlockMaterial stone{};
    stone.texture_layers = {1U, 2U, 3U};
    stone.render_pass = RenderPass::Opaque;
    stone.flags = MaterialRenderable | MaterialOccludes;
    std::array<BlockMaterial, 2> registry{};
    registry[1] = stone;

    ChunkSnapshot18 snapshot{};
    snapshot.at(1U, 1U, 1U) = VoxelCell{BlockStateId{1U}, 0xF0U, 0U};
    const auto mesh = BinaryGreedyMesher::build(snapshot, registry);

    FixedStepClock clock{};
    std::uint32_t simulation_steps = 0;
    const auto advance = clock.advance(0.05, [&simulation_steps](double) {
        ++simulation_steps;
    });

    std::cout << "Mineshaft Native " << MINESHAFT_VERSION_STRING << '\n'
              << "Block state at index 8: " << block << '\n'
              << "Opaque vertices: " << mesh.pass(RenderPass::Opaque).vertices.size() << '\n'
              << "Fixed simulation steps this frame: " << advance.steps << '\n';
    return 0;
}
