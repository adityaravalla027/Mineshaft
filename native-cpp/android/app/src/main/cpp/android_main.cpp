#include "mineshaft/game/game_runtime.hpp"

#include <android/log.h>
#include <android/native_activity.h>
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
            for (int k = 0; k < 4; ++k) value += a.v[k * 4 + row] * b.v[column * 4 + k];
            out.v[column * 4 + row] = value;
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
    for (const unsigned char byte : text) {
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
    if (payload.empty() || checksum_line.empty()) return false;
    unsigned long stored = 0;
    try { stored = std::stoul(checksum_line, nullptr, 16); } catch (...) { return false; }
    if (crc32c(payload) != static_cast<std::uint32_t>(stored)) return false;
    std::istringstream input(payload);
    std::string magic;
    int version = 0;
    SaveState candidate{};
    if (!(input >> magic >> version >> candidate.seed >> candidate.x >> candidate.y
                >> candidate.z >> candidate.yaw >> candidate.pitch)) return false;
    if (magic != "MINESHAFT_NATIVE_SAVE" || version != 1 ||
        !std::isfinite(candidate.x) || !std::isfinite(candidate.y) || !std::isfinite(candidate.z) ||
        !std::isfinite(candidate.yaw) || !std::isfinite(candidate.pitch) ||
        std::abs(candidate.x) > 1.0e7 || std::abs(candidate.z) > 1.0e7 ||
        candidate.y < -128.0 || candidate.y > 512.0) return false;
    output = candidate;
    return true;
}

void write_save(const android_app* app, const GameRuntime& game) {
    const auto& p = game.player();
    std::ostringstream payload;
    payload.precision(17);
    payload << "MINESHAFT_NATIVE_SAVE 1 " << game.world_seed() << ' '
            << p.x << ' ' << p.y << ' ' << p.z << ' ' << p.yaw << ' ' << p.pitch;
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
    bool jump_candidate{};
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
    EGLSurface surface{EGL_NO_SURFACE};
    EGLContext context{EGL_NO_CONTEXT};
    EGLConfig config{};
    GLuint program{};
    GLuint vao{};
    GLuint vbo{};
    GLint mvp_location{-1};
    GLsizei vertex_count{};
    int width{1};
    int height{1};
    std::vector<TerrainVertex> mesh;
    std::unique_ptr<GameRuntime> game;
    std::array<Touch, 10> touches{};
    float move_forward{};
    float move_strafe{};
    float look_yaw{};
    float look_pitch{};
    bool jump_pending{};
    bool has_focus{};
    bool saved{};
    std::chrono::steady_clock::time_point previous_frame{};
    std::chrono::steady_clock::time_point last_save{};
};

bool create_display(Engine& e) {
    e.display = eglGetDisplay(EGL_DEFAULT_DISPLAY);
    if (e.display == EGL_NO_DISPLAY || eglInitialize(e.display, nullptr, nullptr) != EGL_TRUE) {
        LOGE("EGL display initialization failed"); return false;
    }
    const EGLint attributes[] = {
        EGL_RENDERABLE_TYPE, EGL_OPENGL_ES3_BIT,
        EGL_SURFACE_TYPE, EGL_WINDOW_BIT,
        EGL_RED_SIZE, 8, EGL_GREEN_SIZE, 8, EGL_BLUE_SIZE, 8, EGL_ALPHA_SIZE, 8,
        EGL_DEPTH_SIZE, 16, EGL_NONE
    };
    EGLint count = 0;
    if (eglChooseConfig(e.display, attributes, &e.config, 1, &count) != EGL_TRUE || count < 1) {
        LOGE("No EGL ES3 window config found"); return false;
    }
    EGLint format = 0;
    eglGetConfigAttrib(e.display, e.config, EGL_NATIVE_VISUAL_ID, &format);
    ANativeWindow_setBuffersGeometry(e.app->window, 0, 0, format);
    const EGLint context_attributes[] = {EGL_CONTEXT_CLIENT_VERSION, 3, EGL_NONE};
    e.surface = eglCreateWindowSurface(e.display, e.config, e.app->window, nullptr);
    e.context = eglCreateContext(e.display, e.config, EGL_NO_CONTEXT, context_attributes);
    if (e.surface == EGL_NO_SURFACE || e.context == EGL_NO_CONTEXT ||
        eglMakeCurrent(e.display, e.surface, e.surface, e.context) != EGL_TRUE) {
        LOGE("EGL window/context creation failed"); return false;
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
    if (e.program == 0U) return false;
    e.mvp_location = glGetUniformLocation(e.program, "uMvp");
    glGenVertexArrays(1, &e.vao);
    glGenBuffers(1, &e.vbo);
    glBindVertexArray(e.vao);
    glBindBuffer(GL_ARRAY_BUFFER, e.vbo);
    glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(e.mesh.size() * sizeof(TerrainVertex)),
                 e.mesh.data(), GL_STATIC_DRAW);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(TerrainVertex),
                          reinterpret_cast<void*>(offsetof(TerrainVertex, x)));
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, sizeof(TerrainVertex),
                          reinterpret_cast<void*>(offsetof(TerrainVertex, r)));
    glBindVertexArray(0);
    e.vertex_count = static_cast<GLsizei>(e.mesh.size());
    LOGI("Native GLES3 renderer ready: %dx%d, %d terrain vertices", e.width, e.height, e.vertex_count);
    return true;
}

void destroy_display(Engine& e) {
    if (e.display != EGL_NO_DISPLAY) eglMakeCurrent(e.display, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
    if (e.vbo != 0U) glDeleteBuffers(1, &e.vbo);
    if (e.vao != 0U) glDeleteVertexArrays(1, &e.vao);
    if (e.program != 0U) glDeleteProgram(e.program);
    e.vbo = e.vao = e.program = 0U;
    if (e.display != EGL_NO_DISPLAY && e.context != EGL_NO_CONTEXT) eglDestroyContext(e.display, e.context);
    if (e.display != EGL_NO_DISPLAY && e.surface != EGL_NO_SURFACE) eglDestroySurface(e.display, e.surface);
    if (e.display != EGL_NO_DISPLAY) eglTerminate(e.display);
    e.display = EGL_NO_DISPLAY; e.context = EGL_NO_CONTEXT; e.surface = EGL_NO_SURFACE;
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
    glBindVertexArray(0);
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
        if (e->game) write_save(app, *e->game);
        destroy_display(*e);
        break;
    case APP_CMD_GAINED_FOCUS: e->has_focus = true; break;
    case APP_CMD_LOST_FOCUS: e->has_focus = false; break;
    case APP_CMD_PAUSE:
    case APP_CMD_STOP:
        if (e->game) write_save(app, *e->game);
        break;
    default: break;
    }
}

Touch* find_touch(Engine& e, int id) {
    for (auto& touch : e.touches) if (touch.active && touch.id == id) return &touch;
    return nullptr;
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

    if (masked == AMOTION_EVENT_ACTION_DOWN || masked == AMOTION_EVENT_ACTION_POINTER_DOWN) {
        for (auto& touch : e->touches) {
            if (!touch.active) {
                touch = Touch{}; touch.active = true; touch.id = id;
                touch.start_x = touch.last_x = x; touch.start_y = touch.last_y = y;
                touch.down_at = std::chrono::steady_clock::now();
                touch.movement = x < static_cast<float>(e->width) * 0.43F;
                touch.jump_candidate = !touch.movement && x > static_cast<float>(e->width) * 0.76F && y > static_cast<float>(e->height) * 0.70F;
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
            if (touch->movement) {
                const float stick_x = (px - touch->start_x) / 92.0F;
                const float stick_y = (py - touch->start_y) / 92.0F;
                e->move_strafe = std::clamp(stick_x, -1.0F, 1.0F);
                e->move_forward = std::clamp(-stick_y, -1.0F, 1.0F);
            } else if (!touch->jump_candidate) {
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
            if (touch->jump_candidate) e->jump_pending = true;
            if (touch->movement) { e->move_forward = 0.0F; e->move_strafe = 0.0F; }
            touch->active = false;
        }
        if (masked == AMOTION_EVENT_ACTION_CANCEL) {
            e->move_forward = e->move_strafe = 0.0F;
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
    }
    engine.mesh = engine.game->build_terrain_mesh(0, 0, 40U);
    engine.previous_frame = std::chrono::steady_clock::now();
    engine.last_save = engine.previous_frame;
    app->userData = &engine;
    app->onAppCmd = handle_command;
    app->onInputEvent = handle_input;
    LOGI("Mineshaft Native Android client starting; seed=%llu, terrain vertices=%zu",
         static_cast<unsigned long long>(seed), engine.mesh.size());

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
            GameInput input{};
            input.move_forward = engine.move_forward;
            input.move_strafe = engine.move_strafe;
            input.look_yaw = engine.look_yaw;
            input.look_pitch = engine.look_pitch;
            input.jump = engine.jump_pending;
            engine.look_yaw = engine.look_pitch = 0.0F;
            engine.jump_pending = false;
            engine.game->update(input, dt);
            render(engine);
            if (now - engine.last_save > std::chrono::seconds(15)) {
                write_save(app, *engine.game);
                engine.last_save = now;
            }
        }
    }
    if (engine.game) write_save(app, *engine.game);
    destroy_display(engine);
    app->userData = nullptr;
}