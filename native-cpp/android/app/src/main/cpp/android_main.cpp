#include "mineshaft/game/game_runtime.hpp"
#include "mineshaft/game/crafting.hpp"
#include "mineshaft/game/block_registry.hpp"
#include "mineshaft/game/inventory.hpp"
#include "mineshaft/game/mining.hpp"
#include "mineshaft/game/voxel_world.hpp"
#include "mineshaft/persistence/native_save_compat.hpp"

#include <android/log.h>
#include <android/native_activity.h>
#include <android/native_window.h>
#include <android/input.h>
#include <android/looper.h>
#include <android_native_app_glue.h>
#include <EGL/egl.h>
#include <GLES3/gl3.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <memory>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, "MineshaftNative", __VA_ARGS__)
#define LOGE(...) __android_log_print(ANDROID_LOG_ERROR, "MineshaftNative", __VA_ARGS__)

namespace {
using mineshaft::game::GameInput;
using mineshaft::game::GameRuntime;
using mineshaft::game::TerrainVertex;

constexpr std::uint64_t kDefaultSeed = 0x4D494E4553484146ULL;
constexpr float kPi = 3.14159265358979323846F;

struct Mat4 final { std::array<float, 16> v{}; };

Mat4 perspective(float fov, float aspect, float near_plane, float far_plane) {
    Mat4 m{};
    const float f = 1.0F / std::tan(fov * 0.5F);
    m.v[0] = f / std::max(aspect, 0.01F);
    m.v[5] = f;
    m.v[10] = (far_plane + near_plane) / (near_plane - far_plane);
    m.v[11] = -1.0F;
    m.v[14] = (2.0F * far_plane * near_plane) / (near_plane - far_plane);
    return m;
}

float dot3(const std::array<float, 3>& a, const std::array<float, 3>& b) {
    return a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
}
std::array<float, 3> normalize3(std::array<float, 3> a) {
    const float length = std::sqrt(std::max(dot3(a, a), 0.000001F));
    return {a[0] / length, a[1] / length, a[2] / length};
}
std::array<float, 3> cross3(const std::array<float, 3>& a, const std::array<float, 3>& b) {
    return {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]};
}

Mat4 look_at(const std::array<float, 3>& eye, const std::array<float, 3>& center) {
    const auto f = normalize3({center[0] - eye[0], center[1] - eye[1], center[2] - eye[2]});
    const auto s = normalize3(cross3(f, {0.0F, 1.0F, 0.0F}));
    const auto u = cross3(s, f);
    Mat4 m{};
    m.v[0] = s[0]; m.v[1] = u[0]; m.v[2] = -f[0];
    m.v[4] = s[1]; m.v[5] = u[1]; m.v[6] = -f[1];
    m.v[8] = s[2]; m.v[9] = u[2]; m.v[10] = -f[2];
    m.v[12] = -dot3(s, eye); m.v[13] = -dot3(u, eye); m.v[14] = dot3(f, eye);
    m.v[15] = 1.0F;
    return m;
}

Mat4 multiply(const Mat4& a, const Mat4& b) {
    Mat4 out{};
    for (int column = 0; column < 4; ++column) {
        for (int row = 0; row < 4; ++row) {
            float value = 0.0F;
            for (std::size_t k = 0U; k < 4U; ++k) {
                value += a.v[k * 4U + static_cast<std::size_t>(row)] *
                         b.v[static_cast<std::size_t>(column) * 4U + k];
            }
            out.v[static_cast<std::size_t>(column) * 4U + static_cast<std::size_t>(row)] = value;
        }
    }
    return out;
}

GLuint compile_shader(GLenum type, const char* source) {
    const GLuint shader = glCreateShader(type);
    glShaderSource(shader, 1, &source, nullptr);
    glCompileShader(shader);
    GLint ok = GL_FALSE;
    glGetShaderiv(shader, GL_COMPILE_STATUS, &ok);
    if (ok != GL_TRUE) {
        GLint length = 0;
        glGetShaderiv(shader, GL_INFO_LOG_LENGTH, &length);
        std::string log(static_cast<std::size_t>(std::max(length, 1)), '\0');
        glGetShaderInfoLog(shader, length, nullptr, log.data());
        LOGE("Shader compile failed: %s", log.c_str());
        glDeleteShader(shader);
        return 0U;
    }
    return shader;
}

GLuint create_program() {
    constexpr const char* vertex_source = R"(
        #version 300 es
        layout(location=0) in vec3 aPosition;
        layout(location=1) in vec3 aColor;
        uniform mat4 uMvp;
        out vec3 vColor;
        void main() { gl_Position = uMvp * vec4(aPosition, 1.0); vColor = aColor; }
    )";
    constexpr const char* fragment_source = R"(
        #version 300 es
        precision mediump float;
        in vec3 vColor;
        out vec4 outColor;
        void main() { outColor = vec4(vColor, 1.0); }
    )";
    const GLuint vs = compile_shader(GL_VERTEX_SHADER, vertex_source);
    const GLuint fs = compile_shader(GL_FRAGMENT_SHADER, fragment_source);
    if (vs == 0U || fs == 0U) return 0U;
    const GLuint program = glCreateProgram();
    glAttachShader(program, vs);
    glAttachShader(program, fs);
    glLinkProgram(program);
    glDeleteShader(vs);
    glDeleteShader(fs);
    GLint ok = GL_FALSE;
    glGetProgramiv(program, GL_LINK_STATUS, &ok);
    if (ok != GL_TRUE) {
        GLint length = 0;
        glGetProgramiv(program, GL_INFO_LOG_LENGTH, &length);
        std::string log(static_cast<std::size_t>(std::max(length, 1)), '\0');
        glGetProgramInfoLog(program, length, nullptr, log.data());
        LOGE("Program link failed: %s", log.c_str());
        glDeleteProgram(program);
        return 0U;
    }
    return program;
}

std::uint32_t crc32c(const std::string& text) {
    std::uint32_t crc = 0xFFFFFFFFU;
    for (const char character : text) {
        const auto byte = static_cast<std::uint8_t>(static_cast<unsigned char>(character));
        crc ^= byte;
        for (int bit = 0; bit < 8; ++bit) {
            const std::uint32_t mask = 0U - (crc & 1U);
            crc = (crc >> 1U) ^ (0x82F63B78U & mask);
        }
    }
    return ~crc;
}

struct SaveState final {
    std::uint64_t seed{kDefaultSeed};
    double x{};
    double y{};
    double z{};
    float yaw{};
    float pitch{};
    std::vector<mineshaft::game::WorldBlockEdit> edits{};
    mineshaft::game::Inventory inventory{};
    mineshaft::game::SurvivalSnapshot survival{};
    mineshaft::game::CraftingSessionSnapshot crafting{};
};

std::string save_path(const android_app* app) {
    return std::string(app->activity->internalDataPath) + "/mineshaft-native.save";
}

bool read_save(const android_app* app, SaveState& output) {
    std::ifstream file(save_path(app), std::ios::binary);
    if (!file) return false;
    std::string payload;
    std::getline(file, payload);
    std::string checksum_line;
    std::getline(file, checksum_line);
    if (payload.empty() || payload.size() > 1024U * 1024U || checksum_line.empty()) return false;
    unsigned long stored = 0;
    try { stored = std::stoul(checksum_line, nullptr, 16); } catch (...) { return false; }
    if (stored > 0xFFFFFFFFUL || crc32c(payload) != static_cast<std::uint32_t>(stored)) return false;

    std::istringstream input(payload);
    std::string magic;
    int version = 0;
    SaveState candidate{};
    if (!(input >> magic >> version >> candidate.seed >> candidate.x >> candidate.y
                >> candidate.z >> candidate.yaw >> candidate.pitch)) return false;
    if (magic != "MINESHAFT_NATIVE_SAVE" ||
        !mineshaft::persistence::is_supported_native_save_version(
            static_cast<std::uint32_t>(version)) ||
        !std::isfinite(candidate.x) || !std::isfinite(candidate.y) || !std::isfinite(candidate.z) ||
        !std::isfinite(candidate.yaw) || !std::isfinite(candidate.pitch) ||
        std::abs(candidate.x) > 1.0e7 || std::abs(candidate.z) > 1.0e7 ||
        candidate.y < -128.0 || candidate.y > 512.0) return false;

    if (version >= 2) {
        std::size_t edit_count = 0U;
        if (!(input >> edit_count) || edit_count > mineshaft::game::VoxelWorld::kMaximumPersistedEdits) return false;
        candidate.edits.reserve(edit_count);
        for (std::size_t i = 0U; i < edit_count; ++i) {
            mineshaft::game::WorldBlockEdit edit{};
            unsigned int state = 0U;
            if (!(input >> edit.x >> edit.y >> edit.z >> state) ||
                !mineshaft::persistence::is_valid_native_save_block_state(
                    static_cast<std::uint32_t>(version), state,
                    static_cast<std::uint32_t>(mineshaft::game::VoxelWorld::kMaterialCount)) ||
                edit.y < mineshaft::world::kWorldMinY || edit.y > mineshaft::world::kWorldMaxY ||
                std::abs(static_cast<double>(edit.x)) > 1.0e7 ||
                std::abs(static_cast<double>(edit.z)) > 1.0e7) return false;
            edit.state = static_cast<mineshaft::BlockStateId>(state);
            candidate.edits.push_back(edit);
        }
    }
    if (version >= 3) {
        std::size_t selected_slot = 0U;
        mineshaft::game::Inventory::SlotArray slots{};
        if (!(input >> selected_slot)) return false;
        for (auto& slot : slots) {
            unsigned int item = 0U;
            unsigned int count = 0U;
            unsigned int durability = 0U;
            if (!(input >> item >> count) || item > 65535U || count > 65535U) return false;
            if (version >= 5 && (!(input >> durability) || durability > 65535U)) return false;
            slot.item = static_cast<mineshaft::game::ItemId>(item);
            slot.count = static_cast<std::uint16_t>(count);
            slot.durability = static_cast<std::uint16_t>(durability);
        }
        const bool valid_inventory = version >= 5
            ? candidate.inventory.restore(slots, selected_slot)
            : candidate.inventory.restore_legacy(slots, selected_slot);
        if (!valid_inventory) return false;
    }
    if (version >= 4) {
        unsigned int food = 0U;
        unsigned int difficulty = 0U;
        unsigned int regeneration_ticks = 0U;
        unsigned int starvation_ticks = 0U;
        unsigned int dead = 0U;
        auto& survival = candidate.survival;
        if (!(input >> survival.health >> food >> survival.saturation >> survival.exhaustion
                    >> difficulty >> regeneration_ticks >> starvation_ticks >> survival.total_ticks >> dead) ||
            food > 255U || difficulty > 255U || regeneration_ticks > 65535U ||
            starvation_ticks > 65535U || dead > 1U) return false;
        survival.food = static_cast<std::uint8_t>(food);
        survival.difficulty = static_cast<mineshaft::game::Difficulty>(difficulty);
        survival.regeneration_ticks = static_cast<std::uint16_t>(regeneration_ticks);
        survival.starvation_ticks = static_cast<std::uint16_t>(starvation_ticks);
        survival.dead = dead != 0U;
        if (!mineshaft::game::SurvivalState::valid(survival)) return false;
    }
    if (version >= 8) {
        unsigned int mode = 0U;
        unsigned int dimension = 0U;
        if (!(input >> mode >> dimension) || mode > 4U || dimension > 255U) return false;
        candidate.crafting.mode = static_cast<mineshaft::game::CraftingMode>(mode);
        candidate.crafting.dimension = static_cast<std::uint8_t>(dimension);
        for (auto& slot : candidate.crafting.slots) {
            unsigned int item = 0U;
            unsigned int count = 0U;
            unsigned int durability = 0U;
            if (!(input >> item >> count >> durability) || item > 65535U ||
                count > 65535U || durability > 65535U) return false;
            slot.item = static_cast<mineshaft::game::ItemId>(item);
            slot.count = static_cast<std::uint16_t>(count);
            slot.durability = static_cast<std::uint16_t>(durability);
        }
        mineshaft::game::CraftingSession validator{};
        if (!validator.restore(candidate.crafting, false)) return false;
    }
    input >> std::ws;
    if (!input.eof()) return false;
    output = std::move(candidate);
    return true;
}

void write_save(const android_app* app, const GameRuntime& game,
                const mineshaft::game::VoxelWorld& world,
                const mineshaft::game::Inventory& inventory,
                const mineshaft::game::CraftingSession& crafting) {
    const auto& p = game.player();
    const auto& edits = world.edits();
    std::ostringstream payload;
    payload.precision(17);
    payload << "MINESHAFT_NATIVE_SAVE " << mineshaft::persistence::kNativeSaveCurrentVersion << ' ' << game.world_seed() << ' '
            << p.x << ' ' << p.y << ' ' << p.z << ' ' << p.yaw << ' ' << p.pitch
            << ' ' << edits.size();
    for (const auto& edit : edits) {
        payload << ' ' << edit.x << ' ' << edit.y << ' ' << edit.z
                << ' ' << static_cast<unsigned int>(edit.state);
    }
    payload << ' ' << inventory.selected_slot();
    for (const auto& slot : inventory.slots()) {
        payload << ' ' << static_cast<unsigned int>(slot.item) << ' ' << slot.count
                << ' ' << slot.durability;
    }
    const auto& survival = game.survival().snapshot();
    payload << ' ' << survival.health << ' ' << static_cast<unsigned int>(survival.food)
            << ' ' << survival.saturation << ' ' << survival.exhaustion
            << ' ' << static_cast<unsigned int>(survival.difficulty)
            << ' ' << survival.regeneration_ticks << ' ' << survival.starvation_ticks
            << ' ' << survival.total_ticks << ' ' << static_cast<unsigned int>(survival.dead ? 1U : 0U);
    const auto crafting_state = crafting.snapshot();
    payload << ' ' << static_cast<unsigned int>(crafting_state.mode)
            << ' ' << static_cast<unsigned int>(crafting_state.dimension);
    for (const auto& slot : crafting_state.slots) {
        payload << ' ' << static_cast<unsigned int>(slot.item) << ' ' << slot.count
                << ' ' << slot.durability;
    }
    const std::string body = payload.str();
    char checksum[16]{};
    std::snprintf(checksum, sizeof(checksum), "%08x", crc32c(body));
    const std::string path = save_path(app);
    const std::string temporary = path + ".tmp";
    {
        std::ofstream file(temporary, std::ios::binary | std::ios::trunc);
        if (!file) { LOGE("Could not open world save for writing"); return; }
        file << body << '\n' << checksum << '\n';
        file.flush();
        if (!file) { LOGE("World save write failed"); return; }
    }
    if (std::rename(temporary.c_str(), path.c_str()) != 0) {
        std::remove(temporary.c_str());
        LOGE("Atomic world save replacement failed");
    }
}

struct Touch final {
    bool active{};
    bool movement{};
    bool jump_button{};
    bool mine_candidate{};
    bool jump_candidate{};
    bool sprint_candidate{};
    bool hotbar_candidate{};
    bool crafting_candidate{};
    bool moved{};
    int id{-1};
    float start_x{};
    float start_y{};
    float last_x{};
    float last_y{};
    std::chrono::steady_clock::time_point down_at{};
};

struct Engine final {
    android_app* app{};
    EGLDisplay display{EGL_NO_DISPLAY};
    bool display_initialized{};
    EGLSurface surface{EGL_NO_SURFACE};
    EGLContext context{EGL_NO_CONTEXT};
    EGLConfig config{};
    GLuint program{};
    GLuint vao{};
    GLuint vbo{};
    GLuint ui_vao{};
    GLuint ui_vbo{};
    GLint mvp_location{-1};
    GLsizei vertex_count{};
    int width{1};
    int height{1};
    std::vector<TerrainVertex> mesh;
    std::unique_ptr<GameRuntime> game;
    std::unique_ptr<mineshaft::game::VoxelWorld> world;
    mineshaft::game::Inventory inventory{};
    mineshaft::game::CraftingSession crafting{};
    int selected_crafting_inventory_slot{-1};
    std::array<Touch, 10> touches{};
    float move_forward{};
    float move_strafe{};
    float look_yaw{};
    float look_pitch{};
    bool jump_pending{};
    bool sprint_active{};
    bool mine_held{};
    mineshaft::game::MiningController mining{};
    bool place_pending{};
    bool has_focus{};
    bool saved{};
    std::chrono::steady_clock::time_point previous_frame{};
    std::chrono::steady_clock::time_point last_save{};
    double fall_start_y{};
};

void upload_mesh(Engine& e) {
    if (e.display == EGL_NO_DISPLAY || e.vbo == 0U) return;
    glBindBuffer(GL_ARRAY_BUFFER, e.vbo);
    glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(e.mesh.size() * sizeof(TerrainVertex)),
                 e.mesh.data(), GL_STATIC_DRAW);
    e.vertex_count = static_cast<GLsizei>(e.mesh.size());
    glBindBuffer(GL_ARRAY_BUFFER, 0U);
    LOGI("Voxel mesh uploaded: %d vertices", e.vertex_count);
}

void resolve_player_voxel_collision(Engine& e, const mineshaft::game::PlayerState& previous) {
    if (!e.game || !e.world) return;
    auto& player = e.game->player_for_restore();
    const auto candidate = player;
    if (previous.grounded && !candidate.grounded) e.fall_start_y = previous.y;
    mineshaft::game::VoxelSweepResult sweep{};
    const bool valid_sweep = e.world->sweep_solid_aabb(
        previous.x - 0.30, previous.y, previous.z - 0.30,
        previous.x + 0.30, previous.y + 1.80, previous.z + 0.30,
        candidate.x - previous.x, candidate.y - previous.y, candidate.z - previous.z,
        sweep);
    if (!valid_sweep || sweep.started_overlapping) {
        player = previous;
        return;
    }

    player = previous;
    player.x += sweep.dx;
    player.z += sweep.dz;
    player.y += sweep.dy;
    if (sweep.collided_y) {
        player.vertical_velocity = 0.0;
        player.grounded = candidate.y < previous.y;
    } else {
        player.vertical_velocity = candidate.vertical_velocity;
        player.grounded = candidate.grounded;
    }
    if (!previous.grounded && player.grounded) {
        const double distance = std::max(0.0, e.fall_start_y - player.y);
        (void)e.game->survival_for_restore().apply_fall_damage(static_cast<float>(distance));
    }
    if (player.grounded) e.fall_start_y = player.y;
}

void apply_block_actions(Engine& e) {
    if (!e.world || !e.place_pending) return;
    e.place_pending = false;
    const auto& p = e.game->player();
    const float cp = std::cos(p.pitch);
    const mineshaft::Vec3d eye{p.x, p.y + 1.62, p.z};
    const mineshaft::Vec3d direction{static_cast<double>(std::sin(p.yaw) * cp),
                          static_cast<double>(std::sin(p.pitch)),
                          static_cast<double>(-std::cos(p.yaw) * cp)};
    const mineshaft::RaycastQuery query{.origin = eye, .direction = direction,
        .max_distance = 6.0, .context = nullptr, .get_block = nullptr, .is_targetable = nullptr};
    mineshaft::BlockHit hit{};
    if (!e.world->raycast(query, hit)) return;

    bool changed = false;
    {
        std::int64_t x = hit.x, y = hit.y, z = hit.z;
        switch (hit.entered_face) {
        case mineshaft::HitFace::NegativeX: --x; break;
        case mineshaft::HitFace::PositiveX: ++x; break;
        case mineshaft::HitFace::NegativeY: --y; break;
        case mineshaft::HitFace::PositiveY: ++y; break;
        case mineshaft::HitFace::NegativeZ: --z; break;
        case mineshaft::HitFace::PositiveZ: ++z; break;
        case mineshaft::HitFace::Inside: return;
        }
        const bool intersects_player =
            static_cast<double>(x) < p.x + 0.3 && static_cast<double>(x + 1) > p.x - 0.3 &&
            static_cast<double>(y) < p.y + 1.8 && static_cast<double>(y + 1) > p.y &&
            static_cast<double>(z) < p.z + 0.3 && static_cast<double>(z + 1) > p.z - 0.3;
        if (!intersects_player) {
            changed = e.world->place_selected_block(e.inventory, x,
                static_cast<std::int32_t>(y), z);
        }
    }
    if (changed) {
        LOGI("Block placed adjacent to %lld %lld %lld", static_cast<long long>(hit.x),
             static_cast<long long>(hit.y), static_cast<long long>(hit.z));
        e.mesh = e.world->build_mesh();
        upload_mesh(e);
    }
}


void update_mining(Engine& e, double delta_seconds) {
    if (!e.world || !e.game || !e.mine_held) {
        (void)e.mining.update(false, false, {}, {}, delta_seconds);
        return;
    }
    const auto& player = e.game->player();
    const float cp = std::cos(player.pitch);
    const mineshaft::Vec3d eye{player.x, player.y + 1.62, player.z};
    const mineshaft::Vec3d direction{static_cast<double>(std::sin(player.yaw) * cp),
        static_cast<double>(std::sin(player.pitch)),
        static_cast<double>(-std::cos(player.yaw) * cp)};
    const mineshaft::RaycastQuery query{.origin = eye, .direction = direction,
        .max_distance = 6.0, .context = nullptr, .get_block = nullptr, .is_targetable = nullptr};
    mineshaft::BlockHit hit{};
    if (!e.world->raycast(query, hit)) {
        (void)e.mining.update(true, false, {}, {}, delta_seconds);
        return;
    }
    const auto state = e.world->get_block(hit.x, hit.y, hit.z);
    const mineshaft::game::MiningTarget target{hit.x, static_cast<std::int32_t>(hit.y), hit.z, state};
    const auto held_item = e.inventory.selected_stack().item;
    const auto held_tool = mineshaft::game::mining_tool_for_item(held_item);
    const auto event = e.mining.update(true, true, target, held_tool, delta_seconds);
    if (event != mineshaft::game::MiningEvent::BlockBroken) return;

    const bool harvestable = e.mining.snapshot().harvestable;
    mineshaft::game::BlockDrop drop{};
    if (!e.world->break_block(e.inventory, hit.x, static_cast<std::int32_t>(hit.y),
                              hit.z, state, harvestable, &drop)) {
        // Stale targets, full inventory, unbreakable blocks and a saturated
        // edit journal all fail closed without deleting the world block.
        e.mining.reset();
        return;
    }
    const auto tool_damage = e.inventory.damage_selected_tool();
    if (tool_damage == mineshaft::game::ToolDamageResult::Broken) {
        LOGI("Selected pickaxe broke (item=%u)", static_cast<unsigned int>(held_item));
    }
    (void)e.game->survival_for_restore().add_exhaustion(0.005F);
    LOGI("Block broken at %lld %lld %lld (harvestable=%d)",
        static_cast<long long>(hit.x), static_cast<long long>(hit.y),
        static_cast<long long>(hit.z), harvestable ? 1 : 0);
    e.mesh = e.world->build_mesh();
    upload_mesh(e);
    e.mining.reset();
}

void destroy_display(Engine& e);

bool create_display(Engine& e) {
    e.display = eglGetDisplay(EGL_DEFAULT_DISPLAY);
    if (e.display == EGL_NO_DISPLAY) {
        LOGE("EGL display acquisition failed");
        return false;
    }
    if (eglInitialize(e.display, nullptr, nullptr) != EGL_TRUE) {
        LOGE("EGL display initialization failed");
        e.display = EGL_NO_DISPLAY;
        return false;
    }
    e.display_initialized = true;
    const EGLint attributes[] = {
        EGL_RENDERABLE_TYPE, EGL_OPENGL_ES3_BIT,
        EGL_SURFACE_TYPE, EGL_WINDOW_BIT,
        EGL_RED_SIZE, 8, EGL_GREEN_SIZE, 8, EGL_BLUE_SIZE, 8, EGL_ALPHA_SIZE, 8,
        EGL_DEPTH_SIZE, 16, EGL_NONE
    };
    EGLint count = 0;
    if (eglChooseConfig(e.display, attributes, &e.config, 1, &count) != EGL_TRUE || count < 1) {
        LOGE("No EGL ES3 window config found");
        destroy_display(e);
        return false;
    }
    EGLint format = 0;
    eglGetConfigAttrib(e.display, e.config, EGL_NATIVE_VISUAL_ID, &format);
    ANativeWindow_setBuffersGeometry(e.app->window, 0, 0, format);
    const EGLint context_attributes[] = {EGL_CONTEXT_CLIENT_VERSION, 3, EGL_NONE};
    e.surface = eglCreateWindowSurface(e.display, e.config, e.app->window, nullptr);
    e.context = eglCreateContext(e.display, e.config, EGL_NO_CONTEXT, context_attributes);
    if (e.surface == EGL_NO_SURFACE || e.context == EGL_NO_CONTEXT ||
        eglMakeCurrent(e.display, e.surface, e.surface, e.context) != EGL_TRUE) {
        LOGE("EGL window/context creation failed");
        destroy_display(e);
        return false;
    }
    eglSwapInterval(e.display, 1);
    EGLint w = 1, h = 1;
    eglQuerySurface(e.display, e.surface, EGL_WIDTH, &w);
    eglQuerySurface(e.display, e.surface, EGL_HEIGHT, &h);
    e.width = std::max(1, w); e.height = std::max(1, h);
    glViewport(0, 0, e.width, e.height);
    glEnable(GL_DEPTH_TEST);
    glDisable(GL_CULL_FACE);
    glClearColor(0.49F, 0.71F, 0.83F, 1.0F);
    e.program = create_program();
    if (e.program == 0U) {
        LOGE("GLES program creation failed");
        destroy_display(e);
        return false;
    }
    e.mvp_location = glGetUniformLocation(e.program, "uMvp");
    glGenVertexArrays(1, &e.vao);
    glGenBuffers(1, &e.vbo);
    glBindVertexArray(e.vao);
    glBindBuffer(GL_ARRAY_BUFFER, e.vbo);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(TerrainVertex),
                          reinterpret_cast<void*>(offsetof(TerrainVertex, x)));
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, sizeof(TerrainVertex),
                          reinterpret_cast<void*>(offsetof(TerrainVertex, r)));
    glBindVertexArray(0);

    glGenVertexArrays(1, &e.ui_vao);
    glGenBuffers(1, &e.ui_vbo);
    glBindVertexArray(e.ui_vao);
    glBindBuffer(GL_ARRAY_BUFFER, e.ui_vbo);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(TerrainVertex),
                          reinterpret_cast<void*>(offsetof(TerrainVertex, x)));
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, sizeof(TerrainVertex),
                          reinterpret_cast<void*>(offsetof(TerrainVertex, r)));
    glBindVertexArray(0);
    upload_mesh(e);
    LOGI("Native GLES3 voxel renderer ready: %dx%d, %d vertices", e.width, e.height, e.vertex_count);
    return true;
}

void destroy_display(Engine& e) {
    if (e.display != EGL_NO_DISPLAY && e.display_initialized)
        eglMakeCurrent(e.display, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
    if (e.vbo != 0U) glDeleteBuffers(1, &e.vbo);
    if (e.vao != 0U) glDeleteVertexArrays(1, &e.vao);
    if (e.ui_vbo != 0U) glDeleteBuffers(1, &e.ui_vbo);
    if (e.ui_vao != 0U) glDeleteVertexArrays(1, &e.ui_vao);
    if (e.program != 0U) glDeleteProgram(e.program);
    e.vbo = e.vao = e.ui_vbo = e.ui_vao = e.program = 0U;
    if (e.display != EGL_NO_DISPLAY && e.context != EGL_NO_CONTEXT) eglDestroyContext(e.display, e.context);
    if (e.display != EGL_NO_DISPLAY && e.surface != EGL_NO_SURFACE) eglDestroySurface(e.display, e.surface);
    if (e.display != EGL_NO_DISPLAY && e.display_initialized) eglTerminate(e.display);
    e.display = EGL_NO_DISPLAY;
    e.display_initialized = false;
    e.context = EGL_NO_CONTEXT;
    e.surface = EGL_NO_SURFACE;
}

void render(Engine& e) {
    if (!e.game || e.display == EGL_NO_DISPLAY) return;
    const auto& p = e.game->player();
    const float cp = std::cos(p.pitch);
    const std::array<float, 3> eye{
        static_cast<float>(p.x), static_cast<float>(p.y + 1.62), static_cast<float>(p.z)};
    const std::array<float, 3> forward{
        std::sin(p.yaw) * cp, std::sin(p.pitch), -std::cos(p.yaw) * cp};
    const std::array<float, 3> target{eye[0] + forward[0], eye[1] + forward[1], eye[2] + forward[2]};
    const Mat4 projection = perspective(72.0F * kPi / 180.0F,
        static_cast<float>(e.width) / static_cast<float>(e.height), 0.08F, 220.0F);
    const Mat4 view = look_at(eye, target);
    const Mat4 mvp = multiply(projection, view);

    glViewport(0, 0, e.width, e.height);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    glUseProgram(e.program);
    glUniformMatrix4fv(e.mvp_location, 1, GL_FALSE, mvp.v.data());
    glBindVertexArray(e.vao);
    glDrawArrays(GL_TRIANGLES, 0, e.vertex_count);

    const auto append_rect = [](std::vector<TerrainVertex>& out, float x0, float y0,
                                float x1, float y1, const std::array<float, 3>& color) {
        const TerrainVertex a{x0, y0, 0.0F, color[0], color[1], color[2]};
        const TerrainVertex b{x1, y0, 0.0F, color[0], color[1], color[2]};
        const TerrainVertex c{x1, y1, 0.0F, color[0], color[1], color[2]};
        const TerrainVertex d{x0, y1, 0.0F, color[0], color[1], color[2]};
        out.insert(out.end(), {a, b, c, a, c, d});
    };
    std::vector<TerrainVertex> ui;
    ui.reserve(420U);
    // Minimal native hotbar: selected slot border, item swatches, stack gauges and crosshair.
    constexpr float slot_width = 0.122F;
    constexpr float slot_gap = 0.022F;
    constexpr float slot_height = 0.22F;
    constexpr float total_width = 9.0F * slot_width + 8.0F * slot_gap;
    constexpr float start_x = -0.5F * total_width;
    constexpr float bottom = -0.94F;
    const std::array<std::array<float, 3>, 20> item_colors{{
        {{0.15F, 0.15F, 0.17F}}, {{0.43F, 0.44F, 0.45F}}, {{0.42F, 0.27F, 0.16F}},
        {{0.30F, 0.62F, 0.24F}}, {{0.78F, 0.68F, 0.43F}}, {{0.88F, 0.92F, 0.96F}},
        {{0.66F, 0.57F, 0.39F}}, {{0.48F, 0.49F, 0.51F}}, {{0.92F, 0.96F, 1.0F}},
        {{0.48F, 0.31F, 0.19F}}, {{0.48F, 0.50F, 0.54F}}, {{0.75F, 0.79F, 0.82F}},
        {{0.27F, 0.82F, 0.79F}}, {{0.94F, 0.70F, 0.18F}}, {{0.78F, 0.39F, 0.19F}},
        {{0.32F, 0.27F, 0.36F}},
        {{0.45F, 0.27F, 0.14F}}, {{0.67F, 0.47F, 0.27F}},
        {{0.72F, 0.58F, 0.38F}}, {{0.53F, 0.42F, 0.26F}},
    }};
    for (std::size_t slot_index = 0U; slot_index < e.inventory.slots().size(); ++slot_index) {
        const float x0 = start_x + static_cast<float>(slot_index) * (slot_width + slot_gap);
        const float x1 = x0 + slot_width;
        append_rect(ui, x0, bottom, x1, bottom + slot_height, {0.055F, 0.065F, 0.075F});
        const bool selected = slot_index == e.inventory.selected_slot();
        const std::array<float, 3> border = selected
            ? std::array<float, 3>{1.0F, 0.78F, 0.18F}
            : std::array<float, 3>{0.36F, 0.40F, 0.45F};
        constexpr float edge = 0.008F;
        append_rect(ui, x0, bottom, x1, bottom + edge, border);
        append_rect(ui, x0, bottom + slot_height - edge, x1, bottom + slot_height, border);
        append_rect(ui, x0, bottom, x0 + edge, bottom + slot_height, border);
        append_rect(ui, x1 - edge, bottom, x1, bottom + slot_height, border);
        const auto& stack = e.inventory.slots()[slot_index];
        const auto raw_item = static_cast<std::size_t>(stack.item);
        if (stack.count > 0U && raw_item < item_colors.size()) {
            const float icon_size = 0.074F;
            const float icon_x = (x0 + x1 - icon_size) * 0.5F;
            append_rect(ui, icon_x, bottom + 0.072F, icon_x + icon_size,
                        bottom + 0.072F + icon_size, item_colors[raw_item]);
            const auto max_durability = mineshaft::game::Inventory::maximum_durability(stack.item);
            if (max_durability > 0U) {
                const float ratio = std::clamp(static_cast<float>(stack.durability) /
                    static_cast<float>(max_durability), 0.0F, 1.0F);
                const float gauge_width = (slot_width - 0.026F) * ratio;
                const std::array<float, 3> durability_color{
                    1.0F - ratio, 0.18F + 0.72F * ratio, 0.12F};
                append_rect(ui, x0 + 0.013F, bottom + 0.025F, x0 + 0.013F + gauge_width,
                            bottom + 0.035F, durability_color);
            } else {
                const float gauge_width = (slot_width - 0.026F) *
                    (static_cast<float>(stack.count) / static_cast<float>(mineshaft::game::Inventory::kMaximumStack));
                append_rect(ui, x0 + 0.013F, bottom + 0.025F, x0 + 0.013F + gauge_width,
                            bottom + 0.035F, {0.38F, 0.82F, 0.52F});
            }
        }
    }
    const auto& survival = e.game->survival().snapshot();
    constexpr float meter_left = -0.94F;
    constexpr float meter_segment = 0.082F;
    constexpr float meter_gap = 0.009F;
    constexpr float meter_height = 0.028F;
    for (std::size_t index = 0U; index < 10U; ++index) {
        const float x0 = meter_left + static_cast<float>(index) * (meter_segment + meter_gap);
        const float x1 = x0 + meter_segment;
        const float health_fill = std::clamp(survival.health * 0.5F - static_cast<float>(index), 0.0F, 1.0F);
        const float food_fill = std::clamp(static_cast<float>(survival.food) * 0.5F - static_cast<float>(index), 0.0F, 1.0F);
        append_rect(ui, x0, 0.885F, x1, 0.885F + meter_height, {0.13F, 0.035F, 0.04F});
        append_rect(ui, x0, 0.885F, x0 + meter_segment * health_fill, 0.885F + meter_height,
                    {0.88F, 0.13F, 0.17F});
        append_rect(ui, x0, 0.835F, x1, 0.835F + meter_height, {0.16F, 0.11F, 0.025F});
        append_rect(ui, x0, 0.835F, x0 + meter_segment * food_fill, 0.835F + meter_height,
                    {0.93F, 0.62F, 0.12F});
    }
    const std::array<float, 3> sprint_color = e.sprint_active
        ? std::array<float, 3>{0.18F, 0.72F, 0.38F}
        : std::array<float, 3>{0.20F, 0.23F, 0.26F};
    append_rect(ui, 0.83F, -0.27F, 0.96F, -0.16F, sprint_color);
    append_rect(ui, -0.012F, -0.018F, 0.012F, 0.018F, {0.97F, 0.97F, 0.92F});
    append_rect(ui, -0.035F, -0.006F, 0.035F, 0.006F, {0.97F, 0.97F, 0.92F});
    if (e.mining.snapshot().active) {
        constexpr float mining_bar_width = 0.34F;
        append_rect(ui, -mining_bar_width * 0.5F, -0.105F,
                    mining_bar_width * 0.5F, -0.077F, {0.07F, 0.08F, 0.09F});
        const auto& mining = e.mining.snapshot();
        const std::array<float, 3> mining_color = mining.harvestable
            ? std::array<float, 3>{0.26F, 0.82F, 0.43F}
            : std::array<float, 3>{0.88F, 0.49F, 0.16F};
        append_rect(ui, -mining_bar_width * 0.5F + 0.004F, -0.101F,
                    -mining_bar_width * 0.5F + 0.004F + (mining_bar_width - 0.008F) * mining.progress,
                    -0.081F, mining_color);
    }

    if (e.crafting.is_open()) {
        append_rect(ui, -0.90F, -0.88F, 0.90F, 0.88F, {0.055F, 0.070F, 0.085F});
        append_rect(ui, -0.87F, -0.85F, 0.87F, 0.85F, {0.105F, 0.125F, 0.145F});
        append_rect(ui, 0.62F, 0.63F, 0.82F, 0.79F, {0.42F, 0.12F, 0.12F});
        const auto append_text = [&](float x, float y, const char* value,
                                     const std::array<float, 3>& color, float scale) {
            const auto glyph = [](char ch) -> std::array<std::uint8_t, 7> {
                switch (ch) {
                case 'A': return {14,17,17,31,17,17,17};
                case 'B': return {30,17,17,30,17,17,30};
                case 'C': return {14,17,16,16,16,17,14};
                case 'D': return {30,17,17,17,17,17,30};
                case 'E': return {31,16,16,30,16,16,31};
                case 'F': return {31,16,16,30,16,16,16};
                case 'G': return {14,17,16,23,17,17,15};
                case 'I': return {31,4,4,4,4,4,31};
                case 'L': return {16,16,16,16,16,16,31};
                case 'N': return {17,25,21,19,17,17,17};
                case 'O': return {14,17,17,17,17,17,14};
                case 'P': return {30,17,17,30,16,16,16};
                case 'R': return {30,17,17,30,20,18,17};
                case 'S': return {15,16,16,14,1,1,30};
                case 'T': return {31,4,4,4,4,4,4};
                case 'U': return {17,17,17,17,17,17,14};
                case 'V': return {17,17,17,17,17,10,4};
                case 'Y': return {17,17,10,4,4,4,4};
                default: return {};
                }
            };
            float cursor = x;
            for (const char* ch = value; *ch != '\0'; ++ch) {
                const auto rows = glyph(*ch);
                for (std::size_t row = 0U; row < rows.size(); ++row) {
                    for (std::size_t column = 0U; column < 5U; ++column) {
                        if ((rows[row] & static_cast<std::uint8_t>(1U << (4U - column))) == 0U) continue;
                        const float px = cursor + static_cast<float>(column) * scale;
                        const float py = y - static_cast<float>(row) * scale;
                        append_rect(ui, px, py, px + scale * 0.78F, py + scale * 0.78F, color);
                    }
                }
                cursor += scale * 6.0F;
            }
        };
        const char* mode_label = e.crafting.mode() == mineshaft::game::CraftingMode::Station
            ? "STATION" : (e.crafting.mode() == mineshaft::game::CraftingMode::Recovery
                ? "RECOVERY" : "PLAYER");
        append_text(-0.72F, 0.73F, "CRAFT", {0.94F, 0.91F, 0.78F}, 0.018F);
        append_text(-0.72F, 0.60F, mode_label, {0.55F, 0.78F, 0.88F}, 0.012F);
        append_text(0.66F, 0.69F, "CLOSE", {1.0F, 0.90F, 0.88F}, 0.009F);
        append_text(-0.70F, 0.43F, "GRID", {0.80F, 0.85F, 0.89F}, 0.010F);
        append_text(-0.70F, -0.28F, "BAG", {0.80F, 0.85F, 0.89F}, 0.010F);
        append_text(0.34F, 0.28F, "OUTPUT", {0.80F, 0.85F, 0.89F}, 0.010F);

        constexpr float cell = 0.16F;
        constexpr float gap = 0.045F;
        for (std::size_t slot = 0U; slot < e.crafting.grid().active_slot_count(); ++slot) {
            const auto dimension = static_cast<std::size_t>(e.crafting.grid().dimension());
            const float x = -0.70F + static_cast<float>(slot % dimension) * (cell + gap);
            const float y = 0.18F - static_cast<float>(slot / dimension) * (cell + gap);
            append_rect(ui, x, y, x + cell, y + cell, {0.035F, 0.045F, 0.055F});
            const auto& stack = e.crafting.grid().slots()[slot];
            const auto raw = static_cast<std::size_t>(stack.item);
            if (stack.count > 0U && raw < item_colors.size()) {
                append_rect(ui, x + 0.035F, y + 0.035F, x + 0.125F, y + 0.125F,
                            item_colors[raw]);
            }
        }
        for (std::size_t slot = 0U; slot < e.inventory.slots().size(); ++slot) {
            const float x = -0.70F + static_cast<float>(slot % 3U) * (cell + gap);
            const float y = -0.39F - static_cast<float>(slot / 3U) * (cell + gap);
            const bool selected = static_cast<int>(slot) == e.selected_crafting_inventory_slot;
            append_rect(ui, x, y, x + cell, y + cell,
                        selected ? std::array<float,3>{0.62F,0.42F,0.10F}
                                 : std::array<float,3>{0.035F,0.045F,0.055F});
            const auto& stack = e.inventory.slots()[slot];
            const auto raw = static_cast<std::size_t>(stack.item);
            if (stack.count > 0U && raw < item_colors.size())
                append_rect(ui, x + 0.035F, y + 0.035F, x + 0.125F, y + 0.125F,
                            item_colors[raw]);
        }
        append_rect(ui, 0.34F, -0.02F, 0.70F, 0.34F, {0.035F, 0.045F, 0.055F});
        mineshaft::game::CraftingMatch preview{};
        if (mineshaft::game::RecipeBook::match(e.crafting.grid(), preview)) {
            const auto raw = static_cast<std::size_t>(preview.output.item);
            if (raw < item_colors.size())
                append_rect(ui, 0.45F, 0.08F, 0.59F, 0.22F, item_colors[raw]);
            append_text(0.37F, -0.12F, "CRAFT", {0.93F, 0.87F, 0.66F}, 0.012F);
        } else {
            append_text(0.38F, 0.12F, "OUTPUT", {0.42F, 0.48F, 0.52F}, 0.010F);
        }
    } else {
        append_rect(ui, 0.78F, 0.70F, 0.96F, 0.88F, {0.11F, 0.17F, 0.20F});
        append_rect(ui, 0.80F, 0.72F, 0.94F, 0.86F, {0.25F, 0.43F, 0.48F});
    }

    glDisable(GL_DEPTH_TEST);
    glUniformMatrix4fv(e.mvp_location, 1, GL_FALSE, Mat4{{
        1.0F, 0.0F, 0.0F, 0.0F, 0.0F, 1.0F, 0.0F, 0.0F,
        0.0F, 0.0F, 1.0F, 0.0F, 0.0F, 0.0F, 0.0F, 1.0F}}.v.data());
    glBindVertexArray(e.ui_vao);
    glBindBuffer(GL_ARRAY_BUFFER, e.ui_vbo);
    glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(ui.size() * sizeof(TerrainVertex)),
                 ui.data(), GL_STREAM_DRAW);
    glDrawArrays(GL_TRIANGLES, 0, static_cast<GLsizei>(ui.size()));
    glBindVertexArray(0);
    glEnable(GL_DEPTH_TEST);

    if (eglSwapBuffers(e.display, e.surface) != EGL_TRUE) {
        const EGLint err = eglGetError();
        if (err == EGL_CONTEXT_LOST) LOGE("EGL context lost");
    }
}

void handle_command(android_app* app, int32_t command) {
    auto* e = static_cast<Engine*>(app->userData);
    if (e == nullptr) return;
    switch (command) {
    case APP_CMD_INIT_WINDOW:
        if (app->window != nullptr && e->display == EGL_NO_DISPLAY) create_display(*e);
        break;
    case APP_CMD_TERM_WINDOW:
        if (e->game) write_save(app, *e->game, *e->world, e->inventory, e->crafting);
        destroy_display(*e);
        break;
    case APP_CMD_GAINED_FOCUS: e->has_focus = true; break;
    case APP_CMD_LOST_FOCUS: e->has_focus = false; break;
    case APP_CMD_PAUSE:
    case APP_CMD_STOP:
        if (e->game) write_save(app, *e->game, *e->world, e->inventory, e->crafting);
        break;
    default: break;
    }
}

Touch* find_touch(Engine& e, int id) {
    for (auto& touch : e.touches) if (touch.active && touch.id == id) return &touch;
    return nullptr;
}

bool crafting_station_in_view(const Engine& e) {
    if (!e.game || !e.world) return false;
    const auto& player = e.game->player();
    const float cp = std::cos(player.pitch);
    const mineshaft::Vec3d eye{player.x, player.y + 1.62, player.z};
    const mineshaft::Vec3d direction{static_cast<double>(std::sin(player.yaw) * cp),
        static_cast<double>(std::sin(player.pitch)), static_cast<double>(-std::cos(player.yaw) * cp)};
    const mineshaft::RaycastQuery query{.origin = eye, .direction = direction,
        .max_distance = 6.0, .context = nullptr, .get_block = nullptr, .is_targetable = nullptr};
    mineshaft::BlockHit hit{};
    return e.world->raycast(query, hit) && hit.state ==
        static_cast<mineshaft::BlockStateId>(mineshaft::game::BlockId::CraftingTable);
}

void open_crafting(Engine& e) {
    const bool station = crafting_station_in_view(e);
    const bool opened = e.crafting.mode() == mineshaft::game::CraftingMode::Stashed
        ? e.crafting.resume_recovery()
        : (station ? e.crafting.open_station(true) : e.crafting.open_player());
    if (opened) {
        e.selected_crafting_inventory_slot = -1;
        e.move_forward = 0.0F;
        e.move_strafe = 0.0F;
        e.sprint_active = false;
        e.mine_held = false;
        e.jump_pending = false;
        e.mining.reset();
        for (auto& touch : e.touches) touch.active = false;
        const auto mode = e.crafting.mode();
        const char* label = mode == mineshaft::game::CraftingMode::Station ? "station 3x3"
            : (mode == mineshaft::game::CraftingMode::Recovery ? "recovery 3x3" : "player 2x2");
        LOGI("Crafting UI opened: %s", label);
    }
}

bool in_rect(float x, float y, float left, float bottom, float right, float top) {
    return x >= left && x <= right && y >= bottom && y <= top;
}

void handle_crafting_tap(Engine& e, float pixel_x, float pixel_y) {
    const float x = 2.0F * pixel_x / static_cast<float>(e.width) - 1.0F;
    const float y = 1.0F - 2.0F * pixel_y / static_cast<float>(e.height);
    if (in_rect(x, y, 0.62F, 0.63F, 0.82F, 0.79F)) {
        const auto result = e.crafting.close(e.inventory);
        if (result == mineshaft::game::SessionResult::Ok) {
            e.selected_crafting_inventory_slot = -1;
            LOGI("Crafting UI closed; grid contents returned");
        } else if (result == mineshaft::game::SessionResult::InventoryFull &&
                   e.crafting.suspend_recovery()) {
            e.selected_crafting_inventory_slot = -1;
            LOGI("Recovery grid stashed safely; player may free inventory space and reopen it");
        } else {
            LOGI("Crafting UI close blocked: inventory has no room");
        }
        return;
    }
    constexpr float cell = 0.16F;
    constexpr float gap = 0.045F;
    for (std::size_t slot = 0U; slot < e.crafting.grid().active_slot_count(); ++slot) {
        const auto dimension = static_cast<std::size_t>(e.crafting.grid().dimension());
        const float left = -0.70F + static_cast<float>(slot % dimension) * (cell + gap);
        const float bottom = 0.18F - static_cast<float>(slot / dimension) * (cell + gap);
        if (!in_rect(x, y, left, bottom, left + cell, bottom + cell)) continue;
        mineshaft::game::SessionResult result{};
        if (e.selected_crafting_inventory_slot >= 0) {
            const auto source_slot = static_cast<std::size_t>(e.selected_crafting_inventory_slot);
            const auto transfer_count = e.crafting.mode() == mineshaft::game::CraftingMode::Recovery
                ? e.inventory.slots()[source_slot].count : 1U;
            result = e.crafting.move_inventory_to_grid(e.inventory, source_slot, slot,
                static_cast<std::uint16_t>(transfer_count));
            if (result == mineshaft::game::SessionResult::Ok)
                e.selected_crafting_inventory_slot = -1;
        } else {
            const auto transfer_count = e.crafting.mode() == mineshaft::game::CraftingMode::Recovery
                ? e.crafting.grid().slots()[slot].count : 1U;
            result = e.crafting.move_grid_to_inventory(e.inventory, slot,
                static_cast<std::uint16_t>(transfer_count));
        }
        if (result != mineshaft::game::SessionResult::Ok)
            LOGI("Crafting grid transfer rejected (%u)", static_cast<unsigned int>(result));
        return;
    }
    for (std::size_t slot = 0U; slot < e.inventory.slots().size(); ++slot) {
        const float left = -0.70F + static_cast<float>(slot % 3U) * (cell + gap);
        const float top = -0.39F - static_cast<float>(slot / 3U) * (cell + gap) + cell;
        if (!in_rect(x, y, left, top - cell, left + cell, top)) continue;
        e.selected_crafting_inventory_slot = e.inventory.slots()[slot].item ==
            mineshaft::game::ItemId::None ? -1 : static_cast<int>(slot);
        return;
    }
    if (in_rect(x, y, 0.34F, -0.02F, 0.70F, 0.34F)) {
        const auto result = e.crafting.craft(e.inventory);
        LOGI("Craft action result=%u", static_cast<unsigned int>(result));
    }
}

int32_t handle_input(android_app* app, AInputEvent* event) {
    auto* e = static_cast<Engine*>(app->userData);
    if (e == nullptr || AInputEvent_getType(event) != AINPUT_EVENT_TYPE_MOTION) return 0;
    const int32_t action = AMotionEvent_getAction(event);
    const int32_t masked = action & AMOTION_EVENT_ACTION_MASK;
    const std::size_t pointer_index = static_cast<std::size_t>((action & AMOTION_EVENT_ACTION_POINTER_INDEX_MASK) >> AMOTION_EVENT_ACTION_POINTER_INDEX_SHIFT);
    const std::size_t count = AMotionEvent_getPointerCount(event);
    if (count == 0U || pointer_index >= count) return 0;
    const int id = AMotionEvent_getPointerId(event, pointer_index);
    const float x = AMotionEvent_getX(event, pointer_index);
    const float y = AMotionEvent_getY(event, pointer_index);

    if (e->crafting.is_open()) {
        if (masked == AMOTION_EVENT_ACTION_UP || masked == AMOTION_EVENT_ACTION_POINTER_UP)
            handle_crafting_tap(*e, x, y);
        return 1;
    }

    if (masked == AMOTION_EVENT_ACTION_DOWN || masked == AMOTION_EVENT_ACTION_POINTER_DOWN) {
        for (auto& touch : e->touches) {
            if (!touch.active) {
                touch = Touch{}; touch.active = true; touch.id = id;
                touch.start_x = touch.last_x = x; touch.start_y = touch.last_y = y;
                touch.down_at = std::chrono::steady_clock::now();
                touch.movement = x < static_cast<float>(e->width) * 0.43F;
                touch.crafting_candidate = !touch.movement &&
                    x > static_cast<float>(e->width) * 0.78F &&
                    y < static_cast<float>(e->height) * 0.22F;
                touch.jump_candidate = !touch.movement && x > static_cast<float>(e->width) * 0.78F && y > static_cast<float>(e->height) * 0.70F;
                touch.sprint_candidate = !touch.movement && x > static_cast<float>(e->width) * 0.78F &&
                    y > static_cast<float>(e->height) * 0.38F && y <= static_cast<float>(e->height) * 0.70F;
                if (touch.sprint_candidate) e->sprint_active = true;
                touch.hotbar_candidate = !touch.movement && x >= static_cast<float>(e->width) * 0.44F &&
                    x <= static_cast<float>(e->width) * 0.78F && y > static_cast<float>(e->height) * 0.84F;
                touch.mine_candidate = !touch.movement && x > static_cast<float>(e->width) * 0.50F &&
                    x <= static_cast<float>(e->width) * 0.78F && !touch.hotbar_candidate;
                if (touch.mine_candidate) e->mine_held = true;
                return 1;
            }
        }
        return 1;
    }

    if (masked == AMOTION_EVENT_ACTION_MOVE) {
        for (std::size_t i = 0U; i < count; ++i) {
            const int move_id = AMotionEvent_getPointerId(event, i);
            Touch* touch = find_touch(*e, move_id);
            if (touch == nullptr) continue;
            const float px = AMotionEvent_getX(event, i);
            const float py = AMotionEvent_getY(event, i);
            const float dx = px - touch->last_x;
            const float dy = py - touch->last_y;
            if ((px - touch->start_x) * (px - touch->start_x) +
                (py - touch->start_y) * (py - touch->start_y) > 36.0F) touch->moved = true;
            if (touch->movement) {
                const float stick_x = (px - touch->start_x) / 92.0F;
                const float stick_y = (py - touch->start_y) / 92.0F;
                e->move_strafe = std::clamp(stick_x, -1.0F, 1.0F);
                e->move_forward = std::clamp(-stick_y, -1.0F, 1.0F);
            } else if (!touch->jump_candidate && !touch->sprint_candidate &&
                       !touch->hotbar_candidate && !touch->crafting_candidate) {
                e->look_yaw -= dx * 0.0045F;
                e->look_pitch -= dy * 0.0037F;
            }
            touch->last_x = px; touch->last_y = py;
        }
        return 1;
    }

    if (masked == AMOTION_EVENT_ACTION_UP || masked == AMOTION_EVENT_ACTION_POINTER_UP ||
        masked == AMOTION_EVENT_ACTION_CANCEL) {
        Touch* touch = find_touch(*e, id);
        if (touch != nullptr) {
            const auto held = std::chrono::steady_clock::now() - touch->down_at;
            const bool short_tap = held < std::chrono::milliseconds(420) && !touch->moved;
            if (touch->crafting_candidate && short_tap) {
                open_crafting(*e);
            } else if (touch->jump_candidate) {
                if (short_tap) e->jump_pending = true;
                else if (!touch->moved) e->place_pending = true;
            } else if (touch->sprint_candidate) {
                e->sprint_active = false;
            } else if (touch->hotbar_candidate && !touch->moved) {
                const float start = static_cast<float>(e->width) * 0.44F;
                const float width = static_cast<float>(e->width) * 0.34F;
                const float relative = std::clamp((x - start) / width, 0.0F, 0.999F);
                const auto slot = static_cast<std::size_t>(relative * 9.0F);
                (void)e->inventory.select(slot);
            }
            if (touch->mine_candidate) e->mine_held = false;
            if (touch->movement) { e->move_forward = 0.0F; e->move_strafe = 0.0F; }
            touch->active = false;
        }
        if (masked == AMOTION_EVENT_ACTION_CANCEL) {
            e->move_forward = e->move_strafe = 0.0F;
            e->sprint_active = false;
            e->mine_held = false;
            e->mining.reset();
            for (auto& item : e->touches) item.active = false;
        }
        return 1;
    }
    return 1;
}

} // namespace

extern "C" void android_main(android_app* app) {
    app_dummy();
    Engine engine{};
    engine.app = app;
    SaveState saved{};
    const bool has_save = read_save(app, saved);
    const std::uint64_t seed = has_save ? saved.seed : kDefaultSeed;
    engine.game = std::make_unique<GameRuntime>(seed);
    if (has_save) {
        auto& p = engine.game->player_for_restore();
        p.x = saved.x; p.y = saved.y; p.z = saved.z; p.yaw = saved.yaw; p.pitch = saved.pitch;
        p.vertical_velocity = 0.0; p.grounded = true;
        engine.inventory = saved.inventory;
        (void)engine.game->survival_for_restore().restore(saved.survival);
        if (!engine.crafting.restore(saved.crafting, false)) {
            LOGE("Saved crafting session was invalid; starting with an empty session");
        }
    }
    engine.world = std::make_unique<mineshaft::game::VoxelWorld>(seed);
    if (!engine.world->generate()) {
        LOGE("Procedural voxel world generation failed");
        return;
    }
    if (has_save && !engine.world->restore_edits(saved.edits)) {
        LOGE("Some saved block edits were rejected; starting from generated terrain");
    }
    engine.mesh = engine.world->build_mesh();
    engine.fall_start_y = engine.game->player().y;
    engine.previous_frame = std::chrono::steady_clock::now();
    engine.last_save = engine.previous_frame;
    app->userData = &engine;
    app->onAppCmd = handle_command;
    app->onInputEvent = handle_input;
    LOGI("Mineshaft Native Android client starting; seed=%llu, voxel vertices=%zu, saved edits=%zu",
         static_cast<unsigned long long>(seed), engine.mesh.size(), engine.world->edits().size());

    while (true) {
        int events = 0;
        android_poll_source* source = nullptr;
        while (ALooper_pollOnce(engine.display == EGL_NO_DISPLAY ? -1 : 0, nullptr, &events,
                               reinterpret_cast<void**>(&source)) >= 0) {
            if (source != nullptr) source->process(app, source);
            if (app->destroyRequested != 0) break;
        }
        if (app->destroyRequested != 0) break;

        if (engine.display != EGL_NO_DISPLAY && engine.has_focus) {
            const auto now = std::chrono::steady_clock::now();
            double dt = std::chrono::duration<double>(now - engine.previous_frame).count();
            engine.previous_frame = now;
            if (engine.game->survival().snapshot().dead && engine.jump_pending) {
                engine.game->respawn();
                engine.fall_start_y = engine.game->player().y;
                engine.jump_pending = false;
            }
            if (engine.crafting.mode() == mineshaft::game::CraftingMode::Station) {
                (void)engine.crafting.refresh_station(crafting_station_in_view(engine), engine.inventory);
            }
            if (!engine.crafting.is_open()) {
            GameInput input{};
            input.move_forward = engine.move_forward;
            input.move_strafe = engine.move_strafe;
            input.sprint = engine.sprint_active;
            input.look_yaw = engine.look_yaw;
            input.look_pitch = engine.look_pitch;
            input.jump = engine.jump_pending;
            engine.look_yaw = engine.look_pitch = 0.0F;
            engine.jump_pending = false;
            const auto previous_player = engine.game->player();
            engine.game->update(input, dt);
            resolve_player_voxel_collision(engine, previous_player);
            apply_block_actions(engine);
            update_mining(engine, dt);
            }
            render(engine);
            if (now - engine.last_save > std::chrono::seconds(15)) {
                write_save(app, *engine.game, *engine.world, engine.inventory, engine.crafting);
                engine.last_save = now;
            }
        }
    }
    if (engine.game) write_save(app, *engine.game, *engine.world, engine.inventory, engine.crafting);
    destroy_display(engine);
    app->userData = nullptr;
}
