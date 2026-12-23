#include <catch2/catch_test_macros.hpp>

#include "mineshaft/world/neighborhood_snapshot.hpp"

#include <array>

using namespace mineshaft;
using namespace mineshaft::world;

TEST_CASE("18-cubed snapshot copies the complete 3x3 horizontal halo", "[snapshot][meshing]") {
    SubChunkPool pool;
    ChunkColumn nw{{-1, -1}, pool};
    ChunkColumn north{{0, -1}, pool};
    ChunkColumn ne{{1, -1}, pool};
    ChunkColumn west{{-1, 0}, pool};
    ChunkColumn center{{0, 0}, pool};
    ChunkColumn east{{1, 0}, pool};
    ChunkColumn sw{{-1, 1}, pool};
    ChunkColumn south{{0, 1}, pool};
    ChunkColumn se{{1, 1}, pool};
    const ChunkNeighborhoodView view{{&nw, &north, &ne, &west, &center, &east, &sw, &south, &se}};

    (void)center.section(8U)->set(SubChunk::index_of(0U, 0U, 0U), 11U);
    (void)west.section(8U)->set(SubChunk::index_of(15U, 0U, 0U), 12U);
    (void)east.section(8U)->set(SubChunk::index_of(0U, 0U, 0U), 13U);
    (void)nw.section(8U)->set(SubChunk::index_of(15U, 0U, 15U), 14U);

    ChunkSnapshot18 snapshot{};
    ChunkSnapshotStamp stamp{};
    REQUIRE(build_chunk_snapshot(view, 8U, snapshot, stamp));
    CHECK(snapshot.at(1U, 1U, 1U).state_id == 11U);
    CHECK(snapshot.at(0U, 1U, 1U).state_id == 12U);
    CHECK(snapshot.at(17U, 1U, 1U).state_id == 13U);
    CHECK(snapshot.at(0U, 1U, 0U).state_id == 14U);
    CHECK(is_chunk_snapshot_current(view, stamp));
}

TEST_CASE("Snapshot revision stamp invalidates on mutation and neighbour load", "[snapshot][revision]") {
    SubChunkPool pool;
    ChunkColumn center{{0, 0}, pool};
    ChunkColumn west{{-1, 0}, pool};
    std::array<const ChunkColumn*, 9> columns{};
    columns[4U] = &center;
    const ChunkNeighborhoodView sparse{columns};
    ChunkSnapshot18 snapshot{};
    ChunkSnapshotStamp stamp{};
    REQUIRE(build_chunk_snapshot(sparse, 0U, snapshot, stamp));
    CHECK(is_chunk_snapshot_current(sparse, stamp));

    columns[3U] = &west;
    CHECK_FALSE(is_chunk_snapshot_current(ChunkNeighborhoodView{columns}, stamp));

    columns[3U] = nullptr;
    REQUIRE(build_chunk_snapshot(ChunkNeighborhoodView{columns}, 0U, snapshot, stamp));
    (void)center.section(0U)->set(SubChunk::index_of(1U, 1U, 1U), 2U);
    CHECK_FALSE(is_chunk_snapshot_current(ChunkNeighborhoodView{columns}, stamp));
}

TEST_CASE("Snapshot validates coordinates and world vertical boundaries", "[snapshot][validation]") {
    SubChunkPool pool;
    ChunkColumn center{{0, 0}, pool};
    ChunkColumn wrong{{2, 0}, pool};
    std::array<const ChunkColumn*, 9> columns{};
    columns[4U] = &center;
    columns[5U] = &wrong;
    ChunkSnapshot18 snapshot{};
    ChunkSnapshotStamp stamp{};
    CHECK(build_chunk_snapshot(ChunkNeighborhoodView{columns}, 0U, snapshot, stamp).error
          == SnapshotBuildError::NeighborCoordinateMismatch);

    columns[5U] = nullptr;
    CHECK(build_chunk_snapshot(ChunkNeighborhoodView{columns}, 24U, snapshot, stamp).error
          == SnapshotBuildError::InvalidSection);
    CHECK(build_chunk_snapshot(ChunkNeighborhoodView{columns}, 23U, snapshot, stamp));
    CHECK(snapshot.at(1U, 17U, 1U).state_id == 0U);
    CHECK(build_chunk_snapshot(ChunkNeighborhoodView{columns}, 0U, snapshot, stamp));
    CHECK(snapshot.at(1U, 0U, 1U).state_id == 0U);
}
