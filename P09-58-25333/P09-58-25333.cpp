// DMET 502 – Computer Graphics (Winter 2025)
// Assignment 1 – 2D Game “Cosmic Voyage”
// Name: Omar Ayman Ahmed
// ID: 58-25333
// Lab: 09


#define _USE_MATH_DEFINES
#define NOMINMAX

#include <cmath>
#include <cstdio>
#include <cstring>
#include <vector>
#include <algorithm>
#include <string>
#include <cstdlib>
#include <deque>  // (UPDATED)

#ifdef _WIN32
#include <Windows.h>
#include <mmsystem.h>
#pragma comment(lib, "winmm.lib")
#endif

#include <GL/freeglut.h>

// -----------------------------------------------------------------------------
// Window + Layout
// -----------------------------------------------------------------------------
const int   W = 1000;
const int   H = 600;
const float TOP_H = 70.0f;
const float BOTTOM_H = 90.0f;

const float GAME_X0 = 0.0f;
const float GAME_Y0 = BOTTOM_H;
const float GAME_X1 = (float)W;
const float GAME_Y1 = (float)H - TOP_H;

// -----------------------------------------------------------------------------
// Small math helpers
// -----------------------------------------------------------------------------
struct V2 { float x, y; };

static inline float clampf(float v, float a, float b) { return std::max(a, std::min(b, v)); }
static inline float length2(V2 a, V2 b) { float dx = a.x - b.x, dy = a.y - b.y; return dx * dx + dy * dy; }
static inline float dot(V2 a, V2 b) { return a.x * b.x + a.y * b.y; }
static inline float len(V2 a) { return std::sqrt(a.x * a.x + a.y * a.y); }
static inline V2   norm(V2 a) { float L = len(a); return (L > 1e-6f) ? V2{ a.x / L, a.y / L } : V2{ 0,0 }; }

static void print(int x, int y, const char* s) {
    glRasterPos2f((float)x, (float)y);
    for (const char* p = s; *p; ++p) glutBitmapCharacter(GLUT_BITMAP_TIMES_ROMAN_24, *p);
}

// -----------------------------------------------------------------------------
// Game state
// -----------------------------------------------------------------------------
enum ObjKind { OBSTACLE = 0, COLLECTIBLE = 1, POWER1 = 2, POWER2 = 3 };

struct Obj {
    ObjKind kind;
    V2      p;
    float   r;
    bool    alive;
};

std::vector<Obj> obstacles;
std::vector<Obj> collectibles;
std::vector<Obj> power1;
std::vector<Obj> power2;

int   score = 0;
int   lives = 5;
float timeLeft = 60.0f;

bool running = false; // becomes true after pressing R
bool gameOver = false;
bool gameWin = false;

static int gMainWin = 0;
static int gEndWin = 0;

// Player (spaceship)
struct Player {
    V2    p{ 120.0f, BOTTOM_H + 40.0f };
    float r = 16.0f;
    float speed = 200.0f;
    float dirAngle = 0.0f;

    // powers
    bool  ghost = false;
    float speedBoostTimer = 0.0f;
    float ghostTimer = 0.0f;

    // obstacle damage rule
    bool  hitLock = false;
    bool  needDirChange = false;
    V2    lastDamageDir{ 0,0 };
    V2    moveDir{ 0,0 };
} P;

// Target follows a cubic Bézier loop
V2 P0{ 120.0f, GAME_Y1 - 80.0f };
V2 P1{ 300.0f, GAME_Y1 - 40.0f };
V2 P2{ 700.0f, GAME_Y1 - 40.0f };
V2 P3{ 880.0f, GAME_Y0 + 120.0f };
float tBezier = 0.0f;
float bezierSpeed = 0.10f; // cycles per second

static V2 bez(float t, V2 a, V2 b, V2 c, V2 d) {
    float u = 1.0f - t;
    float b0 = u * u * u, b1 = 3 * u * u * t, b2 = 3 * u * t * t, b3 = t * t * t;
    return { b0 * a.x + b1 * b.x + b2 * c.x + b3 * d.x,
             b0 * a.y + b1 * b.y + b2 * c.y + b3 * d.y };
}

V2 targetPos;

// Drawing/editing mode (bottom palette)
enum DrawMode { MODE_NONE, MODE_OBS, MODE_COL, MODE_P1, MODE_P2 };
DrawMode mode = MODE_NONE;

// -----------------------------------------------------------------------------
// Cursor helper (crosshair when drawing; arrow otherwise)
// -----------------------------------------------------------------------------
static void updateCursor() {
    if (running || mode == MODE_NONE) glutSetCursor(GLUT_CURSOR_LEFT_ARROW);
    else                              glutSetCursor(GLUT_CURSOR_CROSSHAIR);
}

// -----------------------------------------------------------------------------
// Sound (tiny in-memory wavs so I don't ship assets)
// -----------------------------------------------------------------------------
struct WavMem { std::vector<unsigned char> data; int ms = 0; };

static WavMem WAV_COLLECT, WAV_POWER1, WAV_POWER2, WAV_HIT, WAV_WIN, WAV_LOSE, WAV_MUSIC;

// (UPDATED) temp holder for a “burst” WAV when collecting many boosts at once
static WavMem WAV_BOOST_BURST; // (UPDATED)

static bool gMusicActive = false;

static WavMem makeToneWav(int hz, int ms, int volume = 60, int sampleRate = 22050) {
    WavMem w; w.ms = ms;
    int samples = (sampleRate * ms) / 1000;
    int dataSize = samples, fileSize = 44 - 8 + dataSize;
    w.data.resize(44 + dataSize);
    unsigned char* d = w.data.data();
    auto put32 = [&](int o, unsigned v) {d[o] = v & 255;d[o + 1] = (v >> 8) & 255;d[o + 2] = (v >> 16) & 255;d[o + 3] = (v >> 24) & 255;};
    auto put16 = [&](int o, unsigned v) {d[o] = v & 255;d[o + 1] = (v >> 8) & 255;};
    memcpy(d + 0, "RIFF", 4); put32(4, fileSize); memcpy(d + 8, "WAVE", 4);
    memcpy(d + 12, "fmt ", 4); put32(16, 16); put16(20, 1); put16(22, 1);
    put32(24, (unsigned)sampleRate); put32(28, (unsigned)sampleRate);
    put16(32, 1); put16(34, 8); memcpy(d + 36, "data", 4); put32(40, (unsigned)dataSize);
    double omega = 2.0 * M_PI * (double)hz / (double)sampleRate;
    for (int i = 0;i < samples;i++) { double s = std::sin(omega * i); int v = 128 + (int)(s * volume); d[44 + i] = (unsigned char)std::clamp(v, 0, 255); }
    return w;
}
static WavMem makeSweepWav(int hz0, int hz1, int ms, int volume = 70, int sr = 22050) {
    WavMem w; w.ms = ms; int n = (sr * ms) / 1000; int dataSize = n, fileSize = 44 - 8 + dataSize;
    w.data.resize(44 + dataSize); unsigned char* d = w.data.data();
    auto put32 = [&](int o, unsigned v) {d[o] = v & 255;d[o + 1] = (v >> 8) & 255;d[o + 2] = (v >> 16) & 255;d[o + 3] = (v >> 24) & 255;};
    auto put16 = [&](int o, unsigned v) {d[o] = v & 255;d[o + 1] = (v >> 8) & 255;};
    memcpy(d + 0, "RIFF", 4); put32(4, fileSize); memcpy(d + 8, "WAVE", 4);
    memcpy(d + 12, "fmt ", 4); put32(16, 16); put16(20, 1); put16(22, 1);
    put32(24, (unsigned)sr); put32(28, (unsigned)sr); put16(32, 1); put16(34, 8);
    memcpy(d + 36, "data", 4); put32(40, (unsigned)dataSize);
    for (int i = 0;i < n;i++) {
        double t = (double)i / std::max(1, n - 1), hz = hz0 + (hz1 - hz0) * t, w0 = 2 * M_PI * hz / sr;
        int v = 128 + (int)(std::sin(w0 * i) * volume); d[44 + i] = (unsigned char)std::clamp(v, 0, 255);
    }
    return w;
}
static WavMem makeSequence(const int* tones, const int* lens, int count, int volume = 45, int sr = 22050) {
    std::vector<unsigned char> pcm; WavMem w; w.ms = 0;
    for (int i = 0;i < count;i++) { WavMem t = makeToneWav(tones[i], lens[i], volume, sr); pcm.insert(pcm.end(), t.data.begin() + 44, t.data.end()); w.ms += lens[i]; }
    int dataSize = (int)pcm.size(), fileSize = 44 - 8 + dataSize;
    w.data.resize(44 + dataSize); unsigned char* d = w.data.data();
    auto put32 = [&](int o, unsigned v) {d[o] = v & 255;d[o + 1] = (v >> 8) & 255;d[o + 2] = (v >> 16) & 255;d[o + 3] = (v >> 24) & 255;};
    auto put16 = [&](int o, unsigned v) {d[o] = v & 255;d[o + 1] = (v >> 8) & 255;};
    memcpy(d + 0, "RIFF", 4); put32(4, fileSize); memcpy(d + 8, "WAVE", 4);
    memcpy(d + 12, "fmt ", 4); put32(16, 16); put16(20, 1); put16(22, 1);
    put32(24, (unsigned)sr); put32(28, (unsigned)sr); put16(32, 1); put16(34, 8);
    memcpy(d + 36, "data", 4); put32(40, (unsigned)dataSize);
    memcpy(d + 44, pcm.data(), dataSize); return w;
}

static inline void PlayMem(const WavMem& w, DWORD flags) { if (!w.data.empty()) PlaySoundA((LPCSTR)w.data.data(), NULL, flags); }
static inline void StopSound() { PlaySoundA(NULL, NULL, 0); gMusicActive = false; }
static void PlayMusicLoop() { gMusicActive = true; PlayMem(WAV_MUSIC, SND_MEMORY | SND_ASYNC | SND_LOOP); }
static void ResumeMusicTimer(int) { if (running && !gameOver && !gMusicActive) PlayMusicLoop(); }

static void PlaySFXAndResume(const WavMem& w) {
    if (w.data.empty()) return;
    gMusicActive = false;
    PlayMem(w, SND_MEMORY | SND_ASYNC);
    glutTimerFunc(std::max(100, w.ms + 80), ResumeMusicTimer, 0);
}

// (UPDATED) Build a silence WAV of ms duration (8-bit mono @ 22050)
static WavMem makeSilence(int ms, int sr = 22050) { // (UPDATED)
    WavMem w; w.ms = ms;                              // (UPDATED)
    int n = (sr * ms) / 1000;                         // (UPDATED)
    int dataSize = n, fileSize = 44 - 8 + dataSize;   // (UPDATED)
    w.data.assign(44 + dataSize, 128);                // mid-level (silence) (UPDATED)
    unsigned char* d = w.data.data();                 // (UPDATED)
    auto put32 = [&](int o, unsigned v) {d[o] = v & 255; d[o + 1] = (v >> 8) & 255; d[o + 2] = (v >> 16) & 255; d[o + 3] = (v >> 24) & 255;}; // (UPDATED)
    auto put16 = [&](int o, unsigned v) {d[o] = v & 255; d[o + 1] = (v >> 8) & 255;}; // (UPDATED)
    memcpy(d + 0, "RIFF", 4); put32(4, fileSize); memcpy(d + 8, "WAVE", 4);       // (UPDATED)
    memcpy(d + 12, "fmt ", 4); put32(16, 16); put16(20, 1); put16(22, 1);       // (UPDATED)
    put32(24, (unsigned)sr); put32(28, (unsigned)sr); put16(32, 1); put16(34, 8); // (UPDATED)
    memcpy(d + 36, "data", 4); put32(40, (unsigned)dataSize);                 // (UPDATED)
    return w;                                                            // (UPDATED)
}

// (UPDATED) Concatenate multiple WAV data-chunks (all 8-bit mono 22.05k) into one WAV
static WavMem concatMany(const std::vector<const WavMem*>& parts) { // (UPDATED)
    WavMem w; w.ms = 0;                                              // (UPDATED)
    int dataSize = 0;                                                // (UPDATED)
    for (auto* p : parts) { if (p && !p->data.empty()) { dataSize += (int)p->data.size() - 44; w.ms += p->ms; } } // (UPDATED)
    int fileSize = 44 - 8 + dataSize;                                // (UPDATED)
    w.data.resize(44 + dataSize);                                     // (UPDATED)
    unsigned char* d = w.data.data();                                // (UPDATED)
    auto put32 = [&](int o, unsigned v) { d[o] = v & 255; d[o + 1] = (v >> 8) & 255; d[o + 2] = (v >> 16) & 255; d[o + 3] = (v >> 24) & 255; }; // (UPDATED)
    auto put16 = [&](int o, unsigned v) { d[o] = v & 255; d[o + 1] = (v >> 8) & 255; }; // (UPDATED)
    memcpy(d + 0, "RIFF", 4); put32(4, fileSize); memcpy(d + 8, "WAVE", 4);    // (UPDATED)
    memcpy(d + 12, "fmt ", 4); put32(16, 16); put16(20, 1); put16(22, 1);    // (UPDATED)
    put32(24, 22050); put32(28, 22050); put16(32, 1); put16(34, 8);       // (UPDATED)
    memcpy(d + 36, "data", 4); put32(40, (unsigned)dataSize);              // (UPDATED)
    int off = 44;                                                     // (UPDATED)
    for (auto* p : parts) {                                          // (UPDATED)
        if (!p || p->data.size() <= 44) continue;                     // (UPDATED)
        int sz = (int)p->data.size() - 44;                            // (UPDATED)
        memcpy(d + off, p->data.data() + 44, sz);                     // (UPDATED)
        off += sz;                                                    // (UPDATED)
    }                                                                 // (UPDATED)
    return w;                                                         // (UPDATED)
}

// ---------------- SFX QUEUE ---------------- (UPDATED)
static std::deque<const WavMem*> gSfxQ;     // (UPDATED)
static bool gSfxPlaying = false;            // (UPDATED)
static void SfxAdvance(int);                // (UPDATED)

static void SfxKick() {                     // (UPDATED)
    if (gSfxPlaying || gSfxQ.empty()) return;
    const WavMem* w = gSfxQ.front();
    if (!w || w->data.empty()) { gSfxQ.pop_front(); SfxKick(); return; }
    gMusicActive = false;
    PlayMem(*w, SND_MEMORY | SND_ASYNC);
    gSfxPlaying = true;
    glutTimerFunc(std::max(80, w->ms + 60), SfxAdvance, 0);
}
static void SfxAdvance(int) {               // (UPDATED)
    if (!gSfxQ.empty()) gSfxQ.pop_front();
    gSfxPlaying = false;
    if (!gSfxQ.empty()) SfxKick();
    else glutTimerFunc(80, ResumeMusicTimer, 0);
}
static void EnqueueSFX(const WavMem& w, bool priority = false) { // (UPDATED)
    if (w.data.empty()) return;
    if (priority) gSfxQ.push_front(&w);
    else          gSfxQ.push_back(&w);
    SfxKick();
}

// -----------------------------------------------------------------------------
// Small UI helpers (quit button in bottom bar)
// -----------------------------------------------------------------------------
struct Rect { int x0, y0, x1, y1; };
static Rect quitBtnBottom() { return { W - 110, 10, W - 20, (int)BOTTOM_H - 10 }; }
static bool inRect(const Rect& r, int x, int y) { return x >= r.x0 && x <= r.x1 && y >= r.y0 && y <= r.y1; }
static void drawButton(const Rect& r, float rc, float gc, float bc, const char* t) {
    glColor3f(rc, gc, bc);
    glBegin(GL_QUADS);
    glVertex2f((float)r.x0, (float)r.y0); glVertex2f((float)r.x1, (float)r.y0);
    glVertex2f((float)r.x1, (float)r.y1); glVertex2f((float)r.x0, (float)r.y1);
    glEnd();
    glColor3f(1, 1, 1);
    int tx = (r.x0 + r.x1) / 2 - (int)std::strlen(t) * 4, ty = r.y0 + 18;
    print(tx, ty, t);
}

// -----------------------------------------------------------------------------
// Low-level drawing (lines, quads, circles, rings)
// -----------------------------------------------------------------------------
static void drawLine(V2 a, V2 b) {
    glBegin(GL_LINES); glVertex2f(a.x, a.y); glVertex2f(b.x, b.y); glEnd();
}
static void drawQuad(float x0, float y0, float x1, float y1) {
    glBegin(GL_QUADS);
    glVertex2f(x0, y0); glVertex2f(x1, y0); glVertex2f(x1, y1); glVertex2f(x0, y1);
    glEnd();
}
static void drawCircle(V2 c, float r, int seg = 32) {
    glBegin(GL_TRIANGLE_FAN);
    glVertex2f(c.x, c.y);
    for (int i = 0; i <= seg; i++) {
        float th = (float)i / seg * 2.0f * (float)M_PI;
        glVertex2f(c.x + r * std::cos(th), c.y + r * std::sin(th));
    }
    glEnd();
}
static void drawRing(V2 c, float rOuter, float rInner, int seg = 48) {
    glBegin(GL_TRIANGLE_STRIP);
    for (int i = 0; i <= seg; i++) {
        float th = (float)i / seg * 2.0f * (float)M_PI;
        float co = std::cos(th), si = std::sin(th);
        glVertex2f(c.x + rOuter * co, c.y + rOuter * si);
        glVertex2f(c.x + rInner * co, c.y + rInner * si);
    }
    glEnd();
}

// -----------------------------------------------------------------------------
// Panels + HUD (space colors)
// -----------------------------------------------------------------------------
static void drawPanels() {
    glColor3f(0.10f, 0.18f, 0.65f);                 // top bar
    drawQuad(0, H - TOP_H, W, H);
    glColor3f(0.12f, 0.45f, 0.20f);                 // bottom bar
    drawQuad(0, 0, W, BOTTOM_H);
    drawButton(quitBtnBottom(), 0.55f, 0.15f, 0.15f, "Quit");
}
static void drawHearts() {
    float x = 20.0f, y = H - TOP_H / 2.0f;
    for (int i = 0; i < 5; i++) {
        glColor3f(i < lives ? 0.95f : 0.35f, i < lives ? 0.2f : 0.35f, i < lives ? 0.3f : 0.35f);
        drawCircle({ x + 10,y + 6 }, 8, 20);
        drawCircle({ x + 22,y + 6 }, 8, 20);
        glBegin(GL_TRIANGLES); glVertex2f(x + 4, y + 8); glVertex2f(x + 28, y + 8); glVertex2f(x + 16, y - 10); glEnd();
        x += 40.0f;
    }
}
static void drawHudText() {
    char buf[64];
    glColor3f(1, 1, 1);
    std::snprintf(buf, sizeof(buf), "Score: %d", score);               print(W - 250, H - 48, buf);
    std::snprintf(buf, sizeof(buf), "Time: %ds", (int)std::ceil(std::max(0.0f, timeLeft))); print(W - 120, H - 48, buf);
}

// Palette icons renamed for the space theme
static void drawPalette() {
    float cx = 100.0f, cy = 45.0f, gap = 180.0f;

    // Asteroid
    glColor3f(0.55f, 0.45f, 0.40f); drawCircle({ cx,cy }, 18, 18);
    glColor3f(0.35f, 0.30f, 0.28f); drawCircle({ cx - 6,cy + 4 }, 4, 10); drawCircle({ cx + 5,cy - 3 }, 3.5f, 10);
    print((int)cx - 42, (int)cy + 28, "Asteroid");

    // Energy
    cx += gap; glColor3f(1.0f, 0.88f, 0.25f); drawRing({ cx,cy }, 22, 12);
    glColor3f(1, 1, 1); drawQuad(4 + cx - cx, 6 + cy - cy, 10 + cx - cx, 12 + cy - cy); // visual tick
    print((int)cx - 35, (int)cy + 28, "Energy");

    // Boost
    cx += gap; glColor3f(0.2f, 0.8f, 1.0f);
    glBegin(GL_TRIANGLES); glVertex2f(cx, cy + 18); glVertex2f(cx + 10, cy - 10); glVertex2f(cx - 10, cy - 10); glEnd();
    glColor3f(1.0f, 0.6f, 0.1f);
    glBegin(GL_TRIANGLES); glVertex2f(cx, cy - 10); glVertex2f(cx + 6, cy - 26); glVertex2f(cx - 6, cy - 26); glEnd();
    print((int)cx - 28, (int)cy + 28, "Boost");

    // Shield
    cx += gap; glColor3f(0.85f, 0.90f, 1.0f); drawCircle({ cx,cy + 2 }, 16, 24);
    glColor3f(0.75f, 0.85f, 1.0f); drawRing({ cx,cy + 2 }, 16, 12, 28);
    print((int)cx - 32, (int)cy + 28, "Shield");
}

static DrawMode pickModeRaw(int mx, int my) {
    if (my > (int)BOTTOM_H) return MODE_NONE;
    struct Box { float x0, y0, x1, y1; DrawMode m; };
    std::vector<Box> bx;
    float cx = 100.0f, cy = 45.0f, gap = 180.0f;
    auto push = [&](float c) { bx.push_back({ c - 30,cy - 30,c + 30,cy + 30,(DrawMode)(bx.size() + 1) }); };
    push(cx); push(cx + gap); push(cx + 2 * gap); push(cx + 3 * gap);
    for (auto& b : bx) if (mx >= b.x0 && mx <= b.x1 && my >= b.y0 && my <= b.y1) return b.m;
    return MODE_NONE;
}
static void pickModeToggle(int mx, int my) {
    DrawMode m = pickModeRaw(mx, my);
    if (m == MODE_NONE) return;
    mode = (mode == m) ? MODE_NONE : m;
    updateCursor();
}

// -----------------------------------------------------------------------------
// Space objects drawing
// -----------------------------------------------------------------------------
static void drawAsteroidBody(V2 c, float r) {
    glColor3f(0.55f, 0.45f, 0.40f); drawCircle(c, r, 28);
    glColor3f(0.35f, 0.30f, 0.28f); drawCircle({ c.x - r * 0.35f, c.y + r * 0.15f }, r * 0.25f, 14);
    drawCircle({ c.x + r * 0.25f, c.y - r * 0.15f }, r * 0.18f, 12);
}
static void drawObstacle(const Obj& o) { drawAsteroidBody(o.p, o.r); }

static void drawCollectible(const Obj& o, float t) {
    glPushMatrix(); glTranslatef(o.p.x, o.p.y, 0); glRotatef(t * 60.0f, 0, 0, 1);
    glColor3f(1.0f, 0.88f, 0.25f); drawRing({ 0,0 }, o.r, o.r * 0.55f);
    glColor3f(1, 1, 1); drawQuad(4, 6, 10, 12); glPopMatrix();
}
static void drawPower1(const Obj& o, float t) {
    float bob = std::sin(t * 4.0f) * 4.0f;
    glPushMatrix(); glTranslatef(o.p.x, o.p.y + bob, 0);
    glColor3f(0.2f, 0.8f, 1.0f); drawCircle({ 0,8 }, 8, 20);
    glColor3f(0.9f, 0.6f, 0.2f); glBegin(GL_TRIANGLES); glVertex2f(0, -12); glVertex2f(6, 0); glVertex2f(-6, 0); glEnd();
    glPopMatrix();
}
static void drawPower2(const Obj& o, float t) {
    glPushMatrix(); glTranslatef(o.p.x, o.p.y, 0); glRotatef(t * 90.0f, 0, 0, 1);
    glColor3f(0.85f, 0.92f, 1.0f); drawCircle({ 0,6 }, o.r * 0.95f, 24);
    glColor3f(0.75f, 0.85f, 1.0f); drawRing({ 0,6 }, o.r * 0.95f, o.r * 0.70f, 28);
    glPopMatrix();
}

// Spaceship + black hole
static void drawSpaceship() {
    glPushMatrix(); glTranslatef(P.p.x, P.p.y, 0); glRotatef(P.dirAngle, 0, 0, 1);

    glColor3f(0.75f, 0.85f, 1.0f); // hull
    glBegin(GL_TRIANGLES); glVertex2f(P.r + 2, 0); glVertex2f(-P.r, 10); glVertex2f(-P.r, -10); glEnd();

    glColor3f(0.55f, 0.65f, 0.9f); // wings
    glBegin(GL_TRIANGLES);
    glVertex2f(-P.r * 0.5f, 10); glVertex2f(-P.r * 1.3f, 18); glVertex2f(-P.r * 0.8f, 6);
    glVertex2f(-P.r * 0.5f, -10); glVertex2f(-P.r * 1.3f, -18); glVertex2f(-P.r * 0.8f, -6);
    glEnd();

    glColor3f(0.2f, 0.35f, 0.6f);  // cockpit
    drawCircle({ -P.r * 0.35f,0 }, 4.5f, 16);

    if (len(P.moveDir) > 0.01f || P.speedBoostTimer > 0.0f) { // engine flame
        float f = (P.speedBoostTimer > 0.0f) ? 1.0f : 0.6f;
        glColor3f(1.0f, 0.6f * f, 0.1f);
        glBegin(GL_TRIANGLES); glVertex2f(-P.r - 2, 0); glVertex2f(-P.r - 10, 5 + 3 * f); glVertex2f(-P.r - 10, -5 - 3 * f); glEnd();
    }

    if (P.ghost) { glColor3f(1, 1, 1); drawRing({ 0,0 }, P.r + 8, P.r + 3, 40); } // shield
    glPopMatrix();
}
static void drawBlackHole(V2 c) {
    glColor3f(1.0f, 0.9f, 0.6f); drawRing(c, 18.0f, 14.0f, 48);
    glColor3f(0.05f, 0.05f, 0.08f); drawCircle(c, 12.5f, 28);
}

// -----------------------------------------------------------------------------
// Background (stars/planets/comets)
// -----------------------------------------------------------------------------
struct Star { V2 p; float s; int kind; float vx; float tw; float r, g, b; };
static std::vector<Star> stars;

static void initStars() {
    stars.clear();
    // tiny stars
    for (int i = 0;i < 140;i++) {
        float x = (float)(rand() % W), y = (float)(rand() % (int)(GAME_Y1 - GAME_Y0)) + GAME_Y0;
        float s = 1.0f + (rand() % 2), tw = 0.5f + (rand() % 100) / 120.0f;
        stars.push_back({ {x,y}, s, 0, 12.0f, tw, 0.95f,0.95f,1.0f });
    }
    // planets
    for (int i = 0;i < 6;i++) {
        float x = (float)(rand() % W), y = (float)(rand() % (int)(GAME_Y1 - GAME_Y0)) + GAME_Y0;
        float s = 6.0f + (rand() % 14);
        float r = 0.6f + (rand() % 40) / 100.0f, g = 0.6f + (rand() % 40) / 100.0f, b = 0.6f + (rand() % 40) / 100.0f;
        stars.push_back({ {x,y}, s, 1, 6.0f, 0.0f, r,g,b });
    }
    // comets
    for (int i = 0;i < 3;i++) {
        float x = (float)(rand() % W), y = (float)(rand() % (int)(GAME_Y1 - GAME_Y0)) + GAME_Y0;
        stars.push_back({ {x,y}, 3.0f, 2, 50.0f, 0.0f, 1.0f,1.0f,1.0f });
    }
}
static void drawBackground(float dt) {
    for (auto& st : stars) {
        if (st.kind == 0) { // star
            float a = 0.7f + 0.3f * (0.5f + 0.5f * std::sin(st.tw * glutGet(GLUT_ELAPSED_TIME) * 0.002f));
            glColor3f(st.r * a, st.g * a, st.b * a); glPointSize(st.s);
            glBegin(GL_POINTS); glVertex2f(st.p.x, st.p.y); glEnd();
        }
        else if (st.kind == 1) { // planet
            glColor3f(st.r, st.g, st.b); drawCircle(st.p, st.s, 30);
            glColor3f(1, 1, 1); drawRing(st.p, st.s + 2, st.s - 1, 36);
        }
        else { // comet
            glColor3f(1, 1, 1);
            glBegin(GL_TRIANGLES); glVertex2f(st.p.x, st.p.y); glVertex2f(st.p.x - 10, st.p.y + 3); glVertex2f(st.p.x - 10, st.p.y - 3); glEnd();
            glColor3f(0.8f, 0.8f, 1.0f); drawLine({ st.p.x - 10,st.p.y + 2 }, { st.p.x - 22,st.p.y + 2 }); drawLine({ st.p.x - 10,st.p.y - 2 }, { st.p.x - 20,st.p.y - 4 });
        }
        st.p.x += st.vx * dt; if (st.p.x > W) st.p.x = 0;
    }
}

// -----------------------------------------------------------------------------
// Utility checks + object placement
// -----------------------------------------------------------------------------
static bool insideGameArea(float x, float y) {
    return x >= GAME_X0 + 8 && x <= GAME_X1 - 8 && y >= GAME_Y0 + 8 && y <= GAME_Y1 - 8;
}
static bool overlapsExisting(V2 p, float minDist) {
    auto test = [&](const std::vector<Obj>& v) {
        for (auto& o : v) if (o.alive && length2(o.p, p) < (o.r + minDist) * (o.r + minDist)) return true;
        return false;
        };
    return test(obstacles) || test(collectibles) || test(power1) || test(power2);
}
static void addObject(DrawMode m, V2 p) {
    if (!insideGameArea(p.x, p.y)) return;
    if (overlapsExisting(p, 18.0f)) return;
    Obj o; o.p = p; o.alive = true;
    switch (m) {
    case MODE_OBS: o.kind = OBSTACLE;   o.r = 18; obstacles.push_back(o);   break;
    case MODE_COL: o.kind = COLLECTIBLE;o.r = 14; collectibles.push_back(o); break;
    case MODE_P1:  o.kind = POWER1;     o.r = 14; power1.push_back(o);       break;
    case MODE_P2:  o.kind = POWER2;     o.r = 16; power2.push_back(o);       break;
    default: break;
    }
}

// -----------------------------------------------------------------------------
// Collisions + rules
// -----------------------------------------------------------------------------
static bool circleHit(V2 a, float ra, V2 b, float rb) {
    return length2(a, b) <= (ra + rb) * (ra + rb);
}
static void applyPower2() { P.ghostTimer = 4.0f; P.ghost = true; PlaySFXAndResume(WAV_POWER2); }

static void onObstacleHit() {
    if (P.ghost || P.hitLock || P.needDirChange) return;
    if (lives > 0) lives--;
    P.hitLock = true;
    P.needDirChange = true;
    P.lastDamageDir = P.moveDir;
    // PlaySFXAndResume(WAV_HIT);               // old
    EnqueueSFX(WAV_HIT);                        // (UPDATED)
    if (lives <= 0) {
        gameOver = true; gameWin = false; running = false;
        StopSound();
        PlayMem(WAV_LOSE, SND_MEMORY | SND_ASYNC);
    }
}

// -----------------------------------------------------------------------------
// Input (main window)
// -----------------------------------------------------------------------------
static bool keyL[256], keyS[256];
static void clearKeys() { std::memset(keyL, 0, sizeof(keyL)); std::memset(keyS, 0, sizeof(keyS)); }

static void resetCommon() {
    score = 0; lives = 5; timeLeft = 60.0f; gameOver = false; gameWin = false;
    P.p = { 120.0f,BOTTOM_H + 40.0f }; P.speed = 200.0f; P.ghost = false; P.ghostTimer = 0; P.speedBoostTimer = 0;
    P.hitLock = false; P.needDirChange = false; P.lastDamageDir = { 0,0 }; P.moveDir = { 0,0 };
    tBezier = 0.0f; targetPos = bez(tBezier, P0, P1, P2, P3); mode = MODE_NONE; clearKeys(); updateCursor();
}
static void resetToEditing() {
    resetCommon(); running = false;
    obstacles.clear(); collectibles.clear(); power1.clear(); power2.clear();
    StopSound();
}
static void startGame() { resetCommon(); running = true; PlayMusicLoop(); }

static void onKeyDown(unsigned char k, int, int) { keyL[(unsigned char)k] = true; if (k == 'r' || k == 'R') startGame(); }
static void onKeyUp(unsigned char k, int, int) { keyL[(unsigned char)k] = false; }
static void onSpDown(int k, int, int) { if (k >= 0 && k < 256) keyS[k] = true; }
static void onSpUp(int k, int, int) { if (k >= 0 && k < 256) keyS[k] = false; }
// (UPDATED) GLUT mouse callback – definition
static void onMouse(int button, int state, int x, int y) {
    y = H - y;

    if (button == GLUT_LEFT_BUTTON && state == GLUT_DOWN) {
        // Quit button in the bottom-right panel
        if (inRect(quitBtnBottom(), x, y)) {
            glutLeaveMainLoop();
            return;
        }

        // No placement during gameplay
        if (running) return;

        // Clicks inside the bottom palette toggle drawing mode
        if (y <= (int)BOTTOM_H) {
            pickModeToggle(x, y);
            return;
        }

        // Place selected object inside the game area (no overlaps/outside)
        if (mode != MODE_NONE && insideGameArea((float)x, (float)y)) {
            addObject(mode, { (float)x, (float)y });
        }
    }
}

// -----------------------------------------------------------------------------
// Simulation + rendering
// -----------------------------------------------------------------------------
static void updatePlayer(float dt) {
    V2 v{ 0,0 };
    auto held = [&](int kc)->bool { return keyS[kc]; };
    auto heldL = [&](unsigned char kc)->bool { return keyL[kc]; };

    if (held(GLUT_KEY_LEFT) || heldL('a') || heldL('A')) v.x -= 1;
    if (held(GLUT_KEY_RIGHT) || heldL('d') || heldL('D')) v.x += 1;
    if (held(GLUT_KEY_UP) || heldL('w') || heldL('W')) v.y += 1;
    if (held(GLUT_KEY_DOWN) || heldL('s') || heldL('S')) v.y -= 1;

    float sp = P.speed * (P.speedBoostTimer > 0 ? 1.8f : 1.0f);
    if (v.x != 0 || v.y != 0) {
        V2 dir = norm(v);
        P.moveDir = dir;
        P.p.x += dir.x * sp * dt;
        P.p.y += dir.y * sp * dt;
        P.dirAngle = std::atan2(dir.y, dir.x) * 180.0f / (float)M_PI;

        if (P.needDirChange) {
            const float cosThresh = 0.5f; // ~60°
            if (len(P.lastDamageDir) < 1e-6f || dot(P.moveDir, P.lastDamageDir) <= cosThresh)
                P.needDirChange = false;
        }
    }
    P.p.x = clampf(P.p.x, GAME_X0 + P.r, GAME_X1 - P.r);
    P.p.y = clampf(P.p.y, GAME_Y0 + P.r, GAME_Y1 - P.r);
}

static void simulate(float dt) {
    if (!running || gameOver) return;

    timeLeft -= dt;
    if (timeLeft <= 0) { running = false; gameOver = true; gameWin = false; StopSound(); PlayMem(WAV_LOSE, SND_MEMORY | SND_ASYNC); }

    if (P.speedBoostTimer > 0) P.speedBoostTimer -= dt;
    if (P.ghostTimer > 0) { P.ghostTimer -= dt; if (P.ghostTimer <= 0) P.ghost = false; }

    updatePlayer(dt);

    tBezier += bezierSpeed * dt; if (tBezier > 1.0f) tBezier -= 1.0f;
    targetPos = bez(tBezier, P0, P1, P2, P3);

    // Collectibles (Energy)
    int collectedThisFrame = 0;
    for (auto& c : collectibles) {
        if (c.alive && circleHit(P.p, P.r, c.p, c.r)) { c.alive = false; score += 5; ++collectedThisFrame; }
    }

    // Boosts (POWER1)
    int boostsThisFrame = 0;
    for (auto& o : power1) {
        if (o.alive && circleHit(P.p, P.r, o.p, o.r)) { o.alive = false; P.speedBoostTimer = 5.0f; ++boostsThisFrame; }
    }

    // Shields (POWER2) — count then queue sound
    int shieldsThisFrame = 0;                            // (UPDATED)
    for (auto& o : power2) {                             // (UPDATED)
        if (o.alive && circleHit(P.p, P.r, o.p, o.r)) {  // (UPDATED)
            o.alive = false; P.ghostTimer = 4.0f; P.ghost = true; ++shieldsThisFrame; // (UPDATED)
        }
    }                                                    // (UPDATED)

    // ---------------- SFX arbitration QUEUED (BOOST > SHIELD > ENERGY) (UPDATED)
    if (boostsThisFrame > 0) {
        std::vector<const WavMem*> parts;
        for (int i = 0; i < boostsThisFrame; ++i) {
            parts.push_back(&WAV_POWER1);
            if (i + 1 < boostsThisFrame) {
                static WavMem SIL = makeSilence(60);
                parts.push_back(&SIL);
            }
        }
        WAV_BOOST_BURST = concatMany(parts);
        EnqueueSFX(WAV_BOOST_BURST, /*priority=*/true); // (UPDATED)
    }
    if (shieldsThisFrame > 0) {
        EnqueueSFX(WAV_POWER2);                          // (UPDATED)
    }
    if (collectedThisFrame > 0) {
        EnqueueSFX(WAV_COLLECT);                         // (UPDATED)
    }

    // Asteroids
    bool touching = false;
    for (auto& ob : obstacles) if (ob.alive && circleHit(P.p, P.r, ob.p, ob.r * 0.9f)) {
        touching = true; onObstacleHit();
        float dx = P.p.x - ob.p.x, dy = P.p.y - ob.p.y, L = std::max(0.01f, std::sqrt(dx * dx + dy * dy));
        P.p.x = ob.p.x + dx / L * (ob.r + P.r + 2.0f); P.p.y = ob.p.y + dy / L * (ob.r + P.r + 2.0f);
    }
    if (!touching) P.hitLock = false;

    if (circleHit(P.p, P.r, targetPos, 14.0f)) {
        gameOver = true; gameWin = true; running = false;
        StopSound();
        PlayMem(WAV_WIN, SND_MEMORY | SND_ASYNC);
    }
}

static void drawGameUI() {
    drawHearts();
    drawHudText();
    drawPalette();

    if (gameOver) {
        glColor3f(1, 1, 1);
        print(W / 2 - 60, H / 2, gameWin ? "MISSION COMPLETE!" : "MISSION FAILED!");
        print(W / 2 - 170, H / 2 - 40, "Press R to try again");
    }
    else if (!running) {
        glColor3f(1, 1, 1);
        print(W / 2 - 260, H / 2, "Place space objects, then press R to launch");
    }
}

static void renderScene() {
    glClear(GL_COLOR_BUFFER_BIT);
    drawPanels();

    glEnable(GL_SCISSOR_TEST);
    glScissor((int)GAME_X0, (int)GAME_Y0, (int)(GAME_X1 - GAME_X0), (int)(GAME_Y1 - GAME_Y0));
    drawBackground(0);
    glDisable(GL_SCISSOR_TEST);

    float t = glutGet(GLUT_ELAPSED_TIME) * 0.001f;
    for (auto& o : obstacles)    if (o.alive) drawObstacle(o);
    for (auto& c : collectibles) if (c.alive) drawCollectible(c, t);
    for (auto& p : power1)       if (p.alive) drawPower1(p, t);
    for (auto& p : power2)       if (p.alive) drawPower2(p, t);

    drawBlackHole(targetPos);
    drawSpaceship();
    drawGameUI();

    glFlush();
    glutSwapBuffers();

    if (gameOver && !gEndWin) {
        glutHideWindow();
        gEndWin = glutCreateWindow(gameWin ? "You Win" : "You Lose");
        glutReshapeWindow(W, H);

        glutDisplayFunc([]() {
            glClearColor(0.05f, 0.05f, 0.07f, 1.0f);
            glClear(GL_COLOR_BUFFER_BIT);
            glMatrixMode(GL_PROJECTION); glLoadIdentity(); gluOrtho2D(0, W, 0, H);
            glMatrixMode(GL_MODELVIEW);  glLoadIdentity();

            glColor3f(1, 1, 1);
            print(W / 2 - 60, H - 120, gameWin ? "YOU WIN!" : "YOU LOSE!");
            char buf[64]; std::snprintf(buf, sizeof(buf), "Score: %d", score);
            print(W / 2 - 40, H - 170, buf);

            Rect rRestart{ W / 2 - 220, H / 2 - 30, W / 2 - 40, H / 2 + 30 };
            Rect rExit{ W / 2 + 40, H / 2 - 30, W / 2 + 220, H / 2 + 30 };
            drawButton(rRestart, 0.20f, 0.55f, 0.20f, "Restart");
            drawButton(rExit, 0.55f, 0.15f, 0.15f, "Exit");
            glutSwapBuffers();
            });

        glutMouseFunc([](int button, int state, int x, int y) {
            if (button != GLUT_LEFT_BUTTON || state != GLUT_DOWN) return;
            y = H - y;
            Rect rRestart{ W / 2 - 220, H / 2 - 30, W / 2 - 40, H / 2 + 30 };
            Rect rExit{ W / 2 + 40, H / 2 - 30, W / 2 + 220, H / 2 + 30 };
            if (inRect(rRestart, x, y)) {
                if (gEndWin) { glutDestroyWindow(gEndWin); gEndWin = 0; }
                glutSetWindow(gMainWin); glutShowWindow();
                resetToEditing();
            }
            else if (inRect(rExit, x, y)) {
                glutLeaveMainLoop();
            }
            });

        glutPostRedisplay();
    }
}

static void timerFunc(int) {
    static int prevMS = glutGet(GLUT_ELAPSED_TIME);
    int nowMS = glutGet(GLUT_ELAPSED_TIME);
    float dt = (nowMS - prevMS) * 0.001f;
    prevMS = nowMS;

    drawBackground(dt);
    simulate(dt);

    glutPostRedisplay();
    glutTimerFunc(16, timerFunc, 0);
}

// -----------------------------------------------------------------------------
// Init + main
// -----------------------------------------------------------------------------
static void initGL() {
    glClearColor(0.02f, 0.02f, 0.045f, 1.0f);
    glMatrixMode(GL_PROJECTION); glLoadIdentity(); gluOrtho2D(0, W, 0, H);
    glMatrixMode(GL_MODELVIEW);  glLoadIdentity();
    glDisable(GL_DEPTH_TEST);
    initStars();
    targetPos = bez(tBezier, P0, P1, P2, P3);

    // Energy (unchanged—already clear)
    {
        static const int T[] = { 523,659,784,1046 };
        static const int L[] = { 80,  80,  90,  120 };
        WAV_COLLECT = makeSequence(T, L, 4, 110, 22050);
    }

    // BOOST SFX: two sharp sweeps for “lightning” character (kept) (UPDATED tag retained)
    {   // up-chirp then snap down-chirp, loud & bright (volume 120 / 110)
        WavMem up = makeSweepWav(1000, 3600, 120, 120);  // (UPDATED)
        WavMem down = makeSweepWav(3600, 1800, 80, 110);  // (UPDATED)
        std::vector<const WavMem*> parts = { &up, &down }; // (UPDATED)
        WAV_POWER1 = concatMany(parts);                    // (UPDATED)
    }

    // Shield, Hit, Win, Lose, Music
    {
        static const int T[] = { 1600,1000,1600 }; static const int L[] = { 140,140,200 };
        WAV_POWER2 = makeSequence(T, L, 3, 85);
    }
    WAV_HIT = makeSweepWav(700, 220, 300, 95);
    {
        static const int T[] = { 880,988,1175,1319 }; static const int L[] = { 160,160,160,300 };
        WAV_WIN = makeSequence(T, L, 4, 60);
    }
    {
        static const int T[] = { 392,330,294 }; static const int L[] = { 220,220,300 };
        WAV_LOSE = makeSequence(T, L, 3, 60);
    }
    {
        static const int T[] = { 440,554,659,554,440,440,392,440 }; static const int L[] = { 220,220,220,220,300,180,200,380 };
        WAV_MUSIC = makeSequence(T, L, 8, 40, 22050);
    }

    updateCursor();
}

// (UPDATED) forward declaration for GLUT mouse callback
static void onMouse(int button, int state, int x, int y);

int main(int argc, char** argv) {
    glutInit(&argc, argv);
    glutInitWindowSize(W, H);
    glutInitDisplayMode(GLUT_DOUBLE | GLUT_RGB);
    gMainWin = glutCreateWindow("DMET 502 - Assignment 1 (2D Game)");

    initGL();

    glutDisplayFunc(renderScene);
    glutKeyboardFunc(onKeyDown);
    glutKeyboardUpFunc(onKeyUp);
    glutSpecialFunc(onSpDown);
    glutSpecialUpFunc(onSpUp);
    glutMouseFunc(onMouse);
    glutTimerFunc(16, timerFunc, 0);

    glutMainLoop();
    return 0;
}
