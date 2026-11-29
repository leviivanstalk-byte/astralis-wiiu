#include <SDL.h>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

namespace {

constexpr int SCREEN_W = 1280;
constexpr int SCREEN_H = 720;
constexpr float PI = 3.14159265f;

struct Vec3 {
    float x = 0, y = 0, z = 0;
    Vec3 operator+(const Vec3& o) const { return {x + o.x, y + o.y, z + o.z}; }
    Vec3 operator-(const Vec3& o) const { return {x - o.x, y - o.y, z - o.z}; }
    Vec3 operator*(float s) const { return {x * s, y * s, z * s}; }
};

inline float dot3(const Vec3& a, const Vec3& b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
inline Vec3 cross3(const Vec3& a, const Vec3& b) {
    return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}
inline float len3(const Vec3& v) { return std::sqrt(dot3(v, v)); }
inline Vec3 norm3(const Vec3& v) {
    float l = len3(v);
    return (l > 1e-5f) ? v * (1.0f / l) : Vec3{0, 1, 0};
}

struct Color4 { uint8_t r, g, b, a; };

struct Tri3D {
    Vec3 v0, v1, v2;
    Color4 col;
    bool unlit = false;
};

struct ScreenTri {
    float x0, y0, x1, y1, x2, y2;
    float depth;
    Color4 col;
};

// ---------------- BUILT-IN 5x7 PIXEL FONT (NO .TTF NEEDED) ----------------
const uint8_t* glyph5x7(char c) {
    if (c >= 'a' && c <= 'z') c = char(c - 'a' + 'A');
    static const uint8_t SPACE[7] = {0,0,0,0,0,0,0};
    static const uint8_t QUEST[7] = {14,17,2,4,4,0,4};
    static const uint8_t EXCLAIM[7] = {4,4,4,4,4,0,4};
    static const uint8_t DOT[7] = {0,0,0,0,0,0,4};
    static const uint8_t COMMA[7] = {0,0,0,0,0,4,8};
    static const uint8_t COLON[7] = {0,4,0,0,0,4,0};
    static const uint8_t DASH[7] = {0,0,0,31,0,0,0};
    static const uint8_t SLASH[7] = {1,2,4,4,8,16,0};
    static const uint8_t LPAREN[7] = {2,4,8,8,8,4,2};
    static const uint8_t RPAREN[7] = {8,4,2,2,2,4,8};
    static const uint8_t APOS[7] = {4,4,8,0,0,0,0};
    static const uint8_t DIGITS[10][7] = {
        {14,17,19,21,25,17,14},{4,12,4,4,4,4,14},{14,17,1,6,8,16,31},
        {30,1,1,14,1,1,30},{2,6,10,18,31,2,2},{31,16,30,1,1,17,14},
        {14,16,30,17,17,17,14},{31,1,2,4,8,8,8},{14,17,17,14,17,17,14},
        {14,17,17,15,1,1,14}
    };
    static const uint8_t LETTERS[26][7] = {
        {14,17,17,31,17,17,17},{30,17,17,30,17,17,30},{14,17,16,16,16,17,14},
        {30,17,17,17,17,17,30},{31,16,16,30,16,16,31},{31,16,16,30,16,16,16},
        {14,17,16,23,17,17,15},{17,17,17,31,17,17,17},{14,4,4,4,4,4,14},
        {7,2,2,2,18,18,12},{17,18,20,24,20,18,17},{16,16,16,16,16,16,31},
        {17,27,21,21,17,17,17},{17,25,21,19,17,17,17},{14,17,17,17,17,17,14},
        {30,17,17,30,16,16,16},{14,17,17,17,21,18,13},{30,17,17,30,20,18,17},
        {14,17,16,14,1,17,14},{31,4,4,4,4,4,4},{17,17,17,17,17,17,14},
        {17,17,17,17,17,10,4},{17,17,17,21,21,27,17},{17,17,10,4,10,17,17},
        {17,17,10,4,4,4,4},{31,1,2,4,8,16,31}
    };
    if (c >= 'A' && c <= 'Z') return LETTERS[c - 'A'];
    if (c >= '0' && c <= '9') return DIGITS[c - '0'];
    switch (c) {
        case '!': return EXCLAIM; case '?': return QUEST; case '.': return DOT;
        case ',': return COMMA;   case ':': return COLON; case '-': return DASH;
        case '/': return SLASH;   case '(': return LPAREN; case ')': return RPAREN;
        case '\'': return APOS;
        default: return SPACE;
    }
}

void drawText(SDL_Renderer* ren, int x, int y, int scale, Color4 col, const std::string& text) {
    SDL_SetRenderDrawColor(ren, col.r, col.g, col.b, col.a);
    int cx = x;
    for (char ch : text) {
        if (ch == '\n') { y += 9 * scale; cx = x; continue; }
        const uint8_t* g = glyph5x7(ch);
        for (int row = 0; row < 7; ++row) {
            for (int colBit = 0; colBit < 5; ++colBit) {
                if (g[row] & (1 << (4 - colBit))) {
                    SDL_Rect r{cx + colBit * scale, y + row * scale, scale, scale};
                    SDL_RenderFillRect(ren, &r);
                }
            }
        }
        cx += 6 * scale;
    }
}

// ---------------- PROCEDURAL SDL2 SYNTHESIZER ----------------
struct SynthVoice {
    bool active = false;
    float phase = 0.0f;
    float freq = 440.0f;
    float freqSlide = 0.0f;
    float life = 0.0f;
    float maxLife = 0.2f;
    float vol = 0.25f;
    int wave = 0; // 0=square, 1=sine, 2=noise
};

struct AudioState {
    SynthVoice voices[8];
    uint32_t rng = 0x12345678u;
    void trigger(float freq, float slide, float dur, float vol, int wave) {
        for (auto& v : voices) {
            if (!v.active) {
                v.active = true; v.phase = 0.0f; v.freq = freq;
                v.freqSlide = slide; v.life = 0.0f; v.maxLife = dur;
                v.vol = vol; v.wave = wave;
                return;
            }
        }
    }
} gAudio;

void audioCallback(void*, Uint8* stream, int len) {
    auto* out = reinterpret_cast<int16_t*>(stream);
    int samples = len / int(sizeof(int16_t));
    constexpr float dt = 1.0f / 44100.0f;
    for (int i = 0; i < samples; ++i) {
        float mix = 0.0f;
        for (auto& v : gAudio.voices) {
            if (!v.active) continue;
            v.life += dt;
            if (v.life >= v.maxLife) { v.active = false; continue; }
            float env = 1.0f - (v.life / v.maxLife);
            v.freq += v.freqSlide * dt;
            if (v.freq < 40.0f) v.freq = 40.0f;
            v.phase += v.freq * dt;
            if (v.phase >= 1.0f) v.phase -= 1.0f;
            float s = 0.0f;
            if (v.wave == 0) s = (v.phase < 0.5f) ? 1.0f : -1.0f;
            else if (v.wave == 1) s = std::sin(v.phase * 2.0f * PI);
            else {
                gAudio.rng = gAudio.rng * 1664525u + 1013904223u;
                s = (float(gAudio.rng & 0xFFFF) / 32768.0f) - 1.0f;
            }
            mix += s * env * v.vol;
        }
        mix = std::max(-0.9f, std::min(0.9f, mix));
        out[i] = static_cast<int16_t>(mix * 22000.0f);
    }
}

void playSfx(int id) {
    if (id == 0) gAudio.trigger(320.0f, 950.0f, 0.16f, 0.25f, 0);        // Jump
    else if (id == 1) {                                                  // Shard
        gAudio.trigger(660.0f, 0.0f, 0.12f, 0.25f, 1);
        gAudio.trigger(990.0f, 200.0f, 0.22f, 0.25f, 1);
    } else if (id == 2) gAudio.trigger(240.0f, -500.0f, 0.18f, 0.30f, 2);// Dash/Hit
    else if (id == 3) {                                                  // Powerup
        gAudio.trigger(440.0f, 600.0f, 0.25f, 0.25f, 0);
        gAudio.trigger(880.0f, 400.0f, 0.35f, 0.25f, 1);
    } else if (id == 4) gAudio.trigger(160.0f, -300.0f, 0.28f, 0.35f, 0);// Hurt
}

// ---------------- 3D RASTERIZER & MESH BUILDERS ----------------
void drawFilledTri(SDL_Renderer* ren, const ScreenTri& t) {
#if SDL_VERSION_ATLEAST(2, 0, 18)
    SDL_Vertex verts[3] = {
        {{t.x0, t.y0}, {t.col.r, t.col.g, t.col.b, t.col.a}, {0, 0}},
        {{t.x1, t.y1}, {t.col.r, t.col.g, t.col.b, t.col.a}, {0, 0}},
        {{t.x2, t.y2}, {t.col.r, t.col.g, t.col.b, t.col.a}, {0, 0}},
    };
    SDL_RenderGeometry(ren, nullptr, verts, 3, nullptr, 0);
#else
    // Scanline fallback for older SDL2
    struct P { float x, y; } p[3] = {{t.x0, t.y0}, {t.x1, t.y1}, {t.x2, t.y2}};
    if (p[0].y > p[1].y) std::swap(p[0], p[1]);
    if (p[1].y > p[2].y) std::swap(p[1], p[2]);
    if (p[0].y > p[1].y) std::swap(p[0], p[1]);
    SDL_SetRenderDrawColor(ren, t.col.r, t.col.g, t.col.b, t.col.a);
    int yStart = std::max(0, int(std::ceil(p[0].y)));
    int yEnd = std::min(SCREEN_H - 1, int(std::floor(p[2].y)));
    for (int y = yStart; y <= yEnd; ++y) {
        float xA = p[0].x + (p[2].x - p[0].x) * ((y - p[0].y) / std::max(0.001f, p[2].y - p[0].y));
        float xB = (y < p[1].y)
            ? p[0].x + (p[1].x - p[0].x) * ((y - p[0].y) / std::max(0.001f, p[1].y - p[0].y))
            : p[1].x + (p[2].x - p[1].x) * ((y - p[1].y) / std::max(0.001f, p[2].y - p[1].y));
        if (xA > xB) std::swap(xA, xB);
        SDL_RenderDrawLine(ren, int(xA), y, int(xB), y);
    }
#endif
}

void addQuad(std::vector<Tri3D>& out, Vec3 a, Vec3 b, Vec3 c, Vec3 d, Color4 col, bool unlit = false) {
    out.push_back({a, b, c, col, unlit});
    out.push_back({a, c, d, col, unlit});
}

void addBox(std::vector<Tri3D>& out, Vec3 center, Vec3 half, Color4 topCol, Color4 sideCol) {
    Vec3 p[8] = {
        {center.x - half.x, center.y - half.y, center.z - half.z},
        {center.x + half.x, center.y - half.y, center.z - half.z},
        {center.x + half.x, center.y + half.y, center.z - half.z},
        {center.x - half.x, center.y + half.y, center.z - half.z},
        {center.x - half.x, center.y - half.y, center.z + half.z},
        {center.x + half.x, center.y - half.y, center.z + half.z},
        {center.x + half.x, center.y + half.y, center.z + half.z},
        {center.x - half.x, center.y + half.y, center.z + half.z}
    };
    addQuad(out, p[3], p[2], p[6], p[7], topCol); // Top
    addQuad(out, p[4], p[5], p[1], p[0], sideCol); // Bottom
    addQuad(out, p[0], p[1], p[2], p[3], sideCol); // Back
    addQuad(out, p[5], p[4], p[7], p[6], sideCol); // Front
    addQuad(out, p[4], p[0], p[3], p[7], sideCol); // Left
    addQuad(out, p[1], p[5], p[6], p[2], sideCol); // Right
}

void addDiamond(std::vector<Tri3D>& out, Vec3 c, float r, float h, float rotY, Color4 col) {
    Vec3 top{c.x, c.y + h, c.z};
    Vec3 bot{c.x, c.y - h, c.z};
    Vec3 ring[4];
    for (int i = 0; i < 4; ++i) {
        float a = rotY + i * (PI * 0.5f);
        ring[i] = {c.x + std::cos(a) * r, c.y, c.z + std::sin(a) * r};
    }
    for (int i = 0; i < 4; ++i) {
        int n = (i + 1) % 4;
        out.push_back({top, ring[n], ring[i], col, false});
        out.push_back({bot, ring[i], ring[n], col, false});
    }
}

// ---------------- GAME ENTITIES ----------------
struct Platform {
    Vec3 pos, half;
    Color4 top, side;
    bool moving = false;
    Vec3 basePos;
    float ampX = 0, ampY = 0, speed = 1.0f;
};

struct StarShard { Vec3 pos; bool collected = false; bool isMedal = false; };
struct PowerOrb { Vec3 pos; int type; float cooldown = 0; }; // 1=Kitsune, 2=Crane
struct Enemy { Vec3 pos, home; float dir = 1.0f; bool alive = true; float bob = 0; };

enum class GameMode { TITLE, CUTSCENE, PLAY, VICTORY };
enum class PowerUp { NONE = 0, KITSUNE = 1, CRANE = 2 };

struct GameWorld {
    GameMode mode = GameMode::TITLE;
    int cutStep = 0;
    float time = 0.0f;

    Vec3 playerPos{0, 2.5f, 0};
    Vec3 playerVel{0, 0, 0};
    float playerYaw = 0.0f;
    bool grounded = false;
    float coyoteTimer = 0.0f;
    float dashTimer = 0.0f;
    int airDashesLeft = 1;
    int hp = 5;
    int shards = 0;
    PowerUp power = PowerUp::NONE;
    Vec3 scarfTrail[4]{};

    float camYaw = 0.0f;
    float camPitch = 0.36f;
    Vec3 camPos{0, 6, -12};
    std::string pipHint = "COLLECT 8 STAR SHARDS AND DEFEAT THE SHRINE GUARDIAN!";
    float hintTimer = 6.0f;

    // Boss (O-Kitsune Automaton on the summit)
    Vec3 bossPos{0, 14.2f, 72.0f};
    float bossVelY = 0.0f;
    int bossHp = 3;
    float bossTimer = 0.0f;
    float bossHurtFlash = 0.0f;

    std::vector<Platform> plats;
    std::vector<StarShard> items;
    std::vector<PowerOrb> orbs;
    std::vector<Enemy> enemies;

    void resetWorld() {
        time = 0; playerPos = {0, 2.5f, 0}; playerVel = {0, 0, 0};
        playerYaw = 0; grounded = false; hp = 5; shards = 0;
        power = PowerUp::NONE; dashTimer = 0; airDashesLeft = 1;
        for (auto& s : scarfTrail) s = playerPos;
        camYaw = 0; camPitch = 0.35f;
        bossPos = {0, 14.0f, 72.0f}; bossVelY = 0; bossHp = 3; bossTimer = 0; bossHurtFlash = 0;
        pipHint = "HOLD B/SHIFT + JUMP FOR A LONG JUMP! TAP Y/Q FOR HINTS";
        hintTimer = 6.0f;

        plats.clear(); items.clear(); orbs.clear(); enemies.clear();

        // 1A: Sakura Village Terrace
        plats.push_back({{0, 0, 0}, {7, 1.0f, 7}, {110, 205, 115, 255}, {120, 85, 65, 255}});
        plats.push_back({{-5.5f, 2.0f, 3.0f}, {1.6f, 1.2f, 1.6f}, {255, 165, 195, 255}, {175, 95, 125, 255}}); // Sakura tree canopy
        plats.push_back({{5.0f, 1.8f, -2.0f}, {2.0f, 1.0f, 2.0f}, {235, 210, 160, 255}, {140, 100, 75, 255}});

        // 1B: Windmill Sky-Bridges (moving platforms)
        plats.push_back({{0, 1.0f, 12.0f}, {2.5f, 0.6f, 2.5f}, {245, 175, 205, 255}, {140, 95, 115, 255}, true, {0,1.0f,12.0f}, 3.5f, 0, 1.4f});
        plats.push_back({{0, 2.5f, 21.0f}, {4.5f, 0.8f, 4.5f}, {120, 215, 125, 255}, {115, 85, 65, 255}});
        plats.push_back({{-7.5f, 4.0f, 21.0f}, {2.5f, 0.6f, 2.5f}, {255, 215, 110, 255}, {150, 115, 60, 255}});
        plats.push_back({{8.0f, 4.5f, 21.0f}, {2.5f, 0.6f, 2.5f}, {255, 160, 190, 255}, {150, 90, 110, 255}});

        // 1C: Blossom Gauntlet (3D World style obstacle stepping stones)
        plats.push_back({{0, 4.0f, 31.0f}, {2.2f, 0.6f, 2.2f}, {135, 215, 255, 255}, {75, 120, 165, 255}});
        plats.push_back({{0, 5.5f, 38.0f}, {2.2f, 0.6f, 2.2f}, {255, 175, 205, 255}, {145, 90, 110, 255}, true, {0,5.5f,38.0f}, 0, 1.8f, 1.8f});
        plats.push_back({{0, 7.5f, 46.0f}, {5.0f, 0.8f, 4.0f}, {115, 210, 120, 255}, {115, 85, 65, 255}});
        plats.push_back({{0, 9.5f, 55.5f}, {2.4f, 0.6f, 2.4f}, {255, 175, 205, 255}, {145, 90, 110, 255}});

        // 1D: Shrine Summit (Boss Arena)
        plats.push_back({{0, 11.0f, 72.0f}, {10.5f, 1.2f, 10.5f}, {245, 235, 225, 255}, {175, 65, 75, 255}});
        // Torii Pillars
        plats.push_back({{-4.0f, 14.5f, 62.5f}, {0.6f, 2.8f, 0.6f}, {225, 55, 65, 255}, {165, 35, 45, 255}});
        plats.push_back({{ 4.0f, 14.5f, 62.5f}, {0.6f, 2.8f, 0.6f}, {225, 55, 65, 255}, {165, 35, 45, 255}});
        plats.push_back({{ 0.0f, 17.5f, 62.5f}, {5.6f, 0.5f, 0.7f}, {235, 65, 75, 255}, {175, 40, 50, 255}});

        // Collectibles (8 Star Shards + 1 Summit Medal)
        items.push_back({{-5.5f, 4.2f, 3.0f}, false, false});
        items.push_back({{ 5.0f, 3.8f,-2.0f}, false, false});
        items.push_back({{ 0.0f, 2.7f, 12.0f}, false, false});
        items.push_back({{-7.5f, 5.8f, 21.0f}, false, false});
        items.push_back({{ 8.0f, 6.2f, 21.0f}, false, false});
        items.push_back({{ 0.0f, 5.8f, 31.0f}, false, false});
        items.push_back({{ 0.0f, 9.5f, 46.0f}, false, false});
        items.push_back({{ 0.0f, 11.4f,55.5f}, false, false});
        items.push_back({{ 0.0f, 19.2f,62.5f}, false, true}); // Secret Chrono Medal atop Torii!

        // Power-Up Orbs
        orbs.push_back({{-2.5f, 2.1f, 3.5f}, 1, 0});  // Kitsune Flare near Village
        orbs.push_back({{ 2.5f, 4.3f, 21.0f}, 2, 0}); // Origami Crane on Isle 1B
        orbs.push_back({{-3.2f, 9.4f, 46.0f}, 1, 0}); // Kitsune Flare before Summit

        // Acorn-Bop Enemies
        enemies.push_back({{0, 4.2f, 21.0f}, {0, 4.2f, 21.0f}, 1.0f, true, 0});
        enemies.push_back({{-2.5f, 9.1f, 46.0f}, {-2.5f, 9.1f, 46.0f}, -1.0f, true, 1.5f});
    }
};

struct InputState {
    float moveX = 0, moveY = 0;
    float camX = 0, camY = 0;
    bool jumpPressed = false, jumpHeld = false;
    bool dashPressed = false, slamPressed = false, hintPressed = false;
    bool prevJump = false, prevDash = false, prevSlam = false, prevHint = false;
};

void pollInputs(InputState& in, SDL_GameController* pad, bool& quit) {
    bool curJump = false, curDash = false, curSlam = false, curHint = false;
    in.moveX = in.moveY = in.camX = in.camY = 0.0f;

    SDL_Event e;
    while (SDL_PollEvent(&e)) {
        if (e.type == SDL_QUIT) quit = true;
        if (e.type == SDL_FINGERDOWN) {
            if (e.tfinger.x > 0.5f) curHint = true;
            else curJump = true;
        }
    }

    const uint8_t* k = SDL_GetKeyboardState(nullptr);
    if (k[SDL_SCANCODE_ESCAPE]) quit = true;
    if (k[SDL_SCANCODE_A] || k[SDL_SCANCODE_LEFT])  in.moveX -= 1.0f;
    if (k[SDL_SCANCODE_D] || k[SDL_SCANCODE_RIGHT]) in.moveX += 1.0f;
    if (k[SDL_SCANCODE_W] || k[SDL_SCANCODE_UP])    in.moveY += 1.0f;
    if (k[SDL_SCANCODE_S] || k[SDL_SCANCODE_DOWN])  in.moveY -= 1.0f;
    if (k[SDL_SCANCODE_J]) in.camX -= 1.0f;
    if (k[SDL_SCANCODE_L]) in.camX += 1.0f;
    if (k[SDL_SCANCODE_SPACE] || k[SDL_SCANCODE_RETURN]) curJump = true;
    if (k[SDL_SCANCODE_LSHIFT] || k[SDL_SCANCODE_Z])     curDash = true;
    if (k[SDL_SCANCODE_E] || k[SDL_SCANCODE_X])          curSlam = true;
    if (k[SDL_SCANCODE_Q] || k[SDL_SCANCODE_H])          curHint = true;

    if (pad) {
        auto axis = [&](SDL_GameControllerAxis a) {
            float v = SDL_GameControllerGetAxis(pad, a) / 32767.0f;
            return (std::fabs(v) < 0.18f) ? 0.0f : v;
        };
        float lx = axis(SDL_CONTROLLER_AXIS_LEFTX);
        float ly = -axis(SDL_CONTROLLER_AXIS_LEFTY);
        float rx = axis(SDL_CONTROLLER_AXIS_RIGHTX);
        float ry = axis(SDL_CONTROLLER_AXIS_RIGHTY);
        if (std::fabs(lx) > 0.01f) in.moveX = lx;
        if (std::fabs(ly) > 0.01f) in.moveY = ly;
        in.camX += rx; in.camY += ry;
        if (SDL_GameControllerGetButton(pad, SDL_CONTROLLER_BUTTON_DPAD_LEFT))  in.moveX = -1;
        if (SDL_GameControllerGetButton(pad, SDL_CONTROLLER_BUTTON_DPAD_RIGHT)) in.moveX =  1;
        if (SDL_GameControllerGetButton(pad, SDL_CONTROLLER_BUTTON_DPAD_UP))    in.moveY =  1;
        if (SDL_GameControllerGetButton(pad, SDL_CONTROLLER_BUTTON_DPAD_DOWN))  in.moveY = -1;

        if (SDL_GameControllerGetButton(pad, SDL_CONTROLLER_BUTTON_A)) curJump = true;
        if (SDL_GameControllerGetButton(pad, SDL_CONTROLLER_BUTTON_B) ||
            SDL_GameControllerGetButton(pad, SDL_CONTROLLER_BUTTON_X)) curDash = true;
        if (SDL_GameControllerGetButton(pad, SDL_CONTROLLER_BUTTON_RIGHTSHOULDER) ||
            SDL_GameControllerGetButton(pad, SDL_CONTROLLER_BUTTON_LEFTSHOULDER)) curSlam = true;
        if (SDL_GameControllerGetButton(pad, SDL_CONTROLLER_BUTTON_Y)) curHint = true;
        if (SDL_GameControllerGetButton(pad, SDL_CONTROLLER_BUTTON_START) &&
            SDL_GameControllerGetButton(pad, SDL_CONTROLLER_BUTTON_BACK)) quit = true;
    }

    in.jumpPressed = curJump && !in.prevJump;
    in.dashPressed = curDash && !in.prevDash;
    in.slamPressed = curSlam && !in.prevSlam;
    in.hintPressed = curHint && !in.prevHint;
    in.jumpHeld = curJump;
    in.prevJump = curJump; in.prevDash = curDash; in.prevSlam = curSlam; in.prevHint = curHint;
}

void updateWorld(GameWorld& w, const InputState& in, float dt) {
    w.time += dt;
    if (w.hintTimer > 0) w.hintTimer -= dt;

    if (w.mode == GameMode::TITLE) {
        w.camYaw = w.time * 0.35f;
        if (in.jumpPressed) { w.mode = GameMode::CUTSCENE; w.cutStep = 0; playSfx(1); }
        return;
    }
    if (w.mode == GameMode::CUTSCENE) {
        if (in.jumpPressed) {
            w.cutStep++;
            playSfx(0);
            if (w.cutStep >= 4) w.mode = GameMode::PLAY;
        }
        return;
    }
    if (w.mode == GameMode::VICTORY) {
        w.camYaw += dt * 0.6f;
        if (in.jumpPressed) { w.resetWorld(); w.mode = GameMode::PLAY; }
        return;
    }

    // Moving platforms
    for (auto& p : w.plats) {
        if (!p.moving) continue;
        p.pos.x = p.basePos.x + std::sin(w.time * p.speed) * p.ampX;
        p.pos.y = p.basePos.y + std::cos(w.time * p.speed) * p.ampY;
    }

    if (in.hintPressed) {
        static const char* HINTS[] = {
            "PIP: GRAB CRIMSON ORBS FOR KITSUNE FLARE AIR-DASH!",
            "PIP: GOLD ORBS GIVE CRANE CAPE! HOLD JUMP TO GLIDE!",
            "PIP: CHECK ABOVE THE RED TORII GATE FOR A SECRET MEDAL!",
            "PIP: JUMP ON THE GIANT FOX AUTOMATON TO DAMAGE IT!"
        };
        w.pipHint = HINTS[(int(w.time * 10) % 4)];
        w.hintTimer = 5.0f;
        playSfx(1);
    }

    // Camera orbit
    w.camYaw += in.camX * 2.3f * dt;
    w.camPitch = std::max(0.12f, std::min(0.85f, w.camPitch + in.camY * 1.4f * dt));

    // Player movement relative to camera
    Vec3 fwd{std::sin(w.camYaw), 0, std::cos(w.camYaw)};
    Vec3 right{std::cos(w.camYaw), 0, -std::sin(w.camYaw)};
    Vec3 wish = fwd * in.moveY + right * in.moveX;
    float wishLen = len3(wish);
    if (wishLen > 1.0f) wish = wish * (1.0f / wishLen);

    if (wishLen > 0.1f) {
        w.playerYaw = std::atan2(wish.x, wish.z);
    }

    float maxSpd = (w.power == PowerUp::KITSUNE) ? 10.5f : 8.5f;
    if (w.dashTimer > 0) {
        w.dashTimer -= dt;
        maxSpd = 17.5f;
    } else {
        w.playerVel.x += (wish.x * maxSpd - w.playerVel.x) * std::min(1.0f, dt * 11.0f);
        w.playerVel.z += (wish.z * maxSpd - w.playerVel.z) * std::min(1.0f, dt * 11.0f);
    }

    // Dash / Kitsune Air-Dash
    if (in.dashPressed && (w.grounded || (w.power == PowerUp::KITSUNE && w.airDashesLeft > 0))) {
        if (!w.grounded) { w.airDashesLeft--; w.playerVel.y = 4.5f; }
        Vec3 dir{std::sin(w.playerYaw), 0, std::cos(w.playerYaw)};
        w.playerVel.x = dir.x * 18.0f;
        w.playerVel.z = dir.z * 18.0f;
        w.dashTimer = 0.22f;
        playSfx(2);
    }

    // Ground slam
    if (in.slamPressed && !w.grounded) {
        w.playerVel.y = -24.0f;
        w.playerVel.x *= 0.25f;
        w.playerVel.z *= 0.25f;
        playSfx(2);
    }

    // Coyote jump + Crane glide
    if (w.grounded) { w.coyoteTimer = 0.14f; w.airDashesLeft = (w.power == PowerUp::KITSUNE) ? 2 : 1; }
    else w.coyoteTimer -= dt;

    if (in.jumpPressed && w.coyoteTimer > 0) {
        w.playerVel.y = (w.dashTimer > 0) ? 13.5f : 12.2f; // Long Jump if dashing!
        w.grounded = false;
        w.coyoteTimer = 0;
        playSfx(0);
    }

    float grav = 28.0f;
    if (w.power == PowerUp::CRANE && !w.grounded && in.jumpHeld && w.playerVel.y < 0) {
        grav = 5.5f; // Smooth anime glider!
    }
    w.playerVel.y -= grav * dt;

    // Integrate & collide against platforms
    Vec3 prevPos = w.playerPos;
    w.playerPos = w.playerPos + w.playerVel * dt;
    w.grounded = false;

    for (const auto& p : w.plats) {
        float px = p.half.x + 0.45f, pz = p.half.z + 0.45f;
        if (std::fabs(w.playerPos.x - p.pos.x) <= px && std::fabs(w.playerPos.z - p.pos.z) <= pz) {
            float topY = p.pos.y + p.half.y;
            if (prevPos.y >= topY - 0.35f && w.playerPos.y <= topY + 0.05f && w.playerVel.y <= 0) {
                w.playerPos.y = topY;
                w.playerVel.y = 0;
                w.grounded = true;
            }
        }
    }

    // Respawn if fallen into the clouds
    if (w.playerPos.y < -14.0f) {
        w.hp--;
        playSfx(4);
        if (w.hp <= 0) w.resetWorld();
        else { w.playerPos = {0, 4.0f, 0}; w.playerVel = {0, 0, 0}; }
    }

    // Scarf trail follow
    Vec3 anchor = w.playerPos + Vec3{0, 1.0f, 0};
    for (int i = 0; i < 4; ++i) {
        Vec3 target = (i == 0) ? anchor : w.scarfTrail[i - 1];
        Vec3 diff = w.scarfTrail[i] - target;
        float dist = len3(diff);
        if (dist > 0.32f) w.scarfTrail[i] = target + diff * (0.32f / dist);
        w.scarfTrail[i].y += std::sin(w.time * 8.0f + i) * 0.008f;
    }

    // Star Shards
    for (auto& s : w.items) {
        if (!s.collected && len3(w.playerPos + Vec3{0, 0.8f, 0} - s.pos) < 1.35f) {
            s.collected = true;
            w.shards++;
            playSfx(1);
            if (s.isMedal) { w.pipHint = "SECRET CHRONO MEDAL FOUND!"; w.hintTimer = 4.0f; }
        }
    }

    // Power-up orbs
    for (auto& o : w.orbs) {
        if (o.cooldown > 0) o.cooldown -= dt;
        else if (len3(w.playerPos + Vec3{0, 0.8f, 0} - o.pos) < 1.4f) {
            o.cooldown = 6.0f;
            w.power = static_cast<PowerUp>(o.type);
            w.pipHint = (o.type == 1) ? "KITSUNE FLARE! PRESS B/SHIFT MID-AIR TO AIR-DASH!"
                                      : "ORIGAMI CRANE! HOLD JUMP IN MID-AIR TO GLIDE!";
            w.hintTimer = 4.5f;
            playSfx(3);
        }
    }

    // Enemies
    for (auto& en : w.enemies) {
        if (!en.alive) continue;
        en.pos.x += en.dir * 2.2f * dt;
        if (std::fabs(en.pos.x - en.home.x) > 2.6f) en.dir *= -1.0f;
        Vec3 d = (w.playerPos + Vec3{0, 0.6f, 0}) - en.pos;
        if (len3(d) < 1.3f) {
            if (w.playerVel.y < -1.0f || w.dashTimer > 0) {
                en.alive = false;
                w.playerVel.y = 10.5f;
                playSfx(2);
            } else {
                w.hp--;
                w.playerVel.y = 7.0f;
                w.playerVel.x = -d.x * 6.0f;
                playSfx(4);
                if (w.hp <= 0) w.resetWorld();
            }
        }
    }

    // O-Kitsune Automaton Boss
    if (w.bossHp > 0) {
        if (w.bossHurtFlash > 0) w.bossHurtFlash -= dt;
        float distToPlayer = len3(w.playerPos - w.bossPos);
        if (distToPlayer < 16.0f) {
            w.bossTimer += dt;
            Vec3 toP = w.playerPos - w.bossPos; toP.y = 0;
            if (len3(toP) > 0.5f) {
                Vec3 dir = norm3(toP);
                w.bossPos.x += dir.x * (2.6f + (3 - w.bossHp) * 0.9f) * dt;
                w.bossPos.z += dir.z * (2.6f + (3 - w.bossHp) * 0.9f) * dt;
            }
            if (w.bossTimer > 2.5f && w.bossPos.y <= 12.25f) {
                w.bossVelY = 11.5f;
                w.bossTimer = 0.0f;
            }
        }
        w.bossVelY -= 26.0f * dt;
        w.bossPos.y += w.bossVelY * dt;
        if (w.bossPos.y < 12.2f) { w.bossPos.y = 12.2f; w.bossVelY = 0; }

        Vec3 bd = (w.playerPos + Vec3{0, 0.5f, 0}) - (w.bossPos + Vec3{0, 1.0f, 0});
        if (len3(bd) < 2.2f && w.bossHurtFlash <= 0) {
            if (w.playerPos.y > w.bossPos.y + 1.4f && w.playerVel.y < 0) {
                w.bossHp--;
                w.bossHurtFlash = 1.0f;
                w.playerVel.y = 13.0f;
                playSfx(2);
                if (w.bossHp <= 0) {
                    w.mode = GameMode::VICTORY;
                    playSfx(3);
                }
            } else {
                w.hp--;
                w.playerVel.y = 8.0f;
                w.playerVel.z = -10.0f;
                playSfx(4);
                if (w.hp <= 0) w.resetWorld();
            }
        }
    }

    // Smooth third-person camera
    Vec3 targetCam = w.playerPos + Vec3{0, 1.8f, 0}
        - Vec3{std::sin(w.camYaw) * std::cos(w.camPitch), -std::sin(w.camPitch), std::cos(w.camYaw) * std::cos(w.camPitch)} * 9.5f;
    w.camPos = w.camPos + (targetCam - w.camPos) * std::min(1.0f, dt * 8.0f);
}

void renderWorld(SDL_Renderer* ren, const GameWorld& w) {
    // Anime Sky Gradient
    for (int i = 0; i < 12; ++i) {
        uint8_t r = uint8_t(75 + i * 11), g = uint8_t(165 + i * 7), b = uint8_t(245);
        SDL_SetRenderDrawColor(ren, r, g, b, 255);
        SDL_Rect band{0, i * (SCREEN_H / 12), SCREEN_W, (SCREEN_H / 12) + 2};
        SDL_RenderFillRect(ren, &band);
    }

    std::vector<Tri3D> tris;
    tris.reserve(900);

    // Platforms
    for (const auto& p : w.plats) addBox(tris, p.pos, p.half, p.top, p.side);

    // Collectibles
    for (const auto& s : w.items) {
        if (s.collected) continue;
        Color4 c = s.isMedal ? Color4{255, 110, 235, 255} : Color4{255, 230, 65, 255};
        addDiamond(tris, s.pos + Vec3{0, std::sin(w.time * 4.0f + s.pos.z) * 0.25f, 0},
                   s.isMedal ? 0.65f : 0.48f, s.isMedal ? 0.85f : 0.65f, w.time * 2.5f, c);
    }

    // Power-up orbs
    for (const auto& o : w.orbs) {
        if (o.cooldown > 0) continue;
        Color4 c = (o.type == 1) ? Color4{245, 65, 70, 255} : Color4{255, 210, 75, 255};
        addDiamond(tris, o.pos + Vec3{0, std::sin(w.time * 3.0f) * 0.2f, 0}, 0.55f, 0.55f, -w.time * 2.0f, c);
    }

    // Enemies (Acorn-Bops)
    for (const auto& en : w.enemies) {
        if (!en.alive) continue;
        float hop = std::fabs(std::sin(w.time * 5.0f + en.bob)) * 0.35f;
        addBox(tris, en.pos + Vec3{0, 0.45f + hop, 0}, {0.5f, 0.45f, 0.5f},
               {165, 105, 60, 255}, {235, 195, 145, 255});
    }

    // Boss (O-Kitsune Automaton)
    if (w.bossHp > 0) {
        Color4 body = (w.bossHurtFlash > 0) ? Color4{255, 90, 90, 255} : Color4{245, 240, 235, 255};
        Color4 mask{225, 55, 65, 255};
        addBox(tris, w.bossPos + Vec3{0, 0.8f, 0}, {1.35f, 1.1f, 1.55f}, body, mask);
        addBox(tris, w.bossPos + Vec3{0, 2.1f, 0.5f}, {0.9f, 0.7f, 0.9f}, mask, body);
        addDiamond(tris, w.bossPos + Vec3{-0.55f, 3.0f, 0.5f}, 0.25f, 0.45f, 0, mask);
        addDiamond(tris, w.bossPos + Vec3{ 0.55f, 3.0f, 0.5f}, 0.25f, 0.45f, 0, mask);
    }

    // 3D Renji + Power-Up Suit + Trailing Scarf
    Color4 suitTop = {45, 130, 245, 255};
    Color4 scarfCol = {85, 215, 255, 255};
    if (w.power == PowerUp::KITSUNE) { suitTop = {225, 50, 65, 255}; scarfCol = {255, 140, 40, 255}; }
    if (w.power == PowerUp::CRANE)   { suitTop = {250, 210, 75, 255}; scarfCol = {255, 245, 175, 255}; }

    addBox(tris, w.playerPos + Vec3{0, 0.55f, 0}, {0.36f, 0.55f, 0.30f}, suitTop, {40, 50, 75, 255});
    addBox(tris, w.playerPos + Vec3{0, 1.32f, 0}, {0.34f, 0.32f, 0.34f}, {45, 40, 60, 255}, {255, 215, 185, 255});
    for (int i = 0; i < 4; ++i) {
        float sz = 0.24f - i * 0.03f;
        addBox(tris, w.scarfTrail[i], {sz, sz * 0.7f, sz}, scarfCol, scarfCol);
    }

    // Orbiting 3D Pip Companion
    Vec3 pipPos = w.playerPos + Vec3{std::cos(w.time * 3.0f) * 0.9f, 1.85f + std::sin(w.time * 4.0f) * 0.15f, std::sin(w.time * 3.0f) * 0.9f};
    addDiamond(tris, pipPos, 0.22f, 0.28f, w.time * 4.0f, {255, 235, 115, 255});

    // Camera basis
    Vec3 lookTarget = (w.mode == GameMode::TITLE) ? Vec3{0, 2, 10} : (w.playerPos + Vec3{0, 1.3f, 0});
    Vec3 camPos = (w.mode == GameMode::TITLE)
        ? Vec3{std::sin(w.camYaw) * 18.0f, 10.0f, 10.0f - std::cos(w.camYaw) * 18.0f}
        : w.camPos;

    Vec3 cz = norm3(lookTarget - camPos);
    Vec3 cx = norm3(cross3({0, 1, 0}, cz));
    Vec3 cy = cross3(cz, cx);

    auto toCam = [&](const Vec3& p) -> Vec3 {
        Vec3 d = p - camPos;
        return {dot3(d, cx), dot3(d, cy), dot3(d, cz)};
    };

    const Vec3 sunDir = norm3({0.45f, 0.85f, -0.35f});
    std::vector<ScreenTri> screenTris;
    screenTris.reserve(tris.size());
    constexpr float fov = 760.0f;

    for (const auto& t : tris) {
        Vec3 c0 = toCam(t.v0), c1 = toCam(t.v1), c2 = toCam(t.v2);
        if (c0.z < 0.35f || c1.z < 0.35f || c2.z < 0.35f) continue;

        Vec3 n = cross3(t.v1 - t.v0, t.v2 - t.v0);
        if (dot3(n, t.v0 - camPos) >= 0.0f) continue; // Backface cull

        Vec3 wn = norm3(n);
        float shade = t.unlit ? 1.0f : (dot3(wn, sunDir) > 0.2f ? 1.0f : (dot3(wn, sunDir) > -0.25f ? 0.82f : 0.66f));
        Color4 col{uint8_t(t.col.r * shade), uint8_t(t.col.g * shade), uint8_t(t.col.b * shade), 255};

        float sx0 = SCREEN_W * 0.5f + (c0.x / c0.z) * fov;
        float sy0 = SCREEN_H * 0.5f - (c0.y / c0.z) * fov;
        float sx1 = SCREEN_W * 0.5f + (c1.x / c1.z) * fov;
        float sy1 = SCREEN_H * 0.5f - (c1.y / c1.z) * fov;
        float sx2 = SCREEN_W * 0.5f + (c2.x / c2.z) * fov;
        float sy2 = SCREEN_H * 0.5f - (c2.y / c2.z) * fov;
        float avgZ = (c0.z + c1.z + c2.z) * (1.0f / 3.0f);
        screenTris.push_back({sx0, sy0, sx1, sy1, sx2, sy2, avgZ, col});
    }

    std::sort(screenTris.begin(), screenTris.end(), [](const ScreenTri& a, const ScreenTri& b) {
        return a.depth > b.depth;
    });
    for (const auto& st : screenTris) drawFilledTri(ren, st);

    // HUD & Story Overlays
    if (w.mode == GameMode::TITLE) {
        SDL_SetRenderDrawBlendMode(ren, SDL_BLENDMODE_BLEND);
        SDL_SetRenderDrawColor(ren, 15, 20, 45, 175);
        SDL_Rect box{180, 180, 920, 320};
        SDL_RenderFillRect(ren, &box);
        drawText(ren, 235, 225, 6, {255, 225, 95, 255}, "ASTRALIS: SHATTERED SKIES");
        drawText(ren, 310, 305, 3, {135, 225, 255, 255}, "WORLD 1 - SAKURA BREEZE MEADOWS");
        drawText(ren, 355, 395, 3, {255, 255, 255, 255}, "PRESS A / SPACE TO START");
    } else if (w.mode == GameMode::CUTSCENE) {
        static const char* LINES[4] = {
            "KUROGANE: TIME DOES NOT HEAL EVERYTHING... SO I WILL REMAKE IT.",
            "PIP: WHOA! THAT PRISM SHARD JUST FUSED WITH YOUR SCARF!",
            "RENJI: THE SKY IS BREAKING APART! WE HAVE TO REACH THE SHRINE!",
            "PIP: READY RENJI? LET'S RECLAIM WORLD 1'S HARMONIC PRISM!"
        };
        SDL_SetRenderDrawBlendMode(ren, SDL_BLENDMODE_BLEND);
        SDL_SetRenderDrawColor(ren, 15, 18, 38, 220);
        SDL_Rect box{70, 500, 1140, 170};
        SDL_RenderFillRect(ren, &box);
        drawText(ren, 100, 535, 3, {255, 235, 120, 255}, LINES[w.cutStep]);
        drawText(ren, 820, 625, 2, {180, 220, 255, 255}, "PRESS A / SPACE TO CONTINUE");
    } else {
        SDL_SetRenderDrawBlendMode(ren, SDL_BLENDMODE_BLEND);
        SDL_SetRenderDrawColor(ren, 15, 20, 40, 175);
        SDL_Rect topBar{20, 16, 610, 46};
        SDL_RenderFillRect(ren, &topBar);
        std::string hud = "HP:" + std::to_string(w.hp) + "  SHARDS:" + std::to_string(w.shards) + "/9  BOSS HP:" + std::to_string(w.bossHp);
        drawText(ren, 36, 28, 3, {255, 235, 110, 255}, hud);

        if (w.hintTimer > 0) {
            SDL_Rect hbox{40, 645, 1200, 52};
            SDL_RenderFillRect(ren, &hbox);
            drawText(ren, 62, 661, 2, {185, 240, 255, 255}, w.pipHint);
        }
        if (w.mode == GameMode::VICTORY) {
            SDL_Rect vbox{220, 220, 840, 230};
            SDL_RenderFillRect(ren, &vbox);
            drawText(ren, 290, 265, 5, {255, 230, 90, 255}, "WORLD 1 PRISM RESTORED!");
            drawText(ren, 360, 345, 3, {255, 255, 255, 255}, "PRESS A / SPACE TO PLAY AGAIN");
        }
    }
}

} // namespace

int main(int, char**) {
    SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO | SDL_INIT_GAMECONTROLLER);

    SDL_Window* win = SDL_CreateWindow("Astralis: Shattered Skies",
        SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, SCREEN_W, SCREEN_H, 0);
    SDL_Renderer* ren = SDL_CreateRenderer(win, -1, SDL_RENDERER_ACCELERATED | SDL_RENDERER_PRESENTVSYNC);

    SDL_AudioSpec want{};
    want.freq = 44100; want.format = AUDIO_S16SYS; want.channels = 1;
    want.samples = 1024; want.callback = audioCallback;
    SDL_AudioDeviceID adev = SDL_OpenAudioDevice(nullptr, 0, &want, nullptr, 0);
    if (adev) SDL_PauseAudioDevice(adev, 0);

    SDL_GameController* pad = nullptr;
    for (int i = 0; i < SDL_NumJoysticks(); ++i) {
        if (SDL_IsGameController(i)) { pad = SDL_GameControllerOpen(i); break; }
    }

    GameWorld world;
    world.resetWorld();

    uint64_t last = SDL_GetPerformanceCounter();
    const double freq = double(SDL_GetPerformanceFrequency());
    bool quit = false;

    while (!quit) {
        uint64_t now = SDL_GetPerformanceCounter();
        float dt = float(double(now - last) / freq);
        last = now;
        if (dt > 0.05f) dt = 0.05f;

        InputState in{};
        pollInputs(in, pad, quit);
        updateWorld(world, in, dt);
        renderWorld(ren, world);
        SDL_RenderPresent(ren);
    }

    if (pad) SDL_GameControllerClose(pad);
    if (adev) SDL_CloseAudioDevice(adev);
    SDL_DestroyRenderer(ren);
    SDL_DestroyWindow(win);
    SDL_Quit();
    return 0;
}