// ============================================================
//  Computer Graphics Project - "Day & Night City"
//  OpenGL (Fixed Pipeline) + GLUT, C++ (Visual Studio)
//
//  What is inside (topic -> where it is used)
//   - Scan conversion : Bresenham line, Midpoint circle, scanline polygon fill   (speedometer + minimap)
//   - Clipping        : Cohen-Sutherland (lines), Sutherland-Hodgman (polygons)  (minimap)
//   - Transformations : translate / rotate / scale for the car, wheels, people, trees, wind turbines
//   - 3D viewing      : perspective chase camera + bumper camera, orthographic top view (key C)
//   - Lighting        : the sun (directional light), 2 headlight spotlights, glowing windows and street lamps
//   - Colours         : Gouraud shading, sky / light colours that change during the day, fog
//   - Shadows         : planar projection (shadow matrix) + stencil buffer
//   - Reflection      : mirror pond with the stencil buffer
//   - Animation       : driving, day/night cycle, walking people, fountain, wind turbines, swaying trees, clouds
//   - Collision       : car against buildings, pond, trees, lamps, benches, people and the city border
//   - Sound           : engine (pitch follows the speed), music, brake, crash, horn (wav files, miniaudio)
//
//  Controls: W/S (or arrows) accelerate / brake      A/D (or arrows) steer
//            SPACE horn     C camera     H headlights     M music     I help
//            P pause the time     hold T = fast-forward the time     R respawn     ESC exit
// ============================================================

#include <windows.h>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>
#include <algorithm>
#include <thread>
#include <atomic>
#include <GL/glut.h>
#include <GL/glu.h>
#include <cmath>
#include <cstdlib>
#include <cctype>

// miniaudio: put miniaudio.h next to this file (same folder as main_1.cpp)
#define MA_NO_ENCODING
#define MA_NO_GENERATION
#define MINIAUDIO_IMPLEMENTATION
#include "miniaudio.h"

const float PI = 3.14159265f;

// ---------- state ----------
int   winW = 1000, winH = 650;
bool  keys[256] = {};
float carX = -30.f, carZ = -45.f;   // start: on the street, heading east
float carAngle = 90.f;              // heading (degrees, around Y)
float speed = 0.f;                  // units / second
float wheelRot = 0.f;               // wheel rotation (degrees)
int   lastTime = 0;
float animTime = 0.f;               // seconds since the start (drives all the animations)
int   camMode = 0;                  // 0 = chase (perspective), 1 = bumper (perspective), 2 = top view (orthographic)
bool  showHelp = true;
float camX = 0.f, camY = 4.f, camZ = 0.f;

// ---------- day / night ----------
float timeAngle  = 1.0f;            // sun angle in radians (day/night cycle)
bool  paused     = false;           // P pauses the cycle
float bladeAngle = 0.f;             // wind turbine rotation (degrees)
bool  headlightsOn   = false;       // computed each frame (automatic at night)
bool  headlightsFlip = false;       // H inverts the automatic behaviour
float dayFactor  = 1.f;             // 0 = night ... 1 = full day
float nightAmt   = 0.f;             // 0 = day ... 1 = deep night (windows and street lamps switch on)
float skyCol[3]  = { 0.5f, 0.75f, 0.95f };
GLfloat lightDiff[4] = { 1.f, 0.95f, 0.85f, 1.f };
GLfloat lightAmb[4]  = { 0.25f, 0.25f, 0.25f, 1.f };

GLfloat sunPos[4]    = { 50.f, 80.f, 30.f, 1.f };   // positional light (the sun) used for lighting
GLfloat shadowDir[4] = { 0.5f, 1.f, 0.3f, 0.f };    // directional version used by the shadow matrix
bool    shadowPass = false;                         // true while drawing shadows

// colour setter: ignored during the shadow pass so shadows stay black
inline void setColor(float r, float g, float b) {
    if (!shadowPass) glColor3f(r, g, b);
}

// Planar shadow matrix: flattens geometry onto the plane y = 0, looking from the light L
// (L is a direction when L[3] = 0, a position when L[3] = 1)
void shadowMatrix(GLfloat m[16], const GLfloat L[4]) {
    float dot = L[1];                              // plane (0,1,0,0) . L
    m[0] = dot;  m[4] = -L[0]; m[8]  = 0.f;  m[12] = 0.f;
    m[1] = 0.f;  m[5] = 0.f;   m[9]  = 0.f;  m[13] = 0.f;
    m[2] = 0.f;  m[6] = -L[2]; m[10] = dot;  m[14] = 0.f;
    m[3] = 0.f;  m[7] = -L[3]; m[11] = 0.f;  m[15] = dot;
}

inline float lerpf(float a, float b, float t) { return a + (b - a) * t; }

// Day/night cycle: moves the sun along an arc and recolours sky + light
void updateSun() {
    float s = sinf(timeAngle);                                  // sun height (-1..1)
    dayFactor = fminf(fmaxf((s + 0.1f) / 0.4f, 0.f), 1.f);      // 0 night .. 1 day
    nightAmt  = fminf(fmaxf((0.5f - dayFactor) / 0.5f, 0.f), 1.f);
    float dusk = fmaxf(0.f, 1.f - fabsf(s - 0.05f) / 0.3f);     // sunrise/sunset glow

    sunPos[0] = cosf(timeAngle) * 80.f;
    sunPos[1] = fmaxf(s * 80.f, 30.f);        // never below 30 so the light stays above the ground
    sunPos[2] = 30.f;
    sunPos[3] = 1.f;

    shadowDir[0] = cosf(timeAngle) * 0.9f;    // shadows: a directional light, so tall buildings stay correct
    shadowDir[1] = fmaxf(s, 0.45f);
    shadowDir[2] = 0.35f;
    shadowDir[3] = 0.f;

    const float daySky[3]   = { 0.50f, 0.75f, 0.95f }, nightSky[3] = { 0.02f, 0.03f, 0.09f };
    const float dayDiff[3]  = { 1.00f, 0.95f, 0.85f }, nightDiff[3] = { 0.14f, 0.17f, 0.34f };
    const float dayAmb[3]   = { 0.28f, 0.28f, 0.28f }, nightAmb[3]  = { 0.07f, 0.08f, 0.15f };
    const float sunsetSky[3] = { 0.95f, 0.50f, 0.25f }, sunsetLight[3] = { 1.00f, 0.55f, 0.30f };

    for (int i = 0; i < 3; i++) {
        skyCol[i]    = lerpf(lerpf(nightSky[i],  daySky[i],  dayFactor), sunsetSky[i],   dusk * 0.55f);
        lightDiff[i] = lerpf(lerpf(nightDiff[i], dayDiff[i], dayFactor), sunsetLight[i], dusk * 0.50f);
        lightAmb[i]  = lerpf(nightAmb[i], dayAmb[i], dayFactor);
    }
}

// clock shown on the screen: the sun rises at 06:00 (angle 0), noon at pi/2, sunset at 18:00
void clockString(char* out, size_t n) {
    float h = fmodf(6.f + timeAngle / (2.f * PI) * 24.f, 24.f);
    int hh = (int)h, mm = (int)((h - hh) * 60.f);
    snprintf(out, n, "%02d:%02d", hh, mm);
}


// ============================================================
//  Rasterization algorithms (written by hand - Lecture 3)
// ============================================================
inline void putPixel(int x, int y) { glVertex2f(x + 0.5f, y + 0.5f); }   // centre of the pixel

// Bresenham line (all octants)
void bresenhamLine(int x0, int y0, int x1, int y1) {
    int dx = abs(x1 - x0), dy = -abs(y1 - y0);
    int sx = x0 < x1 ? 1 : -1, sy = y0 < y1 ? 1 : -1;
    int err = dx + dy;
    while (true) {
        putPixel(x0, y0);
        if (x0 == x1 && y0 == y1) break;
        int e2 = 2 * err;
        if (e2 >= dy) { err += dy; x0 += sx; }
        if (e2 <= dx) { err += dx; y0 += sy; }
    }
}

// Midpoint circle (8-way symmetry)
void midpointCircle(int cx, int cy, int r) {
    int x = 0, y = r, d = 1 - r;
    while (x <= y) {
        putPixel(cx + x, cy + y); putPixel(cx - x, cy + y);
        putPixel(cx + x, cy - y); putPixel(cx - x, cy - y);
        putPixel(cx + y, cy + x); putPixel(cx - y, cy + x);
        putPixel(cx + y, cy - x); putPixel(cx - y, cy - x);
        x++;
        if (d < 0) d += 2 * x + 1;
        else { y--; d += 2 * (x - y) + 1; }
    }
}

void drawMinimap();   // defined after the pond / collision code

// ============================================================
//  Clipping + polygon fill (written by hand - Lecture 5)
// ============================================================
struct Pt { float x, y; };
typedef std::vector<Pt> Poly;

// ---- Cohen-Sutherland line clipping ----
const int CS_LEFT = 1, CS_RIGHT = 2, CS_BOTTOM = 4, CS_TOP = 8;

int csCode(float x, float y, float xmin, float ymin, float xmax, float ymax) {
    int c = 0;
    if (x < xmin) c |= CS_LEFT;   else if (x > xmax) c |= CS_RIGHT;
    if (y < ymin) c |= CS_BOTTOM; else if (y > ymax) c |= CS_TOP;
    return c;
}

// returns false if the segment is completely outside; otherwise clips it in place
bool clipLineCS(float& x0, float& y0, float& x1, float& y1,
                float xmin, float ymin, float xmax, float ymax) {
    int c0 = csCode(x0, y0, xmin, ymin, xmax, ymax), c1 = csCode(x1, y1, xmin, ymin, xmax, ymax);
    while (true) {
        if (!(c0 | c1)) return true;                  // both inside: accept
        if (c0 & c1)    return false;                 // both on the same outer side: reject
        int c = c0 ? c0 : c1;                         // pick an endpoint that is outside
        float x, y;
        if      (c & CS_TOP)    { x = x0 + (x1 - x0) * (ymax - y0) / (y1 - y0); y = ymax; }
        else if (c & CS_BOTTOM) { x = x0 + (x1 - x0) * (ymin - y0) / (y1 - y0); y = ymin; }
        else if (c & CS_RIGHT)  { y = y0 + (y1 - y0) * (xmax - x0) / (x1 - x0); x = xmax; }
        else                    { y = y0 + (y1 - y0) * (xmin - x0) / (x1 - x0); x = xmin; }
        if (c == c0) { x0 = x; y0 = y; c0 = csCode(x0, y0, xmin, ymin, xmax, ymax); }
        else         { x1 = x; y1 = y; c1 = csCode(x1, y1, xmin, ymin, xmax, ymax); }
    }
}

// ---- Sutherland-Hodgman polygon clipping (one window edge at a time) ----
bool shInside(const Pt& p, int e, float xmin, float ymin, float xmax, float ymax) {
    switch (e) {
        case 0:  return p.x >= xmin;
        case 1:  return p.x <= xmax;
        case 2:  return p.y >= ymin;
        default: return p.y <= ymax;
    }
}
Pt shIntersect(const Pt& a, const Pt& b, int e, float xmin, float ymin, float xmax, float ymax) {
    Pt r;
    if (e < 2) {                                      // vertical edge x = c
        float c = (e == 0) ? xmin : xmax, t = (c - a.x) / (b.x - a.x);
        r.x = c; r.y = a.y + t * (b.y - a.y);
    } else {                                          // horizontal edge y = c
        float c = (e == 2) ? ymin : ymax, t = (c - a.y) / (b.y - a.y);
        r.y = c; r.x = a.x + t * (b.x - a.x);
    }
    return r;
}
Poly clipPolygon(const Poly& poly, float xmin, float ymin, float xmax, float ymax) {
    Poly out = poly;
    for (int e = 0; e < 4 && !out.empty(); e++) {
        Poly in = out; out.clear();
        for (size_t i = 0; i < in.size(); i++) {
            const Pt& a = in[(i + in.size() - 1) % in.size()];
            const Pt& b = in[i];
            bool ain = shInside(a, e, xmin, ymin, xmax, ymax), bin = shInside(b, e, xmin, ymin, xmax, ymax);
            if (bin) {
                if (!ain) out.push_back(shIntersect(a, b, e, xmin, ymin, xmax, ymax));
                out.push_back(b);
            } else if (ain) {
                out.push_back(shIntersect(a, b, e, xmin, ymin, xmax, ymax));
            }
        }
    }
    return out;
}

// ---- Scanline polygon fill (even-odd rule). Call inside glBegin(GL_POINTS) ----
void fillPolygon(const Poly& p) {
    size_t n = p.size();
    if (n < 3) return;
    float ymin = p[0].y, ymax = p[0].y;
    for (size_t i = 1; i < n; i++) { ymin = fminf(ymin, p[i].y); ymax = fmaxf(ymax, p[i].y); }
    for (int y = (int)ceilf(ymin); y <= (int)floorf(ymax); y++) {
        std::vector<float> xs;                         // x of every edge crossing this scanline
        for (size_t i = 0; i < n; i++) {
            const Pt& a = p[i]; const Pt& b = p[(i + 1) % n];
            if (a.y == b.y) continue;                  // skip horizontal edges
            if (y >= fminf(a.y, b.y) && y < fmaxf(a.y, b.y))
                xs.push_back(a.x + (y - a.y) * (b.x - a.x) / (b.y - a.y));
        }
        std::sort(xs.begin(), xs.end());
        for (size_t k = 0; k + 1 < xs.size(); k += 2)  // fill between pairs of crossings
            for (int x = (int)ceilf(xs[k]); x <= (int)floorf(xs[k + 1]); x++) putPixel(x, y);
    }
}


// ============================================================
//  City layout: 3 x 3 blocks separated by 4 streets (built once by buildCity)
//    streets : 8 units wide, centre lines at -45, -15, 15, 45 (for x and for z)
//    blocks  : 22 x 22 = sidewalk (2 wide) + 18 x 18 area for the buildings
//    the centre block is a park with the pond and the fountain
// ============================================================
const float ROAD_C[4]  = { -45.f, -15.f, 15.f, 45.f };
const float ROAD_HALF  = 4.f;
const float BLOCK_HALF = 11.f;
const float CITY_HALF  = 49.f;
const float LIMIT      = 49.2f;       // the car cannot go further (the hedge starts there)

// people walk on a rounded square around every block (sidewalk centre line)
const float PATH_H   = 10.2f;                         // half size of the walking path
const float PATH_RC  = 1.5f;                          // corner radius
const float PATH_LS  = 2.f * (PATH_H - PATH_RC);      // straight part of one side
const float PATH_LA  = 0.5f * PI * PATH_RC;           // quarter circle at a corner
const float PATH_LEN = 4.f * (PATH_LS + PATH_LA);

struct Building { float x, z, w, d, h, r, g, b; int id, doorFace; };
struct Circle   { float x, z, rad; };
struct Tree     { float x, z, s, phase, r, g, b; int type; };
struct Lamp     { float x, z, dx, dz; };
struct Bench    { float x, z, ang; };
struct Plaza    { float x, z; };
struct Person   { float cx, cz, s, dir, speed, lane, phase, startle, x, z, heading;
                  float shirt[3], pants[3], skin[3], hair[3]; };
struct Cloud    { float x, y, z, size, speed; };

std::vector<Building> buildings;
std::vector<Circle>   colliders;          // trees, lamps, benches, monuments
std::vector<Tree>     trees, forest;
std::vector<Lamp>     lamps;
std::vector<Bench>    benches;
std::vector<Plaza>    plazas;
std::vector<Person>   people;
std::vector<Cloud>    clouds;
float  starDir[160][3];
GLuint streetList = 0;

float blockC(int i) { return (i - 1) * 30.f; }       // block centre for index 0, 1, 2 -> -30, 0, 30

unsigned rngState = 2463534242u;
float frand() {                                       // small deterministic random generator (0..1)
    rngState = rngState * 1664525u + 1013904223u;
    return ((rngState >> 8) & 0xFFFF) / 65535.f;
}

// what is on the ground here? 0 asphalt, 1 sidewalk, 2 block courtyard, 3 park lawn
int regionAt(float x, float z) {
    for (int i = 0; i < 4; i++)
        if (fabsf(x - ROAD_C[i]) < ROAD_HALF || fabsf(z - ROAD_C[i]) < ROAD_HALF) return 0;
    for (int ix = 0; ix < 3; ix++)
        for (int iz = 0; iz < 3; iz++) {
            float u = fabsf(x - blockC(ix)), v = fabsf(z - blockC(iz));
            if (u < BLOCK_HALF && v < BLOCK_HALF) {
                if (u > 9.f || v > 9.f) return 1;
                return (ix == 1 && iz == 1) ? 3 : 2;
            }
        }
    return 1;
}

// ---------- walking path of the people (rounded square) ----------
// s = distance along the path, lane = sideways offset, head = heading (degrees) when walking towards +s
void pathPoint(float s, float lane, float& x, float& z, float& head) {
    s = fmodf(s, PATH_LEN); if (s < 0.f) s += PATH_LEN;
    float seg = PATH_LS + PATH_LA;
    int k = (int)(s / seg); if (k > 3) k = 3;
    float t = s - k * seg;
    float hs = PATH_LS * 0.5f;
    float sxs[4] = { -hs, PATH_H, hs, -PATH_H };
    float szs[4] = { -PATH_H, -hs, PATH_H, hs };
    float th0[4] = { 90.f, 0.f, -90.f, 180.f };         // heading of each straight part
    float a0 = th0[k] * PI / 180.f, dx = sinf(a0), dz = cosf(a0);
    float px, pz, th;
    if (t <= PATH_LS) {
        px = sxs[k] + dx * t; pz = szs[k] + dz * t; th = th0[k];
    } else {                                            // left turn around the corner
        float ex = sxs[k] + dx * PATH_LS, ez = szs[k] + dz * PATH_LS;
        float cx = ex + PATH_RC * (-cosf(a0)), cz = ez + PATH_RC * sinf(a0);   // arc centre
        float u = (t - PATH_LS) / PATH_LA;
        th = th0[k] - 90.f * u;
        float ar = th * PI / 180.f;
        px = cx + PATH_RC * cosf(ar); pz = cz - PATH_RC * sinf(ar);
    }
    float hr = th * PI / 180.f;
    x = px + (-cosf(hr)) * lane;                        // lane = offset to the left of the walking direction
    z = pz + sinf(hr) * lane;
    head = th;
}

void updatePeople(float dt) {
    for (size_t i = 0; i < people.size(); i++) {
        Person& p = people[i];
        if (p.startle > 0.f) p.startle -= dt;
        float dxc = carX - p.x, dzc = carZ - p.z;
        bool stop = (p.startle > 0.f) || (dxc * dxc + dzc * dzc < 16.f);   // wait while the car is close
        if (!stop) { p.s += p.dir * p.speed * dt; p.phase += p.speed * dt * 3.4f; }
        float x, z, th;
        pathPoint(p.s, p.dir > 0.f ? p.lane : -p.lane, x, z, th);
        p.x = p.cx + x; p.z = p.cz + z;
        p.heading = th + (p.dir > 0.f ? 0.f : 180.f);
    }
}

void startlePeople() {                                  // the horn scares the people around the car
    for (size_t i = 0; i < people.size(); i++) {
        float dx = carX - people[i].x, dz = carZ - people[i].z;
        if (dx * dx + dz * dz < 14.f * 14.f) people[i].startle = 0.9f;
    }
}

// ---------- building the city ----------
void addTree(float x, float z) {
    Tree t;
    t.x = x; t.z = z; t.s = 0.85f + frand() * 0.35f; t.phase = frand() * 6.28f;
    t.type = (frand() < 0.35f) ? 1 : 0;
    t.r = 0.10f + frand() * 0.10f; t.g = 0.42f + frand() * 0.25f; t.b = 0.12f + frand() * 0.10f;
    trees.push_back(t);
    colliders.push_back(Circle{ x, z, 0.45f });
}

void addForestTree(float x, float z) {
    Tree t;
    t.x = x; t.z = z; t.s = 1.2f + frand() * 0.8f; t.phase = frand() * 6.28f; t.type = 1;
    t.r = 0.06f + frand() * 0.08f; t.g = 0.30f + frand() * 0.18f; t.b = 0.10f + frand() * 0.08f;
    forest.push_back(t);
}

void addLamp(float x, float z, float dx, float dz) {
    lamps.push_back(Lamp{ x, z, dx, dz });
    colliders.push_back(Circle{ x, z, 0.3f });
}

void buildCity() {
    buildings.clear(); colliders.clear(); trees.clear(); forest.clear();
    lamps.clear(); benches.clear(); plazas.clear(); people.clear(); clouds.clear();

    const float palette[8][3] = {
        { 0.78f, 0.70f, 0.58f }, { 0.66f, 0.36f, 0.30f }, { 0.55f, 0.60f, 0.68f }, { 0.86f, 0.86f, 0.82f },
        { 0.52f, 0.52f, 0.55f }, { 0.72f, 0.56f, 0.40f }, { 0.42f, 0.52f, 0.58f }, { 0.78f, 0.45f, 0.38f } };
    const float shirts[8][3] = {
        { 0.85f, 0.20f, 0.20f }, { 0.20f, 0.45f, 0.85f }, { 0.95f, 0.80f, 0.20f }, { 0.25f, 0.70f, 0.35f },
        { 0.90f, 0.90f, 0.90f }, { 0.60f, 0.25f, 0.70f }, { 0.95f, 0.50f, 0.15f }, { 0.15f, 0.15f, 0.20f } };
    const float skins[4][3] = { { 0.96f, 0.80f, 0.69f }, { 0.87f, 0.66f, 0.50f }, { 0.70f, 0.50f, 0.36f }, { 0.45f, 0.30f, 0.22f } };
    const float hairs[5][3] = { { 0.10f, 0.08f, 0.06f }, { 0.35f, 0.22f, 0.10f }, { 0.75f, 0.60f, 0.25f }, { 0.50f, 0.50f, 0.50f }, { 0.55f, 0.15f, 0.10f } };

    int id = 0;
    const int types[9] = { 0, 3, 1, 2, -1, 0, 1, 2, 3 };       // block type by ix * 3 + iz  (-1 = park)

    for (int ix = 0; ix < 3; ix++)
        for (int iz = 0; iz < 3; iz++) {
            float cx = blockC(ix), cz = blockC(iz);
            int t = types[ix * 3 + iz];

            auto add = [&](float ox, float oz, float w, float d, float hmin, float hmax) {
                Building b;
                b.x = cx + ox; b.z = cz + oz; b.w = w; b.d = d;
                b.h = hmin + frand() * (hmax - hmin);
                const float* c = palette[(id * 3 + ix + iz * 2) % 8];
                b.r = c[0]; b.g = c[1]; b.b = c[2];
                b.id = id++;
                if (w > 12.f)      b.doorFace = (oz >= 0.f) ? 0 : 1;           // door on the long side, towards the street
                else if (d > 12.f) b.doorFace = (ox >= 0.f) ? 2 : 3;
                else               b.doorFace = (b.id % 2) ? ((ox >= 0.f) ? 2 : 3) : ((oz >= 0.f) ? 0 : 1);
                buildings.push_back(b);
            };

            const float C = 4.5f, S = 8.5f, L = 17.5f;
            if (t == 0) {                                       // four towers
                add(-C, -C, S, S, 8, 24); add(C, -C, S, S, 8, 24); add(-C, C, S, S, 8, 24); add(C, C, S, S, 8, 24);
            } else if (t == 1) {                                // long slab on the left + two towers
                add(-C, 0, S, L, 6, 13); add(C, -C, S, S, 8, 24); add(C, C, S, S, 8, 24);
            } else if (t == 2) {                                // long slab at the top + two towers
                add(0, C, L, S, 6, 13); add(-C, -C, S, S, 8, 24); add(C, -C, S, S, 8, 24);
            } else if (t == 3) {                                // three buildings + a small plaza
                int skip = (ix + iz * 2) % 4;
                const float ox[4] = { -C, C, -C, C }, oz[4] = { -C, -C, C, C };
                for (int k = 0; k < 4; k++) {
                    if (k == skip) {
                        float px = cx + ox[k], pz = cz + oz[k];
                        plazas.push_back(Plaza{ px, pz });
                        colliders.push_back(Circle{ px, pz, 1.7f });
                        addTree(px - 3.f, pz - 3.f); addTree(px + 3.f, pz - 3.f);
                        addTree(px - 3.f, pz + 3.f); addTree(px + 3.f, pz + 3.f);
                    } else add(ox[k], oz[k], S, S, 8, 24);
                }
            }

            if (t >= 0) {                                       // trees on the inner side of the sidewalk
                float tt = ((ix + iz) % 2) ? 5.f : -5.f;
                addTree(cx + tt, cz - 9.45f); addTree(cx - tt, cz + 9.45f);
                addTree(cx - 9.45f, cz + tt); addTree(cx + 9.45f, cz - tt);
            } else {                                            // the park: trees + benches around the pond
                const float TP[12][2] = { { 8.5f, 8.5f }, { -8.5f, 8.5f }, { 8.5f, -8.5f }, { -8.5f, -8.5f },
                                          { 8.4f, 4.5f }, { 8.4f, -4.5f }, { -8.4f, 4.5f }, { -8.4f, -4.5f },
                                          { 4.5f, 8.4f }, { -4.5f, 8.4f }, { 4.5f, -8.4f }, { -4.5f, -8.4f } };
                for (int k = 0; k < 12; k++) addTree(cx + TP[k][0], cz + TP[k][1]);
                const float BP[4][3] = { { 0.f, 8.3f, 0.f }, { 0.f, -8.3f, 180.f }, { 8.3f, 0.f, 90.f }, { -8.3f, 0.f, -90.f } };
                for (int k = 0; k < 4; k++) {
                    benches.push_back(Bench{ cx + BP[k][0], cz + BP[k][1], BP[k][2] });
                    colliders.push_back(Circle{ cx + BP[k][0], cz + BP[k][1], 0.9f });
                }
            }

            // street lamps on the outer side of the sidewalk (the lamp head hangs over the street)
            const float LR = 10.85f, dg = 0.7071f;
            addLamp(cx - LR, cz - LR, -dg, -dg); addLamp(cx + LR, cz - LR, dg, -dg);
            addLamp(cx - LR, cz + LR, -dg, dg);  addLamp(cx + LR, cz + LR, dg, dg);
            addLamp(cx, cz - LR, 0.f, -1.f); addLamp(cx, cz + LR, 0.f, 1.f);
            addLamp(cx - LR, cz, -1.f, 0.f); addLamp(cx + LR, cz, 1.f, 0.f);

            // 3 people walking around the block
            for (int k = 0; k < 3; k++) {
                Person p;
                p.cx = cx; p.cz = cz; p.s = frand() * PATH_LEN; p.dir = (k % 2) ? 1.f : -1.f;
                p.speed = 1.0f + frand() * 0.7f; p.lane = (frand() - 0.5f) * 0.5f;
                p.phase = frand() * 6.28f; p.startle = 0.f; p.x = p.z = p.heading = 0.f;
                const float* sh = shirts[(int)(frand() * 7.99f)];
                const float* sk = skins[(int)(frand() * 3.99f)];
                const float* hr = hairs[(int)(frand() * 4.99f)];
                for (int c = 0; c < 3; c++) { p.shirt[c] = sh[c]; p.skin[c] = sk[c]; p.hair[c] = hr[c]; }
                float jean = 0.18f + frand() * 0.25f;
                p.pants[0] = jean; p.pants[1] = jean + 0.04f; p.pants[2] = jean + 0.18f;
                people.push_back(p);
            }
        }

    // hedge-side forest (only decoration)
    for (int row = 0; row < 3; row++) {
        float dist = 57.f + row * 7.f;
        for (float t = -78.f; t <= 78.f; t += 5.5f) {
            float j1 = (frand() - 0.5f) * 3.f, j2 = (frand() - 0.5f) * 3.f;
            addForestTree(t + j1,  dist + j2); addForestTree(t + j1, -dist - j2);
            addForestTree( dist + j2, t + j1); addForestTree(-dist - j2, t + j1);
        }
    }

    for (int i = 0; i < 9; i++) {
        Cloud c;
        c.x = frand() * 300.f - 150.f; c.z = frand() * 300.f - 150.f; c.y = 45.f + frand() * 20.f;
        c.size = 0.8f + frand() * 0.9f; c.speed = 1.5f + frand() * 2.f;
        clouds.push_back(c);
    }
    for (int i = 0; i < 160; i++) {                     // stars on the upper half of the sky
        float a = frand() * 6.2832f, y = 0.08f + frand() * 0.92f, rr = sqrtf(1.f - y * y);
        starDir[i][0] = rr * cosf(a); starDir[i][1] = y; starDir[i][2] = rr * sinf(a);
    }
    updatePeople(0.f);
}

// ============================================================
//  HUD: speedometer drawn only with our own algorithms
// ============================================================
void drawText(const char* s, float x, float y, void* font) {
    glRasterPos2f(x, y);
    for (; *s; s++) glutBitmapCharacter(font, *s);
}
float textWidth(const char* s, void* font) {
    int w = 0;
    for (; *s; s++) w += glutBitmapWidth(font, *s);
    return (float)w;
}
void panel(float x0, float y0, float x1, float y1, float alpha) {
    glEnable(GL_BLEND); glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glColor4f(0.03f, 0.03f, 0.08f, alpha);
    glBegin(GL_QUADS);
    glVertex2f(x0, y0); glVertex2f(x1, y0); glVertex2f(x1, y1); glVertex2f(x0, y1);
    glEnd();
    glDisable(GL_BLEND);
}

void drawHUD() {
    glMatrixMode(GL_PROJECTION); glPushMatrix(); glLoadIdentity();
    gluOrtho2D(0, winW, 0, winH);
    glMatrixMode(GL_MODELVIEW);  glPushMatrix(); glLoadIdentity();
    glDisable(GL_LIGHTING); glDisable(GL_DEPTH_TEST);

    // ---- speedometer: midpoint circle + Bresenham lines ----
    int cx = winW - 110, cy = 110, r = 80;
    glPointSize(2.f);
    glBegin(GL_POINTS);
    setColor(1.f, 1.f, 1.f);
    midpointCircle(cx, cy, r);
    midpointCircle(cx, cy, r - 3);
    for (int i = 0; i <= 10; i++) {                                 // tick marks
        float a = (225.f - i * 27.f) * PI / 180.f;
        bresenhamLine(cx + (int)((r - 12) * cosf(a)), cy + (int)((r - 12) * sinf(a)),
                      cx + (int)((r - 4)  * cosf(a)), cy + (int)((r - 4)  * sinf(a)));
    }
    float t = fminf(fabsf(speed) / 15.f, 1.f);                      // needle
    float a = (225.f - t * 270.f) * PI / 180.f;
    setColor(1.f, 0.2f, 0.2f);
    bresenhamLine(cx, cy, cx + (int)((r - 15) * cosf(a)), cy + (int)((r - 15) * sinf(a)));
    glEnd();

    char buf[64];
    snprintf(buf, sizeof(buf), "%d km/h", (int)(fabsf(speed) * 8.f + 0.5f));
    glColor3f(1.f, 1.f, 1.f);
    drawText(buf, cx - textWidth(buf, GLUT_BITMAP_HELVETICA_18) / 2.f, cy - 40.f, GLUT_BITMAP_HELVETICA_18);

    drawMinimap();

    // ---- clock + camera name (top centre) ----
    char clk[16]; clockString(clk, sizeof(clk));
    const char* camName[3] = { "Chase camera", "Bumper camera", "Top view (orthographic)" };
    snprintf(buf, sizeof(buf), "%s   |   %s", clk, camName[camMode]);
    float tw = textWidth(buf, GLUT_BITMAP_HELVETICA_18);
    panel(winW / 2.f - tw / 2.f - 12.f, winH - 40.f, winW / 2.f + tw / 2.f + 12.f, winH - 10.f, 0.55f);
    glColor3f(1.f, 0.95f, 0.7f);
    drawText(buf, winW / 2.f - tw / 2.f, winH - 32.f, GLUT_BITMAP_HELVETICA_18);

    // ---- help (I to hide) ----
    if (showHelp) {
        const char* lines[6] = {
            "W / S or Up / Down : gas / brake",
            "A / D or Left / Right : steer",
            "SPACE : horn (the people jump!)",
            "C : camera    H : headlights    M : music",
            "P : pause time    T : fast time    R : respawn",
            "I : hide this help" };
        panel(10.f, 10.f, 345.f, 130.f, 0.55f);
        glColor3f(1.f, 1.f, 1.f);
        for (int i = 0; i < 6; i++) drawText(lines[i], 20.f, 112.f - i * 18.f, GLUT_BITMAP_HELVETICA_12);
    }

    glEnable(GL_DEPTH_TEST); glEnable(GL_LIGHTING);
    glMatrixMode(GL_PROJECTION); glPopMatrix();
    glMatrixMode(GL_MODELVIEW);  glPopMatrix();
}

// ============================================================
//  Scene objects
// ============================================================
void drawBox(float sx, float sy, float sz) {
    glPushMatrix(); glScalef(sx, sy, sz); glutSolidCube(1.0); glPopMatrix();
}

// Cylinder along +Z with two caps (GLU, works with classic GLUT)
void drawCylinder(float r, float h) {
    static GLUquadric* q = gluNewQuadric();
    gluCylinder(q, r, r, h, 20, 1);
    gluDisk(q, 0.0, r, 20, 1);                                   // back cap
    glPushMatrix(); glTranslatef(0.f, 0.f, h);
    gluDisk(q, 0.0, r, 20, 1);                                   // front cap
    glPopMatrix();
}

void drawWheel(float x, float z, float rot) {
    glPushMatrix();
    glTranslatef(x, 0.35f, z);
    glRotatef(90.f, 0.f, 1.f, 0.f);          // axle along X
    glTranslatef(0.f, 0.f, -0.15f);
    glRotatef(rot, 0.f, 0.f, 1.f);           // spin
    setColor(0.1f, 0.1f, 0.1f);
    drawCylinder(0.35f, 0.3f);
    setColor(0.9f, 0.9f, 0.9f);             // white mark so rotation is visible
    glTranslatef(0.f, 0.2f, 0.16f);
    drawBox(0.08f, 0.25f, 0.3f);
    glPopMatrix();
}

void drawCarAt(float px, float pz, float ang, float wheel, float cr, float cg, float cb) {
    glPushMatrix();
    glTranslatef(px, 0.f, pz);
    glRotatef(ang, 0.f, 1.f, 0.f);

    setColor(cr, cg, cb);                   // body
    glPushMatrix(); glTranslatef(0.f, 0.65f, 0.f);  drawBox(1.4f, 0.5f, 2.6f); glPopMatrix();
    setColor(0.6f, 0.8f, 0.95f);            // cabin
    glPushMatrix(); glTranslatef(0.f, 1.1f, -0.2f); drawBox(1.2f, 0.45f, 1.3f); glPopMatrix();

    // headlight bulbs: glow (unlit colour) when the lights are on
    {
        bool on  = headlightsOn && !shadowPass;
        bool lit = glIsEnabled(GL_LIGHTING) == GL_TRUE;
        if (on) glDisable(GL_LIGHTING);
        setColor(on ? 1.f : 0.75f, on ? 1.f : 0.75f, on ? 0.75f : 0.65f);
        for (int sx = -1; sx <= 1; sx += 2) {
            glPushMatrix(); glTranslatef(0.5f * sx, 0.7f, 1.31f); drawBox(0.3f, 0.18f, 0.05f); glPopMatrix();
        }
        if (on && lit) glEnable(GL_LIGHTING);
    }

    drawWheel( 0.8f,  0.9f, wheel); drawWheel(-0.8f,  0.9f, wheel);
    drawWheel( 0.8f, -0.9f, wheel); drawWheel(-0.8f, -0.9f, wheel);
    glPopMatrix();
}

void drawCar() { drawCarAt(carX, carZ, carAngle, wheelRot, 0.85f, 0.1f, 0.1f); }   // the player

// ============================================================
//  Sound (miniaudio.h - one header file that mixes many sounds at the same time)
//  The .wav files must be next to the .vcxproj file:
//    engine_idle : looping engine (its pitch and volume follow the car speed)
//    music       : background loop
//    brake / crash / horn : one-shot effects
//  If a file is missing the console prints the exact path it was looking for.
// ============================================================
const char* F_ENGINE = "engine_idle.wav";
const char* F_MUSIC  = "music.wav";
const char* F_BRAKE  = "brake.wav";
const char* F_CRASH  = "crash.wav";
const char* F_HORN   = "horn.wav";

ma_engine gAudio;
ma_sound  sMusic, sEngine, sBrake, sCrash, sHorn;
bool audioOK = false, engOK = false, brakeOK = false, crashOK = false, hornOK = false, musicOK = false, musicMuted = false;

std::string fullPath(const char* f) {
    char buf[MAX_PATH];
    GetFullPathNameA(f, MAX_PATH, buf, NULL);
    return buf;
}
bool fileExists(const std::string& p) {
    DWORD a = GetFileAttributesA(p.c_str());
    return a != INVALID_FILE_ATTRIBUTES && !(a & FILE_ATTRIBUTE_DIRECTORY);
}

ma_context gCtx;
bool ctxOK = false;

// try the Windows audio back-ends one after the other (WASAPI, DirectSound, WinMM) and keep the first that really starts
bool startAudio() {
    const ma_backend order[3] = { ma_backend_wasapi, ma_backend_dsound, ma_backend_winmm };
    for (int i = 0; i < 3; i++) {
        const char* name = ma_get_backend_name(order[i]);
        ma_backend one[1] = { order[i] };
        if (ma_context_init(one, 1, NULL, &gCtx) != MA_SUCCESS) { printf("Sound: backend %s is not available\n", name); continue; }
        ma_engine_config cfg = ma_engine_config_init();
        cfg.pContext = &gCtx;
        ma_result r = ma_engine_init(&cfg, &gAudio);
        if (r == MA_SUCCESS) {
            r = ma_engine_start(&gAudio);
            Sleep(300);                                   // a device that stops right after starting is not usable
            if (r == MA_SUCCESS && ma_device_get_state(ma_engine_get_device(&gAudio)) == ma_device_state_started) {
                printf("Sound: using backend %s\n", name);
                ctxOK = true;
                return true;
            }
            ma_engine_uninit(&gAudio);
        }
        printf("Sound: backend %s could not start (error %d), trying the next one\n", name, (int)r);
        ma_context_uninit(&gCtx);
    }
    return false;
}

bool loadSnd(ma_sound& s, const char* file, bool loop, bool stream, float vol) {
    std::string p = fullPath(file);
    if (!fileExists(p)) { printf("Sound: file not found -> %s\n", p.c_str()); return false; }
    ma_uint32 flags = stream ? MA_SOUND_FLAG_STREAM : MA_SOUND_FLAG_DECODE;
    ma_result r = ma_sound_init_from_file(&gAudio, p.c_str(), flags, NULL, NULL, &s);
    if (r != MA_SUCCESS) { printf("Sound: could not load %s (miniaudio error %d)\n", file, (int)r); return false; }
    ma_sound_set_looping(&s, loop ? MA_TRUE : MA_FALSE);
    ma_sound_set_volume(&s, vol);
    return true;
}

void closeSounds() {
    if (!audioOK) return;
    audioOK = false;
    if (musicOK) ma_sound_uninit(&sMusic);
    if (engOK)   ma_sound_uninit(&sEngine);
    if (brakeOK) ma_sound_uninit(&sBrake);
    if (crashOK) ma_sound_uninit(&sCrash);
    if (hornOK)  ma_sound_uninit(&sHorn);
    ma_engine_uninit(&gAudio);
    if (ctxOK) ma_context_uninit(&gCtx);
}

void initSound() {
    if (!startAudio()) { printf("Sound: no audio backend could start on this computer.\n"); return; }
    audioOK = true;
    {
        char devName[256] = "?";
        ma_device_get_name(ma_engine_get_device(&gAudio), ma_device_type_playback, devName, sizeof(devName), NULL);
        printf("Sound: playing through [%s]  (%d Hz, %d channels)\n", devName,
               (int)ma_engine_get_sample_rate(&gAudio), (int)ma_engine_get_channels(&gAudio));
    }
    musicOK = loadSnd(sMusic,  F_MUSIC,  true,  true,  0.35f);
    engOK   = loadSnd(sEngine, F_ENGINE, true,  false, 0.f);
    brakeOK = loadSnd(sBrake,  F_BRAKE,  false, false, 0.7f);
    crashOK = loadSnd(sCrash,  F_CRASH,  false, false, 1.0f);
    hornOK  = loadSnd(sHorn,   F_HORN,   false, false, 0.8f);
    if (musicOK) ma_sound_start(&sMusic);
    if (engOK)   ma_sound_start(&sEngine);
    printf("Sound: device state = %d (1 = stopped, 2 = started)\n", (int)ma_device_get_state(ma_engine_get_device(&gAudio)));
    if (hornOK) { ma_sound_set_volume(&sHorn, 1.0f); ma_sound_start(&sHorn); printf("Sound: test horn played now\n"); }
    printf("Sound: music %s, engine %s, brake %s, crash %s, horn %s\n", musicOK ? "OK" : "MISSING", engOK ? "OK" : "MISSING",
           brakeOK ? "OK" : "MISSING", crashOK ? "OK" : "MISSING", hornOK ? "OK" : "MISSING");
    atexit(closeSounds);
}

// engine: one looping sound, played faster and louder when the car goes faster
void updateEngineSound(float spd) {
    if (!audioOK || !engOK) return;
    float a = fminf(fabsf(spd) / 15.f, 1.f);
    ma_sound_set_pitch(&sEngine, 0.75f + 1.6f * a);
    ma_sound_set_volume(&sEngine, 0.25f + 0.45f * a);
}

void playShot(ma_sound& s, bool ok, int& last, int gapMs) {
    if (!audioOK || !ok) return;
    int now = glutGet(GLUT_ELAPSED_TIME);
    if (now - last < gapMs) return;
    last = now;
    ma_sound_stop(&s);
    ma_sound_seek_to_pcm_frame(&s, 0);
    ma_sound_start(&s);
}
void playBrakeSound() { static int last = -5000; playShot(sBrake, brakeOK, last, 1500); }
void playCrashSound() { static int last = -5000; playShot(sCrash, crashOK, last, 700); }
void playHornSound()  { static int last = -5000; playShot(sHorn,  hornOK,  last, 400); }

void toggleMusic() {
    musicMuted = !musicMuted;
    if (!audioOK || !musicOK) return;
    if (musicMuted) ma_sound_stop(&sMusic); else ma_sound_start(&sMusic);
}

// ============================================================
//  Headlights: two spotlights (GL_LIGHT1 / GL_LIGHT2) attached to the car
//  Must be called with the camera (view) matrix on the modelview stack.
// ============================================================
void setHeadlights() {
    if (!headlightsOn) { glDisable(GL_LIGHT1); glDisable(GL_LIGHT2); return; }
    glEnable(GL_LIGHT1); glEnable(GL_LIGHT2);

    glPushMatrix();
    glTranslatef(carX, 0.f, carZ);
    glRotatef(carAngle, 0.f, 1.f, 0.f);              // now in the car's local space
    const GLfloat dir[] = { 0.f, -0.12f, 1.f };      // forward, slightly down
    GLfloat posL[] = { -0.5f, 0.7f, 1.3f, 1.f };
    GLfloat posR[] = {  0.5f, 0.7f, 1.3f, 1.f };
    glLightfv(GL_LIGHT1, GL_POSITION, posL);  glLightfv(GL_LIGHT1, GL_SPOT_DIRECTION, dir);
    glLightfv(GL_LIGHT2, GL_POSITION, posR);  glLightfv(GL_LIGHT2, GL_SPOT_DIRECTION, dir);
    glPopMatrix();
}

// ============================================================
//  Pond (reflective, in the middle of the park) + shore
// ============================================================
const float PX0 = -6.f, PX1 = 6.f, PZ0 = -6.f, PZ1 = 6.f;   // pond rectangle on the ground
const float SHORE_W = 1.2f;

void drawPondQuad(float y) {
    glBegin(GL_QUADS);
    glNormal3f(0.f, 1.f, 0.f);
    glVertex3f(PX0, y, PZ0); glVertex3f(PX0, y, PZ1);
    glVertex3f(PX1, y, PZ1); glVertex3f(PX1, y, PZ0);
    glEnd();
}

void flatQuad(float x0, float z0, float x1, float z1, float y) {
    glVertex3f(x0, y, z0); glVertex3f(x0, y, z1);
    glVertex3f(x1, y, z1); glVertex3f(x1, y, z0);
}

void drawRock(float x, float z, int k) {
    float a = 0.45f + 0.15f * sinf(k * 1.7f), b = 0.30f + 0.10f * sinf(k * 2.9f);
    glPushMatrix();
    glTranslatef(x, 0.12f, z);
    glRotatef(k * 47.f, 0.f, 1.f, 0.f);
    glScalef(a, b, a * 0.8f);
    glutSolidSphere(1.0, 8, 6);
    glPopMatrix();
}

void drawShoreSand() {                                              // flat part (ground pass)
    const float w = SHORE_W, y = 0.02f;
    setColor(0.85f, 0.78f, 0.55f);
    glNormal3f(0.f, 1.f, 0.f);
    glBegin(GL_QUADS);
    flatQuad(PX0 - w, PZ0 - w, PX1 + w, PZ0,     y);
    flatQuad(PX0 - w, PZ1,     PX1 + w, PZ1 + w, y);
    flatQuad(PX0 - w, PZ0,     PX0,     PZ1,     y);
    flatQuad(PX1,     PZ0,     PX1 + w, PZ1,     y);
    glEnd();
}

void drawShoreRocks() {                                             // rocks (object pass)
    const float w = SHORE_W;
    setColor(0.45f, 0.45f, 0.5f);
    int k = 0;
    for (float x = PX0 - w; x <= PX1 + w; x += 2.2f) {
        drawRock(x, PZ0 - w * 0.5f, k++); drawRock(x, PZ1 + w * 0.5f, k++);
    }
    for (float z = PZ0; z <= PZ1; z += 2.2f) {
        drawRock(PX0 - w * 0.5f, z, k++); drawRock(PX1 + w * 0.5f, z, k++);
    }
}

// ============================================================
//  Small helpers
// ============================================================
inline void boxAt(float x, float y, float z, float sx, float sy, float sz) {
    glPushMatrix(); glTranslatef(x, y, z); drawBox(sx, sy, sz); glPopMatrix();
}

// vertical cylinder (GLU cylinder runs along +Z, so we turn it to +Y)
void drawPole(float r, float h) {
    static GLUquadric* q = gluNewQuadric();
    glPushMatrix();
    glRotatef(-90.f, 1.f, 0.f, 0.f);
    gluCylinder(q, r, r, h, 12, 1);
    glPopMatrix();
}
void drawCone(float r, float h) {
    glPushMatrix();
    glRotatef(-90.f, 1.f, 0.f, 0.f);
    glutSolidCone(r, h, 10, 1);
    glPopMatrix();
}

unsigned hash3(unsigned a, unsigned b, unsigned c) {
    unsigned h = a * 73856093u ^ b * 19349663u ^ c * 83492791u;
    h ^= h >> 13; h *= 1274126177u; h ^= h >> 16;
    return h;
}

// ============================================================
//  Buildings
// ============================================================
// faces: 0 = +z, 1 = -z, 2 = +x, 3 = -x
const float FNX[4] = { 0.f, 0.f, 1.f, -1.f };
const float FNZ[4] = { 1.f, -1.f, 0.f, 0.f };
const float FANG[4] = { 0.f, 180.f, 90.f, -90.f };

// windows of one building. pass 0: dark glass (lit by the sun); pass 1: lit windows (emissive, night only)
void drawWindows(const Building& b, int pass) {
    if (pass == 1 && nightAmt < 0.02f) return;
    if (pass == 0) {
        float k = 0.55f + 0.45f * dayFactor;
        glColor3f(0.30f * k, 0.46f * k, 0.62f * k);
    } else {
        glDisable(GL_LIGHTING);
    }
    glBegin(GL_QUADS);
    for (int f = 0; f < 4; f++) {
        float nx = FNX[f], nz = FNZ[f];
        float tx = nz, tz = -nx;                                    // direction along the face
        float faceW = (f < 2) ? b.w : b.d;
        float faceD = (f < 2) ? b.d : b.w;
        float fcx = b.x + nx * faceD * 0.5f, fcz = b.z + nz * faceD * 0.5f;
        int cols = (int)((faceW - 1.2f) / 2.4f); if (cols < 1) cols = 1;
        glNormal3f(nx, 0.f, nz);
        for (int i = 0; i < cols; i++) {
            float u = (i - (cols - 1) * 0.5f) * 2.4f;
            for (int j = 0; 2.8f + j * 3.f + 1.6f < b.h - 0.6f; j++) {
                float y0 = 2.8f + j * 3.f;
                unsigned h = hash3(b.id * 8 + f, i, j) % 100;
                bool lit = (float)h < 62.f * nightAmt;
                if (pass == 1) {
                    if (!lit) continue;
                    glColor3f(1.f, 0.82f + 0.1f * (h % 3), 0.45f);
                }
                float off = (pass == 0) ? 0.03f : 0.05f;
                float cx = fcx + tx * u + nx * off, cz = fcz + tz * u + nz * off;
                glVertex3f(cx - tx * 0.6f, y0,        cz - tz * 0.6f);
                glVertex3f(cx + tx * 0.6f, y0,        cz + tz * 0.6f);
                glVertex3f(cx + tx * 0.6f, y0 + 1.6f, cz + tz * 0.6f);
                glVertex3f(cx - tx * 0.6f, y0 + 1.6f, cz - tz * 0.6f);
            }
        }
    }
    glEnd();
    if (pass == 1) glEnable(GL_LIGHTING);
}

void drawRoofThing(const Building& b, float ry) {
    int v = b.id % 4;
    glPushMatrix();
    glTranslatef(b.x, ry, b.z);
    if (v == 0) {                                                   // two AC units
        setColor(0.65f, 0.67f, 0.7f);
        boxAt(-1.2f, 0.4f, 0.8f, 1.4f, 0.8f, 1.0f);
        boxAt( 1.2f, 0.4f, -0.8f, 1.4f, 0.8f, 1.0f);
        setColor(0.3f, 0.3f, 0.35f);
        boxAt(-1.2f, 0.85f, 0.8f, 0.8f, 0.1f, 0.6f);
    } else if (v == 1) {                                            // water tank on legs
        setColor(0.4f, 0.3f, 0.2f);
        for (int sx = -1; sx <= 1; sx += 2) for (int sz = -1; sz <= 1; sz += 2)
            boxAt(0.6f * sx, 0.6f, 0.6f * sz, 0.12f, 1.2f, 0.12f);
        glTranslatef(0.f, 1.2f, 0.f);
        setColor(0.55f, 0.5f, 0.45f);
        drawPole(0.95f, 1.4f);
        glTranslatef(0.f, 1.4f, 0.f);
        drawCone(1.0f, 0.5f);
    } else if (v == 2) {                                            // antenna with a blinking light
        setColor(0.5f, 0.5f, 0.55f);
        boxAt(0.f, 2.f, 0.f, 0.15f, 4.f, 0.15f);
        boxAt(0.f, 3.2f, 0.f, 1.2f, 0.08f, 0.08f);
        bool on = nightAmt > 0.3f && fmodf(animTime * 1.5f, 1.f) < 0.5f;
        if (!shadowPass) {
            glDisable(GL_LIGHTING);
            glColor3f(on ? 1.f : 0.35f, 0.05f, 0.05f);
            glTranslatef(0.f, 4.1f, 0.f);
            glutSolidSphere(0.18, 8, 6);
            glEnable(GL_LIGHTING);
        }
    } else {                                                        // small wind turbine
        setColor(0.9f, 0.9f, 0.92f);
        boxAt(0.f, 1.5f, 0.f, 0.18f, 3.f, 0.18f);
        glTranslatef(0.f, 3.f, 0.15f);
        boxAt(0.f, 0.f, 0.f, 0.25f, 0.25f, 0.4f);
        glTranslatef(0.f, 0.f, 0.25f);
        glRotatef(bladeAngle * 2.f, 0.f, 0.f, 1.f);
        setColor(1.f, 1.f, 1.f);
        for (int k = 0; k < 3; k++) {
            glPushMatrix(); glRotatef(k * 120.f, 0.f, 0.f, 1.f);
            boxAt(0.f, 1.1f, 0.f, 0.18f, 2.2f, 0.04f);
            glPopMatrix();
        }
    }
    glPopMatrix();
}

void drawBuilding(const Building& b, bool detail) {
    const float hw = b.w * 0.5f, hd = b.d * 0.5f;
    // body
    setColor(b.r, b.g, b.b);
    boxAt(b.x, b.h * 0.5f, b.z, b.w, b.h, b.d);
    if (!detail) {
        if (b.h > 15.f) boxAt(b.x, b.h + 1.25f, b.z, b.w - 1.6f, 2.5f, b.d - 1.6f);
        return;
    }
    // plinth and cornice
    setColor(b.r * 0.55f, b.g * 0.55f, b.b * 0.55f);
    boxAt(b.x, 0.3f, b.z, b.w + 0.2f, 0.6f, b.d + 0.2f);
    setColor(fminf(b.r * 1.25f, 1.f), fminf(b.g * 1.25f, 1.f), fminf(b.b * 1.25f, 1.f));
    boxAt(b.x, b.h - 0.17f, b.z, b.w + 0.3f, 0.35f, b.d + 0.3f);
    float roofY = b.h;
    if (b.h > 15.f) {                                              // setback top floor
        setColor(b.r * 0.85f, b.g * 0.85f, b.b * 0.9f);
        boxAt(b.x, b.h + 1.25f, b.z, b.w - 1.6f, 2.5f, b.d - 1.6f);
        setColor(fminf(b.r * 1.25f, 1.f), fminf(b.g * 1.25f, 1.f), fminf(b.b * 1.25f, 1.f));
        boxAt(b.x, b.h + 2.6f, b.z, b.w - 1.4f, 0.2f, b.d - 1.4f);
        roofY = b.h + 2.7f;
    }
    drawRoofThing(b, roofY);

    // door + awning on the face towards the street
    {
        int f = b.doorFace;
        float faceD = (f < 2) ? b.d : b.w;
        glPushMatrix();
        glTranslatef(b.x + FNX[f] * faceD * 0.5f, 0.f, b.z + FNZ[f] * faceD * 0.5f);
        glRotatef(FANG[f], 0.f, 1.f, 0.f);                          // local +z = outwards
        setColor(0.30f, 0.20f, 0.12f);
        boxAt(0.f, 1.1f, 0.06f, 1.5f, 2.2f, 0.12f);
        setColor(0.9f, 0.85f, 0.4f);
        boxAt(0.5f, 1.0f, 0.14f, 0.1f, 0.1f, 0.08f);                // handle
        const float aw[4][3] = { { 0.8f, 0.2f, 0.2f }, { 0.2f, 0.5f, 0.8f }, { 0.2f, 0.65f, 0.3f }, { 0.9f, 0.7f, 0.2f } };
        setColor(aw[b.id % 4][0], aw[b.id % 4][1], aw[b.id % 4][2]);
        boxAt(0.f, 2.55f, 0.55f, 2.2f, 0.12f, 1.1f);
        glPopMatrix();
    }
    (void)hw; (void)hd;
    drawWindows(b, 0);
    drawWindows(b, 1);
}

// ============================================================
//  Trees, lamps, benches, monuments, fountain
// ============================================================
void drawTree(const Tree& t, bool sway) {
    glPushMatrix();
    glTranslatef(t.x, 0.f, t.z);
    glScalef(t.s, t.s, t.s);
    setColor(0.35f, 0.22f, 0.12f);
    boxAt(0.f, 0.6f, 0.f, 0.25f, 1.2f, 0.25f);
    glTranslatef(0.f, 1.0f, 0.f);
    if (sway) glRotatef(sinf(animTime * 1.3f + t.phase) * 2.5f, 0.f, 0.f, 1.f);
    setColor(t.r, t.g, t.b);
    if (t.type == 0) {
        glPushMatrix(); glTranslatef(0.f, 1.0f, 0.f); glutSolidSphere(1.0, 12, 10); glPopMatrix();
        glPushMatrix(); glTranslatef(0.3f, 1.9f, 0.1f); glutSolidSphere(0.75, 10, 8); glPopMatrix();
    } else {
        glPushMatrix(); glTranslatef(0.f, 0.0f, 0.f); drawCone(1.1f, 1.6f); glPopMatrix();
        glPushMatrix(); glTranslatef(0.f, 0.9f, 0.f); drawCone(0.85f, 1.4f); glPopMatrix();
        glPushMatrix(); glTranslatef(0.f, 1.7f, 0.f); drawCone(0.6f, 1.2f); glPopMatrix();
    }
    glPopMatrix();
}

GLuint forestList = 0;
void buildForestList() {
    forestList = glGenLists(1);
    glNewList(forestList, GL_COMPILE);
    for (size_t i = 0; i < forest.size(); i++) drawTree(forest[i], false);
    glEndList();
}

void drawLamp(const Lamp& l, bool detail) {
    setColor(0.22f, 0.22f, 0.25f);
    boxAt(l.x, 2.5f, l.z, 0.14f, 5.f, 0.14f);
    boxAt(l.x + l.dx * 0.65f, 5.f, l.z + l.dz * 0.65f, fabsf(l.dx) * 1.3f + 0.1f, 0.1f, fabsf(l.dz) * 1.3f + 0.1f);
    float hx = l.x + l.dx * 1.25f, hz = l.z + l.dz * 1.25f;
    bool on = nightAmt > 0.4f && detail;
    if (on) { glDisable(GL_LIGHTING); glColor3f(1.f, 0.9f, 0.6f); }
    else setColor(0.7f, 0.7f, 0.65f);
    boxAt(hx, 4.9f, hz, 0.55f, 0.18f, 0.55f);
    if (on) glEnable(GL_LIGHTING);
}

void drawBench(const Bench& b) {
    glPushMatrix();
    glTranslatef(b.x, 0.f, b.z);
    glRotatef(b.ang, 0.f, 1.f, 0.f);
    setColor(0.50f, 0.32f, 0.16f);
    boxAt(0.f, 0.45f, 0.f, 1.6f, 0.1f, 0.5f);                        // seat
    boxAt(0.f, 0.85f, 0.22f, 1.6f, 0.5f, 0.08f);                     // back (away from the pond)
    setColor(0.2f, 0.2f, 0.22f);
    boxAt(-0.7f, 0.22f, 0.f, 0.08f, 0.44f, 0.4f);
    boxAt( 0.7f, 0.22f, 0.f, 0.08f, 0.44f, 0.4f);
    glPopMatrix();
}

void drawMonument(const Plaza& p) {
    setColor(0.6f, 0.6f, 0.62f);
    boxAt(p.x, 0.2f, p.z, 2.6f, 0.4f, 2.6f);
    setColor(0.75f, 0.75f, 0.78f);
    boxAt(p.x, 1.4f, p.z, 1.0f, 2.0f, 1.0f);
    setColor(0.9f, 0.75f, 0.2f);
    glPushMatrix(); glTranslatef(p.x, 2.9f, p.z); glutSolidSphere(0.5, 12, 10); glPopMatrix();
}

void drawFountain(bool detail) {                                    // in the middle of the pond
    setColor(0.55f, 0.55f, 0.58f);
    glPushMatrix(); glTranslatef(0.f, 0.f, 0.f); drawPole(0.9f, 0.6f); glPopMatrix();
    setColor(0.65f, 0.65f, 0.68f);
    glPushMatrix(); glTranslatef(0.f, 0.f, 0.f); drawPole(0.2f, 1.1f); glPopMatrix();
    if (!detail) return;
    glDisable(GL_LIGHTING);
    glColor3f(0.75f, 0.9f, 1.f);
    for (int i = 0; i < 48; i++) {                                   // water drops: parabolic paths
        float ph = fmodf(animTime * 0.8f + i / 48.f, 1.f);
        float ang = i * 2.39996f;
        float reach = 1.2f + 0.5f * (i % 3);
        float r = reach * ph;
        float y = 1.1f + 4.f * 2.2f * ph * (1.f - ph);
        glPushMatrix();
        glTranslatef(cosf(ang) * r, y, sinf(ang) * r);
        glutSolidSphere(0.09, 6, 4);
        glPopMatrix();
    }
    glEnable(GL_LIGHTING);
}

void drawHedge() {
    setColor(0.14f, 0.38f, 0.16f);
    boxAt(0.f, 0.6f,  51.5f, 106.f, 1.2f, 2.f);
    boxAt(0.f, 0.6f, -51.5f, 106.f, 1.2f, 2.f);
    boxAt( 51.5f, 0.6f, 0.f, 2.f, 1.2f, 106.f);
    boxAt(-51.5f, 0.6f, 0.f, 2.f, 1.2f, 106.f);
}

// ============================================================
//  People (walk cycle: legs and arms swing)
// ============================================================
void drawLimb(float x, float pivotY, float len, float w, float angle) {
    glPushMatrix();
    glTranslatef(x, pivotY, 0.f);
    glRotatef(angle, 1.f, 0.f, 0.f);
    glTranslatef(0.f, -len * 0.5f, 0.f);
    drawBox(w, len, w);
    glPopMatrix();
}

void drawPerson(const Person& p) {
    bool scared = p.startle > 0.f;
    float swing = scared ? 0.f : sinf(p.phase) * 35.f;
    float hop = scared ? fabsf(sinf(animTime * 18.f)) * 0.2f : 0.f;
    glPushMatrix();
    glTranslatef(p.x, hop, p.z);
    glRotatef(p.heading, 0.f, 1.f, 0.f);
    setColor(p.pants[0], p.pants[1], p.pants[2]);                     // legs
    drawLimb(-0.09f, 0.48f, 0.48f, 0.14f,  swing);
    drawLimb( 0.09f, 0.48f, 0.48f, 0.14f, -swing);
    setColor(p.shirt[0], p.shirt[1], p.shirt[2]);                     // torso + arms
    boxAt(0.f, 0.68f, 0.f, 0.36f, 0.40f, 0.20f);
    float armA = scared ? 160.f : swing;
    drawLimb(-0.24f, 0.86f, 0.38f, 0.10f, scared ? armA : -armA);
    drawLimb( 0.24f, 0.86f, 0.38f, 0.10f, armA);
    setColor(p.skin[0], p.skin[1], p.skin[2]);                        // head
    glPushMatrix(); glTranslatef(0.f, 0.99f, 0.f); glutSolidSphere(0.11, 10, 8); glPopMatrix();
    setColor(p.hair[0], p.hair[1], p.hair[2]);                        // hair
    glPushMatrix(); glTranslatef(0.f, 1.03f, -0.02f); glScalef(1.f, 0.75f, 1.f); glutSolidSphere(0.118, 10, 8); glPopMatrix();
    glPopMatrix();
}

// ============================================================
//  One pass over every object of the world.
//  Used 3 times: normal drawing, mirrored (pond reflection), flattened (shadows).
// ============================================================
void drawWorld(bool reflected) {
    bool detail = !shadowPass;
    for (size_t i = 0; i < buildings.size(); i++) drawBuilding(buildings[i], detail);
    drawHedge();
    for (size_t i = 0; i < trees.size(); i++) drawTree(trees[i], detail);
    for (size_t i = 0; i < lamps.size(); i++) drawLamp(lamps[i], detail);
    for (size_t i = 0; i < benches.size(); i++) drawBench(benches[i]);
    for (size_t i = 0; i < plazas.size(); i++) drawMonument(plazas[i]);
    drawFountain(detail);
    if (detail) drawShoreRocks();
    for (size_t i = 0; i < people.size(); i++) drawPerson(people[i]);
    drawCar();
    if (detail && !reflected && forestList) glCallList(forestList);
}

// soft light pools under the street lamps (night only, additive)
void drawLampPools() {
    if (nightAmt < 0.4f) return;
    glDisable(GL_LIGHTING);
    glEnable(GL_BLEND); glBlendFunc(GL_SRC_ALPHA, GL_ONE);
    glDepthMask(GL_FALSE);
    float k = (nightAmt - 0.4f) / 0.6f;
    for (size_t i = 0; i < lamps.size(); i++) {
        float hx = lamps[i].x + lamps[i].dx * 1.25f, hz = lamps[i].z + lamps[i].dz * 1.25f;
        glBegin(GL_TRIANGLE_FAN);
        glColor4f(1.f, 0.85f, 0.5f, 0.38f * k);
        glVertex3f(hx, 0.04f, hz);
        glColor4f(1.f, 0.85f, 0.5f, 0.f);
        for (int s = 0; s <= 16; s++) {
            float a = s * 2.f * PI / 16.f;
            glVertex3f(hx + cosf(a) * 4.2f, 0.04f, hz + sinf(a) * 4.2f);
        }
        glEnd();
    }
    glDepthMask(GL_TRUE);
    glDisable(GL_BLEND);
    glEnable(GL_LIGHTING);
}

// ============================================================
//  Streets / ground (static, compiled once in a display list)
// ============================================================
void groundColor(int region, float& r, float& g, float& b) {
    switch (region) {
    case 0:  r = 0.18f; g = 0.18f; b = 0.20f; break;   // asphalt
    case 1:  r = 0.70f; g = 0.70f; b = 0.68f; break;   // sidewalk
    case 2:  r = 0.45f; g = 0.45f; b = 0.48f; break;   // courtyard
    default: r = 0.26f; g = 0.58f; b = 0.27f; break;   // park lawn
    }
}

void markQuad(float x0, float z0, float x1, float z1) {
    glVertex3f(x0, 0.012f, z0); glVertex3f(x0, 0.012f, z1);
    glVertex3f(x1, 0.012f, z1); glVertex3f(x1, 0.012f, z0);
}

bool inIntersectionBand(float t, float margin) {
    for (int j = 0; j < 4; j++) if (fabsf(t - ROAD_C[j]) < ROAD_HALF + margin) return true;
    return false;
}

void buildStreetList() {
    streetList = glGenLists(1);
    glNewList(streetList, GL_COMPILE);
    glNormal3f(0.f, 1.f, 0.f);
    glBegin(GL_QUADS);
    for (int i = 0; i < 49; i++)
        for (int j = 0; j < 49; j++) {
            float x0 = -49.f + i * 2.f, z0 = -49.f + j * 2.f;
            float r, g, b;
            groundColor(regionAt(x0 + 1.f, z0 + 1.f), r, g, b);
            glColor3f(r, g, b);
            glVertex3f(x0, 0.005f, z0);       glVertex3f(x0, 0.005f, z0 + 2.f);
            glVertex3f(x0 + 2.f, 0.005f, z0 + 2.f); glVertex3f(x0 + 2.f, 0.005f, z0);
        }
    // markings
    glColor3f(0.95f, 0.8f, 0.2f);                                   // yellow dashed centre lines
    for (int i = 0; i < 4; i++)
        for (float t = -49.f; t < 49.f; t += 4.f) {
            if (inIntersectionBand(t, 0.5f) || inIntersectionBand(t + 2.f, 0.5f)) continue;
            markQuad(ROAD_C[i] - 0.1f, t, ROAD_C[i] + 0.1f, t + 2.f);      // road along z
            markQuad(t, ROAD_C[i] - 0.1f, t + 2.f, ROAD_C[i] + 0.1f);      // road along x
        }
    glColor3f(0.92f, 0.92f, 0.92f);                                 // white edge lines
    for (int i = 0; i < 4; i++)
        for (int s = 0; s < 3; s++) {
            float a = ROAD_C[s] + ROAD_HALF + 0.3f, b = ROAD_C[s + 1] - ROAD_HALF - 0.3f;
            for (int side = -1; side <= 1; side += 2) {
                float e = ROAD_C[i] + side * (ROAD_HALF - 0.35f);
                markQuad(e - 0.07f, a, e + 0.07f, b);
                markQuad(a, e - 0.07f, b, e + 0.07f);
            }
        }
    for (int i = 0; i < 4; i++)                                     // zebra crossings
        for (int j = 0; j < 4; j++)
            for (int arm = 0; arm < 4; arm++) {
                float ox = (arm == 0) ? 1.f : (arm == 1) ? -1.f : 0.f;
                float oz = (arm == 2) ? 1.f : (arm == 3) ? -1.f : 0.f;
                float cx = ROAD_C[i] + ox * 5.f, cz = ROAD_C[j] + oz * 5.f;
                if (fabsf(cx) > 46.f || fabsf(cz) > 46.f) continue;
                for (int k = -3; k <= 2; k++) {
                    float u = k * 1.15f + 0.1f;
                    if (ox != 0.f) markQuad(cx - 0.9f, cz + u, cx + 0.9f, cz + u + 0.7f);
                    else           markQuad(cx + u, cz - 0.9f, cx + u + 0.7f, cz + 0.9f);
                }
            }
    glEnd();
    glEndList();
}

void drawGroundAll() {
    glCallList(streetList);
    glNormal3f(0.f, 1.f, 0.f);
    setColor(0.22f, 0.50f, 0.22f);                                  // grass outside the city
    glBegin(GL_QUADS);                                              // (small cells, so lighting and fog are right everywhere)
    for (int i = 0; i < 25; i++)
        for (int j = 0; j < 25; j++) {
            if (i >= 6 && i < 18 && j >= 6 && j < 18) continue;     // the city itself
            float x0 = -97.f + i * 8.f, z0 = -97.f + j * 8.f;
            glVertex3f(x0, -0.02f, z0);       glVertex3f(x0, -0.02f, z0 + 8.f);
            glVertex3f(x0 + 8.f, -0.02f, z0 + 8.f); glVertex3f(x0 + 8.f, -0.02f, z0);
        }
    glEnd();
    glBegin(GL_QUADS);                                              // far ground (fully fogged anyway)
    glVertex3f(-400.f, -0.04f, -400.f); glVertex3f(-400.f, -0.04f, 400.f);
    glVertex3f( 400.f, -0.04f,  400.f); glVertex3f( 400.f, -0.04f, -400.f);
    glEnd();
    drawShoreSand();
}

// ============================================================
//  Sky: sun, moon, stars (camera-centred) and drifting clouds
// ============================================================
void drawSky() {
    glDisable(GL_LIGHTING); glDisable(GL_DEPTH_TEST); glDisable(GL_FOG);
    glPushMatrix();
    glTranslatef(camX, camY, camZ);
    // stars
    if (nightAmt > 0.05f) {
        glEnable(GL_BLEND); glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
        glPointSize(2.f);
        glColor4f(1.f, 1.f, 1.f, nightAmt);
        glBegin(GL_POINTS);
        for (int i = 0; i < 160; i++) glVertex3f(starDir[i][0] * 200.f, starDir[i][1] * 200.f, starDir[i][2] * 200.f);
        glEnd();
        glDisable(GL_BLEND);
    }
    float s = sinf(timeAngle), c = cosf(timeAngle);
    float n = sqrtf(c * c + s * s + 0.35f * 0.35f);
    float dx = c / n, dy = s / n, dz = 0.35f / n;
    glPushMatrix();                                                 // sun
    glTranslatef(dx * 180.f, dy * 180.f, dz * 180.f);
    glColor3f(1.f, 0.75f + 0.2f * dayFactor, 0.4f + 0.3f * dayFactor);
    glutSolidSphere(9.0, 16, 12);
    glPopMatrix();
    glPushMatrix();                                                 // moon (opposite side)
    glTranslatef(-dx * 180.f, -dy * 180.f, -dz * 180.f);
    glColor3f(0.9f, 0.92f, 1.f);
    glutSolidSphere(6.0, 16, 12);
    glPopMatrix();
    glPopMatrix();
    glEnable(GL_DEPTH_TEST); glEnable(GL_LIGHTING);
}

void drawClouds() {
    glDisable(GL_LIGHTING);
    float k = 0.35f + 0.65f * dayFactor;
    glColor3f(fminf(lightDiff[0] * k + 0.1f, 1.f), fminf(lightDiff[1] * k + 0.1f, 1.f), fminf(lightDiff[2] * k + 0.1f, 1.f));
    for (size_t i = 0; i < clouds.size(); i++) {
        const Cloud& c = clouds[i];
        float x = fmodf(c.x + animTime * c.speed + 150.f, 300.f);
        if (x < 0.f) x += 300.f;
        x -= 150.f;
        glPushMatrix();
        glTranslatef(x, c.y, c.z);
        glScalef(c.size, c.size * 0.45f, c.size);
        glutSolidSphere(8.0, 10, 8);
        glTranslatef(7.f, -0.5f, 2.f);  glutSolidSphere(6.0, 10, 8);
        glTranslatef(-14.f, 0.f, -3.f); glutSolidSphere(6.5, 10, 8);
        glPopMatrix();
    }
    glEnable(GL_LIGHTING);
}

// ============================================================
//  Collision: the car is a circle, the obstacles are rectangles / circles
// ============================================================
bool insideBuilding(float x, float z, float margin) {
    for (size_t i = 0; i < buildings.size(); i++) {
        const Building& b = buildings[i];
        if (fabsf(x - b.x) < b.w * 0.5f + margin && fabsf(z - b.z) < b.d * 0.5f + margin) return true;
    }
    return false;
}

bool blocked(float x, float z) {
    const float r = 1.5f;                                            // car radius
    if (fabsf(x) > LIMIT || fabsf(z) > LIMIT) return true;           // the edge of the city (hedge)
    // pond (the car may stand on the sand but not enter the water)
    if (x > PX0 - r && x < PX1 + r && z > PZ0 - r && z < PZ1 + r) return true;
    if (insideBuilding(x, z, r)) return true;                        // buildings
    for (size_t i = 0; i < colliders.size(); i++) {                  // trees, lamps, benches, monuments
        float dx = x - colliders[i].x, dz = z - colliders[i].z, rr = 1.2f + colliders[i].rad;
        if (dx * dx + dz * dz < rr * rr) return true;
    }
    for (size_t i = 0; i < people.size(); i++) {                     // people: blocks only if we get closer
        float nd = (x - people[i].x) * (x - people[i].x) + (z - people[i].z) * (z - people[i].z);
        float cd = (carX - people[i].x) * (carX - people[i].x) + (carZ - people[i].z) * (carZ - people[i].z);
        if (nd < 1.7f * 1.7f && nd < cd) return true;
    }
    return false;
}

// ============================================================
//  Minimap (top-left): heading-up map drawn only with our own algorithms
//   - blocks / buildings / pond / people : Sutherland-Hodgman clipping + scanline fill
//   - border                              : Bresenham
// ============================================================
void drawMinimap() {
    const float SIZE = 220.f, MARGIN = 15.f, SCALE = 2.2f;           // 2.2 pixels per world unit
    float xmin = MARGIN, xmax = MARGIN + SIZE, ymax = winH - MARGIN, ymin = ymax - SIZE;
    float cx = (xmin + xmax) / 2, cy = (ymin + ymax) / 2;

    float a = carAngle * PI / 180.f, sn = sinf(a), cs = cosf(a);
    auto toMap = [&](float wx, float wz) -> Pt {                      // world -> map pixels
        float rx = wx - carX, rz = wz - carZ;
        float u = -rx * cs + rz * sn;                                 // to the right of the car
        float v =  rx * sn + rz * cs;                                 // ahead of the car
        return Pt{ cx + u * SCALE, cy + v * SCALE };
    };
    auto rect = [&](float x0, float z0, float x1, float z1) {
        Poly p = { toMap(x0, z0), toMap(x0, z1), toMap(x1, z1), toMap(x1, z0) };
        fillPolygon(clipPolygon(p, xmin, ymin, xmax, ymax));
    };

    // background = asphalt (clipped with the glScissor-free approach: a quad)
    glColor4f(0.16f, 0.16f, 0.19f, 1.f);
    glBegin(GL_QUADS);
    glVertex2f(xmin, ymin); glVertex2f(xmax, ymin); glVertex2f(xmax, ymax); glVertex2f(xmin, ymax);
    glEnd();

    glPointSize(1.f);
    glBegin(GL_POINTS);

    // blocks (sidewalk colour, the park is green)
    for (int ix = 0; ix < 3; ix++)
        for (int iz = 0; iz < 3; iz++) {
            float bx = blockC(ix), bz = blockC(iz);
            if (ix == 1 && iz == 1) glColor3f(0.25f, 0.55f, 0.25f); else glColor3f(0.55f, 0.55f, 0.52f);
            rect(bx - BLOCK_HALF, bz - BLOCK_HALF, bx + BLOCK_HALF, bz + BLOCK_HALF);
        }
    // road centre lines (Cohen-Sutherland + Bresenham)
    glColor3f(0.8f, 0.7f, 0.2f);
    for (int i = 0; i < 4; i++)
        for (int dir = 0; dir < 2; dir++) {
            Pt p = dir ? toMap(-49.f, ROAD_C[i]) : toMap(ROAD_C[i], -49.f);
            Pt q = dir ? toMap( 49.f, ROAD_C[i]) : toMap(ROAD_C[i],  49.f);
            if (clipLineCS(p.x, p.y, q.x, q.y, xmin, ymin, xmax, ymax))
                bresenhamLine((int)lroundf(p.x), (int)lroundf(p.y), (int)lroundf(q.x), (int)lroundf(q.y));
        }
    // pond
    glColor3f(0.2f, 0.45f, 0.9f);
    rect(PX0, PZ0, PX1, PZ1);
    // buildings
    for (size_t i = 0; i < buildings.size(); i++) {
        const Building& b = buildings[i];
        glColor3f(b.r * 0.8f, b.g * 0.8f, b.b * 0.8f);
        rect(b.x - b.w * 0.5f, b.z - b.d * 0.5f, b.x + b.w * 0.5f, b.z + b.d * 0.5f);
    }
    // people (small white dots)
    glColor3f(1.f, 1.f, 1.f);
    for (size_t i = 0; i < people.size(); i++) rect(people[i].x - 0.6f, people[i].z - 0.6f, people[i].x + 0.6f, people[i].z + 0.6f);

    // car marker (always pointing up because the map turns with the car)
    glColor3f(1.f, 0.15f, 0.15f);
    Poly car = { Pt{ cx, cy + 9.f }, Pt{ cx - 6.f, cy - 7.f }, Pt{ cx + 6.f, cy - 7.f } };
    fillPolygon(car);

    // border
    glColor3f(1.f, 1.f, 1.f);
    int x0 = (int)xmin, x1 = (int)xmax, y0 = (int)ymin, y1 = (int)ymax;
    bresenhamLine(x0, y0, x1, y0); bresenhamLine(x1, y0, x1, y1);
    bresenhamLine(x1, y1, x0, y1); bresenhamLine(x0, y1, x0, y0);

    glEnd();
}

// Draws: pond mask -> reflected scene -> ground (outside pond) -> water surface
void drawGroundAndReflection() {
    glEnable(GL_STENCIL_TEST);

    // 1) write the pond shape into the stencil buffer (no colour, no depth)
    glStencilFunc(GL_ALWAYS, 1, 0xFF);
    glStencilOp(GL_KEEP, GL_KEEP, GL_REPLACE);
    glColorMask(GL_FALSE, GL_FALSE, GL_FALSE, GL_FALSE);
    glDepthMask(GL_FALSE);
    drawPondQuad(0.f);
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    glDepthMask(GL_TRUE);

    // 2) draw the scene mirrored in y = 0, only inside the pond
    glStencilFunc(GL_EQUAL, 1, 0xFF);
    glStencilOp(GL_KEEP, GL_KEEP, GL_KEEP);
    glPushMatrix();
    glScalef(1.f, -1.f, 1.f);                         // reflection matrix
    glLightfv(GL_LIGHT0, GL_POSITION, shadowDir);     // reflect the light too
    setHeadlights();                                  // ...and the headlights
    glFrontFace(GL_CW);                               // mirroring flips the winding
    drawWorld(true);
    glFrontFace(GL_CCW);
    glPopMatrix();
    glLightfv(GL_LIGHT0, GL_POSITION, shadowDir);
    setHeadlights();

    // 3) normal ground everywhere except the pond
    glStencilFunc(GL_NOTEQUAL, 1, 0xFF);
    drawGroundAll();

    // 4) semi-transparent water surface over the reflection
    glStencilFunc(GL_EQUAL, 1, 0xFF);
    glDisable(GL_LIGHTING);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glDepthMask(GL_FALSE);
    float wd = 0.25f + 0.75f * dayFactor;             // darker water at night
    glColor4f(0.15f * wd, 0.35f * wd, 0.6f * wd, 0.5f);
    drawPondQuad(0.01f);
    glDepthMask(GL_TRUE);
    glDisable(GL_BLEND);
    glEnable(GL_LIGHTING);

    glDisable(GL_STENCIL_TEST);
    glClear(GL_STENCIL_BUFFER_BIT);                   // free the stencil for the shadows
}

void drawShadows() {
    GLfloat m[16];
    shadowMatrix(m, shadowDir);

    glDisable(GL_LIGHTING);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glDepthMask(GL_FALSE);

    // stencil: each ground pixel is darkened only once (no double-dark overlaps)
    glEnable(GL_STENCIL_TEST);
    glStencilFunc(GL_EQUAL, 0, 0xFF);
    glStencilOp(GL_KEEP, GL_KEEP, GL_INCR);

    glColor4f(0.f, 0.f, 0.f, 0.5f * dayFactor);      // shadows fade at night
    shadowPass = true;
    glPushMatrix();
    glTranslatef(0.f, 0.03f, 0.f);                    // lift slightly to avoid z-fighting
    glMultMatrixf(m);                                 // flatten onto the ground
    drawWorld(false);
    glPopMatrix();
    shadowPass = false;

    glDisable(GL_STENCIL_TEST);
    glDepthMask(GL_TRUE);
    glDisable(GL_BLEND);
    glEnable(GL_LIGHTING);
}

// ============================================================
//  GLUT callbacks
// ============================================================
void display() {
    glClearColor(skyCol[0], skyCol[1], skyCol[2], 1.f);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT);

    float rad = carAngle * PI / 180.f;
    float fx = sinf(rad), fz = cosf(rad);
    float lookX = carX, lookY = 1.f, lookZ = carZ, upX = 0.f, upY = 1.f, upZ = 0.f;

    glMatrixMode(GL_PROJECTION); glLoadIdentity();
    if (camMode == 2) {                                              // top view: orthographic projection
        float asp = (float)winW / winH, hv = 38.f;
        glOrtho(-hv * asp, hv * asp, -hv, hv, 1.0, 300.0);
        camX = carX; camY = 120.f; camZ = carZ;
        lookY = 0.f; upX = fx; upY = 0.f; upZ = fz;                  // screen "up" = driving direction
    } else {                                                         // perspective projection
        gluPerspective(60.0, (double)winW / winH, 0.3, 320.0);
        if (camMode == 0) {
            float d = 8.f;                                           // pull the camera in if it would end up inside a building
            while (d > 2.f && insideBuilding(carX - fx * d, carZ - fz * d, 0.6f)) d -= 0.5f;
            camX = carX - fx * d; camY = 2.f + d * 0.25f; camZ = carZ - fz * d;
        } else {
            camX = carX + fx * 1.6f; camY = 1.0f; camZ = carZ + fz * 1.6f;
            lookX = carX + fx * 12.f; lookY = 0.9f; lookZ = carZ + fz * 12.f;
        }
    }
    glMatrixMode(GL_MODELVIEW); glLoadIdentity();
    gluLookAt(camX, camY, camZ, lookX, lookY, lookZ, upX, upY, upZ);

    if (camMode != 2) drawSky();

    if (camMode != 2) {                                              // fog hides the end of the world
        glEnable(GL_FOG);
        glFogfv(GL_FOG_COLOR, skyCol);
    } else glDisable(GL_FOG);

    glLightfv(GL_LIGHT0, GL_AMBIENT, lightAmb);
    glLightfv(GL_LIGHT0, GL_DIFFUSE, lightDiff);
    glLightfv(GL_LIGHT0, GL_POSITION, shadowDir);                    // directional "sun"
    setHeadlights();

    drawGroundAndReflection();
    drawShadows();
    drawWorld(false);
    drawLampPools();
    if (camMode != 2) drawClouds();

    glDisable(GL_FOG);
    drawHUD();

    glutSwapBuffers();                                               // double buffering
}

void reshape(int w, int h) {
    winW = w; winH = h > 0 ? h : 1;
    glViewport(0, 0, winW, winH);
}

void respawn() { carX = -30.f; carZ = -45.f; carAngle = 90.f; speed = 0.f; }

void update(int) {
    int now = glutGet(GLUT_ELAPSED_TIME);
    float dt = (now - lastTime) / 1000.f; lastTime = now;
    if (dt > 0.05f) dt = 0.05f;
    animTime += dt;

    if (keys['w']) speed += 8.f * dt;
    if (keys['s']) speed -= 8.f * dt;
    speed *= (1.f - 1.2f * dt);                        // friction
    speed = fmaxf(-6.f, fminf(15.f, speed));

    float steer = (keys['a'] ? 1.f : 0.f) - (keys['d'] ? 1.f : 0.f);
    carAngle += steer * 90.f * dt * fminf(fabsf(speed) / 5.f, 1.f) * (speed >= 0 ? 1.f : -1.f);

    float rad = carAngle * PI / 180.f;
    float dx = sinf(rad) * speed * dt, dz = cosf(rad) * speed * dt;
    float impact = fabsf(speed);                       // speed before the crash
    bool hit = false;
    if (!blocked(carX + dx, carZ)) carX += dx; else hit = true;      // move on X, then on Z,
    if (!blocked(carX, carZ + dz)) carZ += dz; else hit = true;      // so the car slides along walls
    if (hit) {
        if (impact > 4.f) playCrashSound();                          // hard hits only
        speed *= fmaxf(0.f, 1.f - 10.f * dt);                        // crash: lose speed fast
    }
    updateEngineSound(speed);
    wheelRot -= (speed * dt / 0.35f) * 180.f / PI;     // rolling without slipping

    if (!paused)  timeAngle += 0.10f * dt;             // full day ~ 63 seconds
    if (keys['t']) timeAngle += 1.0f * dt;             // hold T = fast forward
    bladeAngle = fmodf(bladeAngle + 120.f * dt, 360.f);
    updatePeople(dt);
    updateSun();
    headlightsOn = (dayFactor < 0.5f) != headlightsFlip;   // automatic at night, H toggles

    glutPostRedisplay();
    glutTimerFunc(16, update, 0);
}

void keyDown(unsigned char k, int, int) {
    if (k == 27) exit(0);
    char c = (char)tolower(k);
    if (c == 'p') paused = !paused;
    if (c == 'h') headlightsFlip = !headlightsFlip;
    if (c == 'm') toggleMusic();
    if (c == 'c') camMode = (camMode + 1) % 3;
    if (c == 'i') showHelp = !showHelp;
    if (c == 'r') respawn();
    if (k == ' ') { playHornSound(); startlePeople(); }
    if (c == 's' && speed > 5.f) playBrakeSound();     // braking at speed
    keys[(unsigned char)c] = true;
}
void keyUp(unsigned char k, int, int) { keys[(unsigned char)tolower(k)] = false; }

// arrow keys act like W/A/S/D
void specialKey(int k, bool down) {
    if (k == GLUT_KEY_UP)    keys['w'] = down;
    if (k == GLUT_KEY_DOWN)  { if (down && speed > 5.f) playBrakeSound(); keys['s'] = down; }
    if (k == GLUT_KEY_LEFT)  keys['a'] = down;
    if (k == GLUT_KEY_RIGHT) keys['d'] = down;
}
void specialDown(int k, int, int) { specialKey(k, true); }
void specialUp(int k, int, int)   { specialKey(k, false); }

void initGL() {
    glEnable(GL_DEPTH_TEST);
    glEnable(GL_NORMALIZE);
    glShadeModel(GL_SMOOTH);                           // Gouraud shading

    glEnable(GL_LIGHTING);
    glLightModeli(GL_LIGHT_MODEL_TWO_SIDE, GL_TRUE);
    GLfloat globalAmb[] = { 0.04f, 0.04f, 0.04f, 1.f };
    glLightModelfv(GL_LIGHT_MODEL_AMBIENT, globalAmb);
    glEnable(GL_LIGHT0);

    // headlights = spotlights
    GLfloat beam[]  = { 1.0f, 0.95f, 0.75f, 1.f };
    GLfloat none[]  = { 0.f, 0.f, 0.f, 1.f };
    for (int L = GL_LIGHT1; L <= GL_LIGHT2; L++) {
        glLightfv(L, GL_DIFFUSE, beam);
        glLightfv(L, GL_AMBIENT, none);
        glLightf(L, GL_SPOT_CUTOFF, 30.f);            // cone half-angle (degrees)
        glLightf(L, GL_SPOT_EXPONENT, 12.f);          // focus: higher = tighter centre
        glLightf(L, GL_CONSTANT_ATTENUATION, 1.0f);   // light fades with distance
        glLightf(L, GL_LINEAR_ATTENUATION, 0.03f);
        glLightf(L, GL_QUADRATIC_ATTENUATION, 0.004f);
    }

    glEnable(GL_COLOR_MATERIAL);
    glColorMaterial(GL_FRONT_AND_BACK, GL_AMBIENT_AND_DIFFUSE);

    glFogi(GL_FOG_MODE, GL_LINEAR);                    // fog
    glFogf(GL_FOG_START, 70.f);
    glFogf(GL_FOG_END, 190.f);
}

int main(int argc, char** argv) {
    glutInit(&argc, argv);
    glutInitDisplayMode(GLUT_DOUBLE | GLUT_RGB | GLUT_DEPTH | GLUT_STENCIL);
    glutInitWindowSize(winW, winH);
    glutCreateWindow("Computer Graphics Project - City");
    glutIgnoreKeyRepeat(1);
    initSound();

    initGL();
    buildCity();
    buildStreetList();
    buildForestList();
    glutDisplayFunc(display);
    glutReshapeFunc(reshape);
    glutKeyboardFunc(keyDown);
    glutKeyboardUpFunc(keyUp);
    glutSpecialFunc(specialDown);
    glutSpecialUpFunc(specialUp);

    updateSun();
    lastTime = glutGet(GLUT_ELAPSED_TIME);
    glutTimerFunc(16, update, 0);
    glutMainLoop();
    return 0;
}
