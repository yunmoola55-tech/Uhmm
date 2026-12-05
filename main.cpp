// =================================================================================================
//  CHILL VOID  -  first-person hangout sandbox.  raylib 5.x  /  C++17
//
//  You are Peter. You see his arms. You're in a neon bedroom with your girlfriend and a bag of stuff:
//      1  CART     real draining oil. THICK + SLOW-moving oil = good cart. THIN + FAST oil = boof (weak, drains quick).
//                  press M to inspect it.  press 1 again to switch between your 3 carts
//      2  WHISKEY  runs out
//      3  NIC VAPE instant head-rush
//      4  JOINT    needs the lighter, burns down by itself, smokes even when you're not pulling
//      5  LIGHTER  runs out (slowly)
//  The cart / vape LED flashes from the bottom when you inhale. T = smoke-ring trick.
//  E near her = pass things around.   E at the dresser = restock.
//
//  WASD move | Shift sprint | Mouse look | 1-5 equip | Q holster | Hold LMB inhale/sip, release to finish
//  M inspect cart | T smoke rings | E interact | R sober up | F1 help | ESC pause
// =================================================================================================
#include "raylib.h"
#include "raymath.h"
#include "rlgl.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <string>
#include <vector>

// =================================================================================================
//  SHADERS  (GLSL 330)
// =================================================================================================
static const char* kLitVS = R"GLSL(#version 330
in vec3 vertexPosition;
in vec2 vertexTexCoord;
in vec3 vertexNormal;
in vec4 vertexColor;
uniform mat4 mvp;
uniform mat4 matModel;
uniform mat4 matNormal;
out vec3 fragPosition;
out vec2 fragTexCoord;
out vec4 fragColor;
out vec3 fragNormal;
void main()
{
    fragPosition = vec3(matModel*vec4(vertexPosition, 1.0));
    fragTexCoord = vertexTexCoord;
    fragColor    = vertexColor;
    fragNormal   = normalize(vec3(matNormal*vec4(vertexNormal, 1.0)));
    gl_Position  = mvp*vec4(vertexPosition, 1.0);
}
)GLSL";

// directional + hemisphere ambient + 4 coloured point lights (the neon) + emissive texture + optional glow
static const char* kLitFS = R"GLSL(#version 330
in vec3 fragPosition;
in vec2 fragTexCoord;
in vec4 fragColor;
in vec3 fragNormal;
uniform sampler2D texture0;
uniform sampler2D texEmission;
uniform vec4  colDiffuse;
uniform vec3  viewPos;
uniform vec3  lightDir;
uniform vec3  sunCol;
uniform vec3  ambLow;
uniform vec3  ambHigh;
uniform vec3  plPos[4];
uniform vec3  plCol[4];
uniform float alphaCut;
uniform float emitOn;
uniform float emitStrength;
uniform vec3  glow;
out vec4 finalColor;
void main()
{
    vec4 tex = texture(texture0, fragTexCoord)*colDiffuse*fragColor;
    if (alphaCut > 0.5) { if (tex.a < 0.5) discard; tex.a = 1.0; }

    vec3 n = normalize(fragNormal);
    if (!gl_FrontFacing) n = -n;
    vec3 V = normalize(viewPos - fragPosition);
    vec3 L = normalize(-lightDir);
    vec3 H = normalize(L + V);

    vec3 diff = mix(ambLow, ambHigh, n.y*0.5 + 0.5) + sunCol*max(dot(n, L), 0.0);
    vec3 spec = vec3(pow(max(dot(n, H), 0.0), 40.0)*0.20);
    for (int i = 0; i < 4; i++)
    {
        vec3  d    = plPos[i] - fragPosition;
        float dist = length(d);
        vec3  Ld   = d/max(dist, 1e-4);
        float att  = 1.0/(1.0 + dist*dist*0.9);
        diff += plCol[i]*max(dot(n, Ld), 0.0)*att;
        spec += plCol[i]*pow(max(dot(n, normalize(Ld + V)), 0.0), 32.0)*0.15*att;
    }
    float rim = pow(1.0 - max(dot(n, V), 0.0), 3.0)*0.10;
    vec3 lit = tex.rgb*diff + spec + vec3(0.45, 0.6, 1.0)*rim;
    if (emitOn > 0.5) lit += texture(texEmission, fragTexCoord).rgb*emitStrength;
    lit += glow;
    finalColor = vec4(lit, tex.a);
}
)GLSL";

// ---- pass A: feedback.  mixes in the previous frame => motion trails ---------------------------
static const char* kTrailFS = R"GLSL(#version 330
in vec2 fragTexCoord;
in vec4 fragColor;
uniform sampler2D texture0;   // this frame's scene
uniform sampler2D texture1;   // last frame's accumulated image
uniform float trail;          // 0 = off, ~0.6 = long smeary trails
uniform float zoom;           // tiny outward drift of the echo
out vec4 finalColor;
void main()
{
    vec3 cur  = texture(texture0, fragTexCoord).rgb;
    vec2 puv  = 0.5 + (fragTexCoord - 0.5)*(1.0 - zoom);
    vec3 prev = texture(texture1, puv).rgb;
    finalColor = vec4(mix(cur, prev, trail), 1.0);
}
)GLSL";

// ---- pass B: the "feels" -----------------------------------------------------------------------
//   weed  : breathing zoom, liquid wobble, soft blur + glow, saturated warm-green, red-eye edges
//   booze : sideways sway, double vision, amber wash, heavy eyelids, darkened edges
//   nic   : crisp contrast, cool tint, tremor + white glare + tunnel vision on the head-rush,
//           faint heartbeat pulse while it lasts
static const char* kPostFS = R"GLSL(#version 330
in vec2 fragTexCoord;
in vec4 fragColor;
uniform sampler2D texture0;
uniform vec4  colDiffuse;
uniform float time;
uniform float weed;
uniform float booze;
uniform float nic;
uniform float rush;
uniform float haze;       // hotbox smoke hanging in the room
uniform float ledFlash;   // cart / vape LED flashing from the bottom
out vec4 finalColor;

vec3 saturateColor(vec3 c, float s)
{
    float l = dot(c, vec3(0.299, 0.587, 0.114));
    return mix(vec3(l), c, s);
}

void main()
{
    vec2  uv = fragTexCoord;
    vec2  c  = uv - 0.5;
    float r  = length(c);

    // ---------- warp ----------
    vec2 d = uv;
    d = 0.5 + (d - 0.5)*(1.0 - weed*0.030*sin(time*0.7));
    d += weed*0.009*vec2(sin(uv.y*9.0 + time*0.8), cos(uv.x*8.0 + time*0.6));
    d.x += booze*0.020*sin(uv.y*5.0 + time*1.4)*(1.3 - uv.y);
    d.y += booze*0.007*sin(uv.x*4.0 + time*1.1);
    d += rush*0.0030*vec2(sin(time*95.0 + uv.y*60.0), cos(time*87.0 + uv.x*60.0));

    // ---------- sample: chromatic aberration + soft blur ----------
    float blur = weed*0.0030 + booze*0.0045;
    float ca   = weed*0.0020 + booze*0.0020 + rush*0.0060;
    vec3 col;
    col.r = texture(texture0, d + c*ca).r;
    col.g = texture(texture0, d).g;
    col.b = texture(texture0, d - c*ca).b;
    if (blur > 0.0004)
    {
        vec3 acc = col;
        acc += texture(texture0, d + vec2( blur, 0.0)).rgb;
        acc += texture(texture0, d + vec2(-blur, 0.0)).rgb;
        acc += texture(texture0, d + vec2(0.0,  blur)).rgb;
        acc += texture(texture0, d + vec2(0.0, -blur)).rgb;
        acc += texture(texture0, d + vec2( blur,  blur)*0.7).rgb;
        acc += texture(texture0, d + vec2(-blur,  blur)*0.7).rgb;
        acc += texture(texture0, d + vec2( blur, -blur)*0.7).rgb;
        acc += texture(texture0, d + vec2(-blur, -blur)*0.7).rgb;
        col = acc/9.0;
    }
    col += max(col - 0.6, 0.0)*weed*0.5;                       // soft glow on bright things

    // ---------- booze: double vision ----------
    vec2 off = vec2(0.010 + 0.008*sin(time*0.7), 0.003*sin(time*1.3))*booze*(0.6 + r*2.0);
    col = mix(col, texture(texture0, d + off).rgb, 0.5*booze);

    // ---------- colour grading ----------
    col = saturateColor(col, 1.0 + weed*0.55 + nic*0.10 - booze*0.15);
    col *= mix(vec3(1.0), vec3(1.03, 1.07, 0.88), weed);                                    // warm-green haze
    col  = mix(col, col*vec3(1.14, 0.95, 0.76) + vec3(0.025, 0.012, 0.0), booze*0.85);      // amber
    col  = mix(col, (col - 0.5)*1.18 + 0.5, nic*0.6);                                       // crisp
    col *= mix(vec3(1.0), vec3(0.95, 1.00, 1.07), nic*0.7);                                 // cool
    col += rush*rush*0.22*vec3(0.9, 0.95, 1.0)*(1.0 - smoothstep(0.0, 0.9, r));             // head-rush glare

    // ---------- vignettes / lids ----------
    float vig = smoothstep(0.30, 0.95, r);
    col = mix(col, col*vec3(0.55, 0.28, 0.28), vig*weed*0.6);                               // red-eye edges
    float breath = 0.5 + 0.5*sin(time*0.9);
    col *= 1.0 - vig*booze*(0.45 + 0.25*breath);                                            // woozy dark edges
    float lid = booze*(0.10 + 0.05*sin(time*0.55) + 0.03*sin(time*1.7));                    // heavy eyelids
    col *= 1.0 - smoothstep(0.5 - lid - 0.10, 0.5 - lid, abs(c.y));
    float beat = pow(max(sin(time*9.0), 0.0), 6.0);                                         // heartbeat
    float tun  = rush*0.55 + nic*0.16*beat;                                                 // tunnel vision
    col *= 1.0 - tun*smoothstep(0.22, 0.85, r);

    // hotbox haze: lifts the blacks, flattens contrast, adds a grey-blue veil
    float lum = dot(col, vec3(0.299, 0.587, 0.114));
    col = mix(col, vec3(lum*0.55 + 0.34)*vec3(0.88, 0.90, 0.95), haze*0.60);
    // LED flash from the bottom of the screen
    col += ledFlash*vec3(1.0, 0.58, 0.18)*exp(-uv.y*6.0)*exp(-abs(c.x)*3.2)*0.95;

    finalColor = vec4(clamp(col, 0.0, 1.0), 1.0);
}
)GLSL";

// =================================================================================================
//  DATA
// =================================================================================================
enum Slot { SLOT_CART = 0, SLOT_WHISKEY, SLOT_NIC, SLOT_JOINT, SLOT_LIGHTER, SLOT_COUNT };
enum Sub  { SUB_WEED = 0, SUB_BOOZE, SUB_NIC, SUB_COUNT };

// One "feel".  `target` jumps up when you use something and drains on its own;
// `level` chases `target` with time-constant `tau` => that is the onset speed.
struct Substance { float target, level, tau, decay; };

struct Prop {
    Model   model{};
    bool    ok     = false;
    Vector3 center{0, 0, 0};
    Vector3 size{1, 1, 1};
    float   minY   = 0.0f;
    float   maxDim = 1.0f;
};

struct Item {
    const char* name = "";
    const char* file = "";
    const char* feel = "";
    Color  accent{255, 255, 255, 255};
    float  heldLen = 0.15f;       // longest side while in your hand (metres)
    int    sub = -1;              // which feel it feeds (-1 = none)
    float  raiseTime = 0.4f;      // seconds to bring it to your lips
    float  maxHold = 2.0f;        // longest single inhale / sip
    float  dose = 0.3f;           // how much of the feel one go adds
    float  exhale = 0.0f;         // seconds of exhale cloud
    float  puffSize = 0.0f;       // 0 = no cloud
    Color  puffTint{255, 255, 255, 255};
    bool   procedural = false;    // built in code (cart, lighter)
    Prop   prop;
};

struct CartState  { float oil; float q; Color body; const char* tag; bool tasted; };   // q = quality 0 (boof) .. 1 (fire)
struct JointState { float life; bool lit; };

// a blob of smoke living in the WORLD (billboard), so it hangs in the air when you turn away
struct Puff {
    Vector3 pos, vel;
    float   age, life, size0, size1, rot, rotVel, seed, strength, drag;
    int     tex;                  // 0..2 smoke, 3 = ring
    Color   tint;
};

struct Glow { Vector3 pos; float size; Color col; };    // additive light sprite (LED, ember, flame)

// shader handles the helpers need
static Shader g_lit;
static int g_locEmitOn = -1, g_locAlphaCut = -1, g_locGlow = -1;

// =================================================================================================
//  HELPERS
// =================================================================================================
static float Smooth01(float x) { x = Clamp(x, 0.0f, 1.0f); return x * x * (3.0f - 2.0f * x); }
static float Rand01()          { return (float)GetRandomValue(0, 10000) / 10000.0f; }
static float RandRange(float a, float b) { return a + (b - a) * Rand01(); }

static float WrapPi(float a)
{
    a = fmodf(a + PI, 2.0f * PI);
    if (a < 0) a += 2.0f * PI;
    return a - PI;
}

static std::string FindAsset(const char* name)
{
    const std::string app = GetApplicationDirectory();
    const std::string tries[] = {
        std::string("assets/") + name, std::string("../assets/") + name,
        app + "assets/" + name, app + "../assets/" + name, app + "../../assets/" + name,
    };
    for (const std::string& t : tries)
        if (FileExists(t.c_str())) return t;
    return std::string("assets/") + name;
}

static Prop LoadProp(const char* file, Shader lit)
{
    Prop p;
    const std::string path = FindAsset(file);
    p.model = LoadModel(path.c_str());
    if (p.model.meshCount > 0) {
        p.ok = true;
    } else {
        TraceLog(LOG_WARNING, "CHILLVOID: could not load '%s' - using a placeholder box", path.c_str());
        p.model = LoadModelFromMesh(GenMeshCube(1.0f, 1.0f, 1.0f));
    }
    for (int i = 0; i < p.model.materialCount; i++) p.model.materials[i].shader = lit;

    const BoundingBox bb = GetModelBoundingBox(p.model);
    p.center = Vector3{ (bb.min.x + bb.max.x) * 0.5f, (bb.min.y + bb.max.y) * 0.5f, (bb.min.z + bb.max.z) * 0.5f };
    p.size   = Vector3Subtract(bb.max, bb.min);
    p.minY   = bb.min.y;
    p.maxDim = fmaxf(p.size.x, fmaxf(p.size.y, p.size.z));
    if (p.maxDim <= 0.0f) p.maxDim = 1.0f;
    return p;
}

static void SetGlow(Vector3 g) { SetShaderValue(g_lit, g_locGlow, &g, SHADER_UNIFORM_VEC3); }

// Draw every mesh of a prop. Opaque first, then see-through (glass, windows) with depth-writes off.
// Meshes with an emissive texture (the neon!) switch the emission on in the shader.
static void DrawProp(const Prop& p, Matrix xf, bool cutout = false)
{
    const float one = 1.0f, zero = 0.0f;
    if (cutout) SetShaderValue(g_lit, g_locAlphaCut, &one, SHADER_UNIFORM_FLOAT);
    for (int pass = 0; pass < 2; pass++) {
        if (pass == 1) rlDisableDepthMask();
        for (int i = 0; i < p.model.meshCount; i++) {
            const Material& mat = p.model.materials[p.model.meshMaterial[i]];
            const bool translucent = mat.maps[MATERIAL_MAP_ALBEDO].color.a != 255;
            if (translucent != (pass == 1)) continue;
            const float on = (mat.maps[MATERIAL_MAP_EMISSION].texture.id > 0) ? 1.0f : 0.0f;
            SetShaderValue(g_lit, g_locEmitOn, &on, SHADER_UNIFORM_FLOAT);
            DrawMesh(p.model.meshes[i], mat, xf);
        }
        if (pass == 1) rlEnableDepthMask();
    }
    SetShaderValue(g_lit, g_locEmitOn, &zero, SHADER_UNIFORM_FLOAT);
    if (cutout) SetShaderValue(g_lit, g_locAlphaCut, &zero, SHADER_UNIFORM_FLOAT);
}

// centre it, scale it to `len` metres on its longest side
static Matrix PlaceMatrix(const Prop& p, float len)
{
    const float s = len / p.maxDim;
    return MatrixMultiply(MatrixTranslate(-p.center.x, -p.center.y, -p.center.z), MatrixScale(s, s, s));
}

static Matrix CamToWorld(const Camera3D& cam) { return MatrixInvert(MatrixLookAt(cam.position, cam.target, cam.up)); }

// rotation taking local +Y onto `a`
static Matrix RotToAxis(Vector3 a)
{
    a = Vector3Normalize(a);
    const Vector3 y{0.0f, 1.0f, 0.0f};
    const Vector3 k = Vector3CrossProduct(y, a);
    const float s = Vector3Length(k), c = Vector3DotProduct(y, a);
    if (s < 1e-5f) return (c > 0.0f) ? MatrixIdentity() : MatrixRotateX(PI);
    return MatrixRotate(Vector3Scale(k, 1.0f / s), atan2f(s, c));
}

// item in CAMERA space (x right, y up, -z forward): centre `c`, long axis `axis`, optional extra tilt about the view axis
static Matrix HeldMatrix(Matrix base, Vector3 c, Vector3 axis, float tilt, const Camera3D& cam)
{
    Matrix m = MatrixMultiply(base, RotToAxis(axis));
    if (tilt != 0.0f) m = MatrixMultiply(m, MatrixRotateZ(tilt));
    m = MatrixMultiply(m, MatrixTranslate(c.x, c.y, c.z));
    return MatrixMultiply(m, CamToWorld(cam));
}

static float LookDot(Vector3 eye, Vector3 fwd, Vector3 point)
{
    return Vector3DotProduct(fwd, Vector3Normalize(Vector3Subtract(point, eye)));
}

// ---- procedural smoke sprites: domain-warped fractal noise, soft edges => wispy, billowy clouds ------
static float Hash21(int x, int y, unsigned seed)
{
    unsigned h = (unsigned)x * 374761393u + (unsigned)y * 668265263u + seed * 2246822519u;
    h = (h ^ (h >> 13)) * 1274126177u;
    h ^= h >> 16;
    return (float)(h & 0xFFFFu) / 65535.0f;
}

static float ValueNoise(float x, float y, unsigned seed)
{
    const int xi = (int)floorf(x), yi = (int)floorf(y);
    const float xf = x - (float)xi, yf = y - (float)yi;
    const float u = xf * xf * (3.0f - 2.0f * xf), v = yf * yf * (3.0f - 2.0f * yf);
    return Lerp(Lerp(Hash21(xi, yi, seed), Hash21(xi + 1, yi, seed), u),
                Lerp(Hash21(xi, yi + 1, seed), Hash21(xi + 1, yi + 1, seed), u), v);
}

static float Fbm(float x, float y, unsigned seed)
{
    float sum = 0.0f, amp = 0.5f, freq = 1.0f;
    for (int i = 0; i < 5; i++) { sum += amp * ValueNoise(x * freq, y * freq, seed + (unsigned)i * 17u); freq *= 2.0f; amp *= 0.5f; }
    return sum;
}

static Texture2D MakeSmokeTexture(int n, unsigned seed)
{
    std::vector<Color> px((size_t)n * (size_t)n);
    for (int y = 0; y < n; y++)
        for (int x = 0; x < n; x++) {
            const float fx = (float)x / (float)n * 3.5f, fy = (float)y / (float)n * 3.5f;
            const float qx = Fbm(fx, fy, seed), qy = Fbm(fx + 5.2f, fy + 1.3f, seed + 7u);      // domain warp = swirly
            const float dens = Clamp((Fbm(fx + 1.9f * qx, fy + 1.9f * qy, seed + 3u) - 0.30f) * 2.3f, 0.0f, 1.0f);
            const float nx = ((float)x + 0.5f) / (float)n * 2.0f - 1.0f, ny = ((float)y + 0.5f) / (float)n * 2.0f - 1.0f;
            float edge = Clamp((1.0f - sqrtf(nx * nx + ny * ny)) / 0.70f, 0.0f, 1.0f);          // fade to nothing at the rim
            edge = edge * edge * (3.0f - 2.0f * edge);
            px[(size_t)y * (size_t)n + (size_t)x] = Color{255, 255, 255, (unsigned char)(255.0f * dens * edge)};
        }
    Image img{ px.data(), n, n, 1, PIXELFORMAT_UNCOMPRESSED_R8G8B8A8 };
    Texture2D t = LoadTextureFromImage(img);                   // copies to the GPU; `px` frees itself
    SetTextureFilter(t, TEXTURE_FILTER_BILINEAR);
    return t;
}

// smoke ring: a soft, slightly lumpy donut
static Texture2D MakeRingTexture(int n, unsigned seed)
{
    std::vector<Color> px((size_t)n * (size_t)n);
    for (int y = 0; y < n; y++)
        for (int x = 0; x < n; x++) {
            const float nx = ((float)x + 0.5f) / (float)n * 2.0f - 1.0f, ny = ((float)y + 0.5f) / (float)n * 2.0f - 1.0f;
            const float r = sqrtf(nx * nx + ny * ny);
            const float ring = expf(-powf((r - 0.62f) / 0.13f, 2.0f));
            const float lump = Clamp(Fbm((float)x / (float)n * 5.0f, (float)y / (float)n * 5.0f, seed) * 1.6f - 0.15f, 0.25f, 1.0f);
            const float rim = 1.0f - Smooth01((r - 0.82f) / 0.18f);
            px[(size_t)y * (size_t)n + (size_t)x] = Color{255, 255, 255, (unsigned char)(255.0f * Clamp(ring * lump * rim, 0.0f, 1.0f))};
        }
    Image img{ px.data(), n, n, 1, PIXELFORMAT_UNCOMPRESSED_R8G8B8A8 };
    Texture2D t = LoadTextureFromImage(img);
    SetTextureFilter(t, TEXTURE_FILTER_BILINEAR);
    return t;
}

// soft round light sprite for additive glows
static Texture2D MakeGlowTexture(int n)
{
    std::vector<Color> px((size_t)n * (size_t)n);
    for (int y = 0; y < n; y++)
        for (int x = 0; x < n; x++) {
            const float nx = ((float)x + 0.5f) / (float)n * 2.0f - 1.0f, ny = ((float)y + 0.5f) / (float)n * 2.0f - 1.0f;
            const float r2 = nx * nx + ny * ny;
            px[(size_t)y * (size_t)n + (size_t)x] = Color{255, 255, 255, (unsigned char)(255.0f * Clamp(expf(-r2 * 4.5f) * (1.0f - Smooth01(r2)), 0.0f, 1.0f))};
        }
    Image img{ px.data(), n, n, 1, PIXELFORMAT_UNCOMPRESSED_R8G8B8A8 };
    Texture2D t = LoadTextureFromImage(img);
    SetTextureFilter(t, TEXTURE_FILTER_BILINEAR);
    return t;
}

static void MakeTargets(RenderTexture2D* rt, int count, int w, int h)
{
    for (int i = 0; i < count; i++) {
        rt[i] = LoadRenderTexture(w, h);
        SetTextureFilter(rt[i].texture, TEXTURE_FILTER_BILINEAR);   // smooth warping needs linear sampling
        SetTextureWrap(rt[i].texture, TEXTURE_WRAP_CLAMP);
        BeginTextureMode(rt[i]);
        ClearBackground(Color{5, 6, 9, 255});
        EndTextureMode();
    }
}

static void DrawTextShadow(const char* text, int x, int y, int size, Color c)
{
    DrawText(text, x + 1, y + 1, size, Color{0, 0, 0, 170});
    DrawText(text, x, y, size, c);
}

static void DrawTextCentered(const char* text, int cx, int y, int size, Color c)
{
    DrawTextShadow(text, cx - MeasureText(text, size) / 2, y, size, c);
}

// ---------------------------------------------------------------------------------------------
//  PROCEDURAL PROPS  (units = metres, origin = prop centre, long axis = +Y, mouthpiece / flame end on top)
// ---------------------------------------------------------------------------------------------
struct Gfx {
    Mesh     cyl{};          // unit cylinder: radius 1, height 1, base at y = 0
    Mesh     cube{};         // unit cube centred on the origin
    Material mat{};
};

static void CylPart(Gfx& g, Matrix xf, float r, float h, float y0, Color c)
{
    const Matrix m = MatrixMultiply(MatrixScale(r, h, r), MatrixTranslate(0.0f, y0, 0.0f));
    g.mat.maps[MATERIAL_MAP_ALBEDO].color = c;
    DrawMesh(g.cyl, g.mat, MatrixMultiply(m, xf));
}

static void BoxPart(Gfx& g, Matrix xf, Vector3 size, Vector3 centre, Color c)
{
    const Matrix m = MatrixMultiply(MatrixScale(size.x, size.y, size.z), MatrixTranslate(centre.x, centre.y, centre.z));
    g.mat.maps[MATERIAL_MAP_ALBEDO].color = c;
    DrawMesh(g.cube, g.mat, MatrixMultiply(m, xf));
}

// THE CART: battery, glass tank, REAL oil.  Same yellow oil in every cart.
//   oil   0..1  = how full the tank is
//   slide 0..1  = where the oil column sits inside the tank (0 = bottom).  Thin oil slides fast, thick oil slowly.
static const float kCartLen = 0.13f;
static const Color kOilColor{255, 205, 50, 225};

static void DrawCart(Gfx& g, Matrix xf, Color body, float oil, float slide)
{
    const float y = -0.065f;                                                      // bottom of the pen
    CylPart(g, xf, 0.0050f, 0.066f, y,           body);                           // battery
    CylPart(g, xf, 0.0042f, 0.0016f, y - 0.0004f, Color{40, 40, 44, 255});        // LED window (dark when off)
    CylPart(g, xf, 0.0053f, 0.003f, y + 0.066f,  Color{185, 188, 195, 255});      // ring
    CylPart(g, xf, 0.0034f, 0.006f, y + 0.069f,  Color{150, 152, 160, 255});      // connector
    CylPart(g, xf, 0.0012f, 0.036f, y + 0.069f,  Color{55, 55, 62, 255});         // wick (seen through the oil)
    CylPart(g, xf, 0.0050f, 0.004f, y + 0.105f,  Color{185, 188, 195, 255});      // tank cap
    CylPart(g, xf, 0.0043f, 0.012f, y + 0.109f,  Color{245, 245, 248, 255});      // mouthpiece
    CylPart(g, xf, 0.0034f, 0.009f, y + 0.121f,  Color{245, 245, 248, 255});      // mouthpiece tip
    rlDisableDepthMask();
    if (oil > 0.01f) {
        const float h = 0.034f * Clamp(oil, 0.0f, 1.0f);
        CylPart(g, xf, 0.0041f, h, y + 0.070f + Clamp(slide, 0.0f, 1.0f) * (0.034f - h), kOilColor);
    }
    CylPart(g, xf, 0.0047f, 0.036f, y + 0.069f, Color{190, 225, 235, 70});        // glass tank
    rlEnableDepthMask();
}

static const float kLighterLen = 0.058f;
static void DrawLighter(Gfx& g, Matrix xf, Color body)
{
    BoxPart(g, xf, Vector3{0.026f, 0.040f, 0.012f}, Vector3{0.0f, -0.009f, 0.0f}, body);                  // body
    BoxPart(g, xf, Vector3{0.0275f, 0.004f, 0.0125f}, Vector3{0.0f, 0.012f, 0.0f}, Color{190, 192, 198, 255}); // collar
    BoxPart(g, xf, Vector3{0.024f, 0.013f, 0.010f}, Vector3{0.0f, 0.0205f, 0.0f}, Color{170, 172, 180, 255});  // head
    CylPart(g, xf, 0.0042f, 0.003f, 0.027f, Color{60, 60, 66, 255});                                           // flint wheel
}

// ---------------------------------------------------------------------------------------------
//  PETER'S BODY (first person).  peter_fp.glb = torso + arms; peter_fp_keys.bin = every key pose
//  (vertex positions/normals + where the held item sits).  Each frame we blend
//      REST -> HOLD -> USE -> X   (X = inspect for the cart, "lighting it" for the joint)
// ---------------------------------------------------------------------------------------------
struct FPBody {
    Model model{};
    bool  ok = false;
    int   numKeys = 0;
    std::vector<int>   counts;
    std::vector<float> itemPose;                               // [key*12]: rightCentre(3) rightAxis(3) leftCentre(3) leftAxis(3), camera space
    std::vector<std::vector<std::vector<float>>> pos, nrm;     // [key][mesh][3*count]
};

static int KeyHold(int slot) { return 1 + 3 * slot; }
static int KeyUse(int slot)  { return 2 + 3 * slot; }
static int KeyX(int slot)    { return 3 + 3 * slot; }

static FPBody LoadFPBody(Shader lit)
{
    FPBody b;
    b.model = LoadModel(FindAsset("peter_fp.glb").c_str());
    if (b.model.meshCount <= 0) { TraceLog(LOG_WARNING, "CHILLVOID: peter_fp.glb missing - no arms"); return b; }
    for (int i = 0; i < b.model.materialCount; i++) b.model.materials[i].shader = lit;

    int size = 0;
    unsigned char* d = LoadFileData(FindAsset("peter_fp_keys.bin").c_str(), &size);
    if (!d || size < 8) { TraceLog(LOG_WARNING, "CHILLVOID: peter_fp_keys.bin missing - arms won't animate"); if (d) UnloadFileData(d); return b; }

    int numKeys = 0, numMeshes = 0;
    memcpy(&numKeys, d, 4); memcpy(&numMeshes, d + 4, 4);
    size_t o = 8;
    b.counts.resize((size_t)numMeshes);
    memcpy(b.counts.data(), d + o, 4 * (size_t)numMeshes); o += 4 * (size_t)numMeshes;
    bool good = (numMeshes == b.model.meshCount) && numKeys >= 1 + 3 * SLOT_COUNT;
    for (int m = 0; good && m < numMeshes; m++) good = (b.counts[(size_t)m] == b.model.meshes[m].vertexCount);
    if (!good) { TraceLog(LOG_WARNING, "CHILLVOID: arm data doesn't match the arm model (re-run tools/prep_fp.py)"); UnloadFileData(d); return b; }

    b.numKeys = numKeys;
    b.itemPose.resize((size_t)numKeys * 12);
    b.pos.assign((size_t)numKeys, std::vector<std::vector<float>>((size_t)numMeshes));
    b.nrm.assign((size_t)numKeys, std::vector<std::vector<float>>((size_t)numMeshes));
    for (int k = 0; k < numKeys; k++) {
        memcpy(&b.itemPose[(size_t)k * 12], d + o, 48); o += 48;
        for (int m = 0; m < numMeshes; m++) {
            const size_t n = 3 * (size_t)b.counts[(size_t)m];
            b.pos[(size_t)k][(size_t)m].resize(n); b.nrm[(size_t)k][(size_t)m].resize(n);
            memcpy(b.pos[(size_t)k][(size_t)m].data(), d + o, 4 * n); o += 4 * n;
            memcpy(b.nrm[(size_t)k][(size_t)m].data(), d + o, 4 * n); o += 4 * n;
        }
    }
    UnloadFileData(d);
    b.ok = true;
    return b;
}

// pose = lerp( lerp( lerp(REST, HOLD, eq), USE, use), X, xa )
static void PoseFPBody(FPBody& b, int kH, int kU, int kX, float eq, float use, float xa)
{
    if (!b.ok) return;
    for (int m = 0; m < b.model.meshCount; m++) {
        Mesh& mesh = b.model.meshes[m];
        const size_t n = 3 * (size_t)b.counts[(size_t)m];
        const std::vector<float> &r = b.pos[0][(size_t)m], &h = b.pos[(size_t)kH][(size_t)m], &u = b.pos[(size_t)kU][(size_t)m], &x = b.pos[(size_t)kX][(size_t)m];
        const std::vector<float> &rn = b.nrm[0][(size_t)m], &hn = b.nrm[(size_t)kH][(size_t)m], &un = b.nrm[(size_t)kU][(size_t)m], &xn = b.nrm[(size_t)kX][(size_t)m];
        for (size_t i = 0; i < n; i++) {
            mesh.vertices[i] = Lerp(Lerp(Lerp(r[i], h[i], eq), u[i], use), x[i], xa);
            mesh.normals[i]  = Lerp(Lerp(Lerp(rn[i], hn[i], eq), un[i], use), xn[i], xa);
        }
        UpdateMeshBuffer(mesh, 0, mesh.vertices, (int)(n * sizeof(float)), 0);
        UpdateMeshBuffer(mesh, 2, mesh.normals,  (int)(n * sizeof(float)), 0);
    }
}

// where the item in the RIGHT hand (and the lighter in the LEFT, during "lighting") sit, camera space
struct HeldPose { Vector3 c, a, lc, la; };
static HeldPose BlendHeld(const FPBody& b, int kH, int kU, int kX, float eq, float use, float xa)
{
    HeldPose hp{ Vector3{0.20f, -0.17f, -0.34f}, Vector3{0, 1, 0}, Vector3{0, 0, 0}, Vector3{0, 1, 0} };
    if (!b.ok) return hp;
    auto g = [&](int k, int o) { return Vector3{ b.itemPose[(size_t)k * 12 + (size_t)o], b.itemPose[(size_t)k * 12 + (size_t)o + 1], b.itemPose[(size_t)k * 12 + (size_t)o + 2] }; };
    auto blend = [&](int o) {
        Vector3 v = Vector3Lerp(g(0, o), g(kH, o), eq);
        v = Vector3Lerp(v, g(kU, o), use);
        return Vector3Lerp(v, g(kX, o), xa);
    };
    hp.c  = blend(0);
    hp.a  = Vector3Normalize(blend(3));
    hp.lc = g(kX, 6);
    hp.la = Vector3Normalize(g(kX, 9));
    return hp;
}

// ---------------------------------------------------------------------------------------------
//  smoke emitters
// ---------------------------------------------------------------------------------------------
static void EmitSmoke(std::vector<Puff>& v, Vector3 mouth, Vector3 fwd, Vector3 right, float k, float sizeScale,
                      Color tint, Vector3 inherit, float& haze)
{
    Puff p;
    p.pos = Vector3Add(mouth, Vector3Add(Vector3Scale(right, RandRange(-0.02f, 0.02f)), Vector3{0.0f, RandRange(-0.02f, 0.02f), 0.0f}));
    Vector3 dir = Vector3Add(fwd, Vector3Add(Vector3Scale(right, RandRange(-0.20f, 0.20f)), Vector3{0.0f, RandRange(-0.02f, 0.22f), 0.0f}));
    dir = Vector3Normalize(dir);
    const float spd = RandRange(0.45f, 1.20f) * (0.55f + 0.45f * k);
    p.vel = Vector3Add(Vector3Scale(dir, spd), inherit);
    p.age = 0.0f; p.life = RandRange(3.4f, 5.8f);
    p.size0 = RandRange(0.05f, 0.10f);
    p.size1 = RandRange(0.55f, 1.15f) * (0.6f + 0.5f * sizeScale);
    p.rot = RandRange(0.0f, 360.0f); p.rotVel = RandRange(-16.0f, 16.0f);
    p.seed = RandRange(0.0f, 6.28f); p.strength = 1.0f; p.drag = 1.25f;
    p.tex = GetRandomValue(0, 2); p.tint = tint;
    v.push_back(p);
    haze = fminf(1.0f, haze + 0.0007f * (0.5f + sizeScale));      // it all stays in the room
}

static void EmitRing(std::vector<Puff>& v, Vector3 mouth, Vector3 fwd, Color tint, Vector3 inherit)
{
    Puff p;
    p.pos = mouth;
    p.vel = Vector3Add(Vector3Scale(fwd, 0.95f), inherit);
    p.age = 0.0f; p.life = 3.6f;
    p.size0 = 0.10f; p.size1 = 0.58f;
    p.rot = 0.0f; p.rotVel = 0.0f; p.seed = RandRange(0.0f, 6.28f);
    p.strength = 2.3f; p.drag = 0.45f; p.tex = 3; p.tint = tint;
    v.push_back(p);
}

static void EmitWisp(std::vector<Puff>& v, Vector3 at, Vector3 inherit, float& haze)
{
    Puff p;
    p.pos = at;
    p.vel = Vector3Add(Vector3{RandRange(-0.03f, 0.03f), RandRange(0.10f, 0.18f), RandRange(-0.03f, 0.03f)}, inherit);
    p.age = 0.0f; p.life = RandRange(2.6f, 4.2f);
    p.size0 = 0.015f; p.size1 = RandRange(0.14f, 0.26f);
    p.rot = RandRange(0.0f, 360.0f); p.rotVel = RandRange(-10.0f, 10.0f); p.seed = RandRange(0.0f, 6.28f);
    p.strength = 0.5f; p.drag = 0.6f; p.tex = GetRandomValue(0, 2); p.tint = Color{215, 225, 235, 255};
    v.push_back(p);
    haze = fminf(1.0f, haze + 0.00004f);
}

// =================================================================================================
//  MAIN
// =================================================================================================
int main()
{
    SetConfigFlags(FLAG_WINDOW_RESIZABLE | FLAG_VSYNC_HINT | FLAG_MSAA_4X_HINT);
    InitWindow(1280, 720, "Chill Void");
    SetExitKey(KEY_NULL);
    SetTargetFPS(144);

    // ---------------------------------------------------------------- shaders
    Shader lit     = LoadShaderFromMemory(kLitVS, kLitFS);
    Shader trailSh = LoadShaderFromMemory(nullptr, kTrailFS);
    Shader postSh  = LoadShaderFromMemory(nullptr, kPostFS);
    for (const Shader* s : { &lit, &trailSh, &postSh })
        if (s->id == rlGetShaderIdDefault()) TraceLog(LOG_ERROR, "CHILLVOID: a shader failed to compile (see log above)");
    g_lit = lit;
    lit.locs[SHADER_LOC_MAP_EMISSION] = GetShaderLocation(lit, "texEmission");   // lets raylib bind a material's emissive texture
    g_locEmitOn   = GetShaderLocation(lit, "emitOn");
    g_locAlphaCut = GetShaderLocation(lit, "alphaCut");
    g_locGlow     = GetShaderLocation(lit, "glow");
    const int locViewPos = GetShaderLocation(lit, "viewPos");

    const int locTrail = GetShaderLocation(trailSh, "trail"), locZoom = GetShaderLocation(trailSh, "zoom");
    const int locPrevTex = GetShaderLocation(trailSh, "texture1");
    const int locTime = GetShaderLocation(postSh, "time"), locWeed = GetShaderLocation(postSh, "weed");
    const int locBooze = GetShaderLocation(postSh, "booze"), locNic = GetShaderLocation(postSh, "nic");
    const int locRush = GetShaderLocation(postSh, "rush"), locHaze = GetShaderLocation(postSh, "haze");
    const int locLed = GetShaderLocation(postSh, "ledFlash");

    {   // the room's lighting: dim violet ambient + four neon point lights
        const Vector3 L = Vector3Normalize(Vector3{-0.30f, -0.90f, -0.20f});
        const Vector3 sunCol{0.20f, 0.16f, 0.28f}, ambLow{0.11f, 0.09f, 0.16f}, ambHigh{0.32f, 0.27f, 0.40f};
        const float emit = 1.6f, zero = 0.0f;
        const float plPos[12] = {  1.45f, 1.90f, 0.70f,     0.0f, 2.20f, 0.00f,     0.0f, 1.80f, -1.80f,     0.0f, 1.60f, 2.60f };
        const float plCol[12] = {  1.10f, 0.28f, 0.75f,     0.80f, 0.62f, 0.50f,    0.60f, 0.22f, 1.00f,     0.28f, 0.50f, 1.00f };
        SetShaderValue(lit, GetShaderLocation(lit, "lightDir"), &L, SHADER_UNIFORM_VEC3);
        SetShaderValue(lit, GetShaderLocation(lit, "sunCol"), &sunCol, SHADER_UNIFORM_VEC3);
        SetShaderValue(lit, GetShaderLocation(lit, "ambLow"), &ambLow, SHADER_UNIFORM_VEC3);
        SetShaderValue(lit, GetShaderLocation(lit, "ambHigh"), &ambHigh, SHADER_UNIFORM_VEC3);
        SetShaderValue(lit, GetShaderLocation(lit, "emitStrength"), &emit, SHADER_UNIFORM_FLOAT);
        SetShaderValueV(lit, GetShaderLocation(lit, "plPos[0]"), plPos, SHADER_UNIFORM_VEC3, 4);
        SetShaderValueV(lit, GetShaderLocation(lit, "plCol[0]"), plCol, SHADER_UNIFORM_VEC3, 4);
        SetShaderValue(lit, g_locAlphaCut, &zero, SHADER_UNIFORM_FLOAT);
        SetShaderValue(lit, g_locEmitOn, &zero, SHADER_UNIFORM_FLOAT);
        SetGlow(Vector3{0, 0, 0});
    }

    // ---------------------------------------------------------------- world
    Prop room = LoadProp("room.glb", lit);
    Prop girlParts[4] = { LoadProp("girl_0.glb", lit), LoadProp("girl_1.glb", lit),      // she is split over 4 small files
                          LoadProp("girl_2.glb", lit), LoadProp("girl_3.glb", lit) };
    FPBody body = LoadFPBody(lit);                     // YOU: Peter's arms, seen from his eyes

    Gfx gfx;
    gfx.cyl = GenMeshCylinder(1.0f, 1.0f, 28);
    gfx.cube = GenMeshCube(1.0f, 1.0f, 1.0f);
    gfx.mat = LoadMaterialDefault();
    gfx.mat.shader = lit;

    Texture2D smokeTex[4] = { MakeSmokeTexture(256, 11u), MakeSmokeTexture(256, 47u), MakeSmokeTexture(256, 93u), MakeRingTexture(256, 5u) };
    Texture2D glowTex = MakeGlowTexture(128);

    // ---------------------------------------------------------------- the five items (your inventory / hotbar)
    Item items[SLOT_COUNT];
    {
        Item& it = items[SLOT_CART];
        it.name = "Cart"; it.feel = "dreamy"; it.procedural = true; it.accent = Color{255, 205, 60, 255};
        it.heldLen = 0.16f; it.sub = SUB_WEED; it.raiseTime = 0.45f; it.maxHold = 2.2f; it.dose = 0.36f;
        it.exhale = 2.4f; it.puffSize = 1.0f; it.puffTint = Color{225, 240, 222, 255};
    }
    {
        Item& it = items[SLOT_WHISKEY];
        it.name = "Whiskey"; it.file = "whiskey.glb"; it.feel = "woozy"; it.accent = Color{255, 170, 70, 255};
        it.heldLen = 0.30f; it.sub = SUB_BOOZE; it.raiseTime = 0.70f; it.maxHold = 2.0f; it.dose = 0.30f;
    }
    {
        Item& it = items[SLOT_NIC];
        it.name = "Nic Vape"; it.file = "nicvape.glb"; it.feel = "buzz"; it.accent = Color{110, 215, 255, 255};
        it.heldLen = 0.13f; it.sub = SUB_NIC; it.raiseTime = 0.30f; it.maxHold = 1.3f; it.dose = 0.50f;
        it.exhale = 1.5f; it.puffSize = 0.8f; it.puffTint = Color{235, 240, 255, 255};
    }
    {
        Item& it = items[SLOT_JOINT];
        it.name = "Joint"; it.file = "joint.glb"; it.feel = "stoney"; it.accent = Color{170, 235, 120, 255};
        it.heldLen = 0.11f; it.sub = SUB_WEED; it.raiseTime = 0.40f; it.maxHold = 2.4f; it.dose = 0.28f;
        it.exhale = 2.8f; it.puffSize = 1.1f; it.puffTint = Color{225, 232, 222, 255};
    }
    {
        Item& it = items[SLOT_LIGHTER];
        it.name = "Lighter"; it.feel = ""; it.procedural = true; it.accent = Color{240, 150, 60, 255};
        it.heldLen = 0.058f; it.sub = -1; it.raiseTime = 0.20f;
    }
    for (Item& it : items) if (!it.procedural) it.prop = LoadProp(it.file, lit);

    // feels:  creeping & long  /  medium wave  /  instant & short
    Substance sub[SUB_COUNT] = {
        { 0, 0, 4.5f, 1.0f / 95.0f  },
        { 0, 0, 2.2f, 1.0f / 110.0f },
        { 0, 0, 0.35f, 1.0f / 24.0f },
    };
    float rush = 0.0f;                                // transient nic head-rush

    // ---------------------------------------------------------------- inventory state
    CartState  carts[3];
    JointState joints[2];
    int   curCart = 0, curJoint = 0;
    float whiskeyVol = 1.0f, lighterFuel = 1.0f;
    const Color cartBodies[3] = { Color{215, 70, 60, 255}, Color{55, 165, 170, 255}, Color{150, 90, 210, 255} };
    const char* cartTags[3] = { "A", "B", "C" };
    auto restock = [&]() {                            // new carts every time: a good one, a boof one, a so-so one - shuffled
        float q[3] = { 0.92f, 0.16f, 0.55f };
        for (int i = 2; i > 0; i--) { const int j = GetRandomValue(0, i); const float t = q[i]; q[i] = q[j]; q[j] = t; }
        for (int i = 0; i < 3; i++) carts[i] = CartState{ 1.0f, Clamp(q[i] + RandRange(-0.06f, 0.06f), 0.02f, 0.98f), cartBodies[i], cartTags[i], false };
        whiskeyVol = 1.0f; lighterFuel = 1.0f;
        for (JointState& j : joints) j = JointState{ 1.0f, false };
    };
    restock();

    // ---------------------------------------------------------------- the room, you, her
    Vector3 pos{-0.5f, 0.0f, 3.10f};
    Vector3 vel{0, 0, 0};
    float yaw = PI, pitch = -0.05f;                   // PI => looking down -Z toward the bed
    Vector2 lookSmooth{0, 0};
    float walkPhase = 0.0f, speedNorm = 0.0f, groundNow = 0.0f;

    Vector3 gfPos{0.60f, 0.0f, 2.20f};
    float gfYaw = PI, gfBuzz = 0.0f;
    float passTimer = 0.0f, gfSmokeDelay = 0.0f, gfSmokeT = 0.0f, gfSmokeSize = 1.0f;
    Color gfSmokeTint{230, 235, 240, 255};
    std::string speech; float speechT = 0.0f;
    const Vector3 stashPoint{1.76f, 1.0f, 3.25f};

    // ---------------------------------------------------------------- use / inventory state machine
    int   equipped = -1, lastEquipped = -1;
    float equipAmt = 1.0f;
    float useAmt = 0.0f, holdTime = 0.0f, cooldown = 0.0f;
    float xAmt = 0.0f;                                // 0..1 blend to the "X" pose (inspect / lighting)
    bool  inhaling = false, inspecting = false, trickRings = false;
    float inspectT = 0.0f, oilSlide = 0.0f, inspectTilt = 0.0f;
    float lightingT = 0.0f;                           // >0 while lighting the joint
    float ledLevel = 0.0f, blinkT = 0.0f;
    float exhaleTimer = 0.0f, exhaleTotal = 1.0f, exhaleSize = 0.0f; Color exhaleTint = WHITE;
    int   ringsLeft = 0; float ringTimer = 0.0f;
    float hazeLevel = 0.0f, wispAcc = 0.0f;
    bool  flameOn = false;

    std::vector<Puff> puffs;
    std::vector<Glow> glows;
    std::string toast; float toastTimer = 0.0f;

    bool paused = false, quit = false, showHelp = true;
    int  skipMouse = 3;
    DisableCursor();

    int rtW = GetScreenWidth(), rtH = GetScreenHeight();
    RenderTexture2D sceneRT[1], accumRT[2];
    MakeTargets(sceneRT, 1, rtW, rtH);
    MakeTargets(accumRT, 2, rtW, rtH);
    RenderTexture2D scene = sceneRT[0], accum = accumRT[0], prev = accumRT[1];

    // ---------------------------------------------------------------- little actions used by the loop
    auto say = [&](const char* s) { speech = s; speechT = 3.6f; };
    auto equipSlot = [&](int slot) {
        if (inhaling || lightingT > 0.0f || passTimer > 0.0f) return;
        if (slot == equipped) {                                       // press again = switch to the next cart / joint
            if (slot == SLOT_CART) { curCart = (curCart + 1) % 3; equipAmt = 0.0f; oilSlide = 0.0f; }
            if (slot == SLOT_JOINT) { curJoint = 1 - curJoint; equipAmt = 0.0f; }
        } else equipped = slot;
        inspecting = false;
    };
    // hand what you're holding to her: she takes a pull / sip and gives it back
    auto passToHer = [&]() {
        if (equipped < 0 || equipped == SLOT_LIGHTER) { say(GetRandomValue(0, 1) ? "Come sit, babe. It's cozy in here." : "This room's the best, huh?"); return; }
        const Item& it = items[equipped];
        bool took = false;
        switch (equipped) {
            case SLOT_JOINT: {
                JointState& j = joints[curJoint];
                if (j.life <= 0.02f) { say("That one's finished, babe."); break; }
                if (!j.lit)          { say("Light it first, babe."); break; }
                j.life = fmaxf(0.0f, j.life - 0.045f); took = true;
                say(GetRandomValue(0, 1) ? "Mmm... that's good. Pass it back?" : "Okay, I'm floating now.");
                break; }
            case SLOT_CART: {
                CartState& c = carts[curCart];
                if (c.oil <= 0.02f) { say("It's dry, babe."); break; }
                c.oil = fmaxf(0.0f, c.oil - Lerp(0.22f, 0.07f, c.q) * 0.8f); took = true;
                say(c.q > 0.65f ? "Ooh, that's smooth. Keep that one." : (c.q < 0.35f ? "Ugh, that's boof. Tastes like nothing." : "It's alright, I guess."));
                break; }
            case SLOT_WHISKEY:
                if (whiskeyVol <= 0.01f) { say("Bottle's empty..."); break; }
                whiskeyVol = fmaxf(0.0f, whiskeyVol - 0.07f); took = true; say("Cheers! Okay, that burns.");
                break;
            case SLOT_NIC:
                took = true; say("Whoa... head rush. Give me a sec.");
                break;
            default: break;
        }
        if (!took) return;
        passTimer = 3.0f;
        if (equipped != SLOT_WHISKEY) { gfSmokeDelay = 1.1f; gfSmokeSize = it.puffSize > 0.0f ? it.puffSize : 0.8f; gfSmokeTint = it.puffTint; }
        gfBuzz = fminf(1.0f, gfBuzz + 0.15f);
    };

    // =============================================================================================
    //  LOOP
    // =============================================================================================
    while (!WindowShouldClose() && !quit) {
        const float dt = fminf(GetFrameTime(), 0.05f);
        const float t  = (float)GetTime();

        if (GetScreenWidth() != rtW || GetScreenHeight() != rtH) {
            UnloadRenderTexture(scene); UnloadRenderTexture(accum); UnloadRenderTexture(prev);
            rtW = GetScreenWidth(); rtH = GetScreenHeight();
            MakeTargets(sceneRT, 1, rtW, rtH);
            MakeTargets(accumRT, 2, rtW, rtH);
            scene = sceneRT[0]; accum = accumRT[0]; prev = accumRT[1];
        }
        const float sw = (float)rtW, sh = (float)rtH;

        if (IsKeyPressed(KEY_ESCAPE)) {
            paused = !paused;
            if (paused) EnableCursor(); else { DisableCursor(); skipMouse = 3; }
        }
        if (paused) {
            if (IsKeyPressed(KEY_Q)) quit = true;
            if (IsMouseButtonPressed(MOUSE_BUTTON_LEFT)) { paused = false; DisableCursor(); skipMouse = 3; }
        }
        if (IsKeyPressed(KEY_F1)) showHelp = !showHelp;

        const Vector3 fwdFlat{ sinf(yaw), 0.0f, cosf(yaw) };
        const Vector3 rightV { -cosf(yaw), 0.0f, sinf(yaw) };
        std::string prompt;
        glows.clear();

        // =========================================================================================
        //  UPDATE
        // =========================================================================================
        if (!paused) {
            for (Substance& s : sub) {
                s.target = fmaxf(0.0f, s.target - s.decay * dt);
                s.level += (s.target - s.level) * (1.0f - expf(-dt / s.tau));
            }
            rush = fmaxf(0.0f, rush - dt / 2.6f);
            hazeLevel = fmaxf(0.0f, hazeLevel - dt / 150.0f);
            if (IsKeyPressed(KEY_R)) { for (Substance& s : sub) { s.target = 0; s.level = 0; } rush = 0; hazeLevel = 0; }

            const float weed = sub[SUB_WEED].level, booze = sub[SUB_BOOZE].level, nic = sub[SUB_NIC].level;

            // ---- mouse look (floaty when high, snappy when buzzed)
            Vector2 md = GetMouseDelta();
            if (skipMouse > 0) { skipMouse--; md = Vector2{0, 0}; }
            float lookRate = 90.0f;
            lookRate = Lerp(lookRate, 7.0f, weed);
            lookRate = Lerp(lookRate, 10.0f, booze);
            lookRate = Lerp(lookRate, 160.0f, nic);
            const float la = 1.0f - expf(-dt * lookRate);
            lookSmooth.x += (md.x - lookSmooth.x) * la;
            lookSmooth.y += (md.y - lookSmooth.y) * la;
            yaw   -= lookSmooth.x * 0.0022f;
            pitch -= lookSmooth.y * 0.0022f;
            pitch = Clamp(pitch, -1.5f, 1.5f);

            // ---- movement
            Vector3 wish{0, 0, 0};
            if (IsKeyDown(KEY_W)) wish = Vector3Add(wish, fwdFlat);
            if (IsKeyDown(KEY_S)) wish = Vector3Subtract(wish, fwdFlat);
            if (IsKeyDown(KEY_D)) wish = Vector3Add(wish, rightV);
            if (IsKeyDown(KEY_A)) wish = Vector3Subtract(wish, rightV);
            const bool moving = Vector3LengthSqr(wish) > 0.0001f;
            if (moving) wish = Vector3Normalize(wish);

            float speed = IsKeyDown(KEY_LEFT_SHIFT) ? 3.6f : 2.2f;          // it's a bedroom, not a track
            speed *= 1.0f - 0.28f * weed - 0.12f * booze + 0.18f * nic;
            Vector3 desired = Vector3Scale(wish, speed);
            const float stumble = booze * (1.1f * sinf(t * 0.9f) + 0.6f * sinf(t * 2.3f)) * (moving ? 0.5f : 0.2f);
            desired = Vector3Add(desired, Vector3Scale(rightV, stumble));

            float k = 14.0f;
            k = Lerp(k, 2.6f, weed);
            k = Lerp(k, 5.0f, booze);
            k = Lerp(k, 20.0f, nic);
            const float va = 1.0f - expf(-k * dt);
            vel.x += (desired.x - vel.x) * va;
            vel.z += (desired.z - vel.z) * va;
            pos.x += vel.x * dt;
            pos.z += vel.z * dt;

            // ---- room: walls, headboard, her; the mattress is 0.51 m high and you can stand on it
            pos.x = Clamp(pos.x, -1.55f, 1.55f);
            pos.z = Clamp(pos.z, -1.40f, 3.50f);
            {
                const float dx = pos.x - gfPos.x, dz = pos.z - gfPos.z, len = sqrtf(dx * dx + dz * dz);
                if (len < 0.55f && len > 0.0001f) { pos.x = gfPos.x + dx / len * 0.55f; pos.z = gfPos.z + dz / len * 0.55f; }
            }
            const bool onBed = pos.x > -1.70f && pos.x < 1.62f && pos.z > -1.45f && pos.z < 1.72f;
            groundNow += ((onBed ? 0.51f : 0.0f) - groundNow) * (1.0f - expf(-dt * 9.0f));

            const float spd = sqrtf(vel.x * vel.x + vel.z * vel.z);
            speedNorm = Clamp(spd / 3.0f, 0.0f, 1.2f);
            walkPhase += spd * dt * 2.4f;

            gfYaw += WrapPi(atan2f(pos.x - gfPos.x, pos.z - gfPos.z) - gfYaw) * (1.0f - expf(-dt * 2.5f));

            const Vector3 eye{ pos.x, groundNow + 1.68f, pos.z };
            const Vector3 fwd{ cosf(pitch) * sinf(yaw), sinf(pitch), cosf(pitch) * cosf(yaw) };
            const Vector3 rightF = Vector3Normalize(Vector3CrossProduct(fwd, Vector3{0, 1, 0}));
            const Vector3 mouth = Vector3Add(Vector3Add(eye, Vector3Scale(fwd, 0.30f)), Vector3{0.0f, -0.09f, 0.0f});
            const Vector3 inheritV{ vel.x * 0.6f, 0.0f, vel.z * 0.6f };

            // ---- interactions: her / the stash
            speechT = fmaxf(0.0f, speechT - dt);
            toastTimer = fmaxf(0.0f, toastTimer - dt);
            {
                const float gfDist = Vector2Distance(Vector2{pos.x, pos.z}, Vector2{gfPos.x, gfPos.z});
                const bool nearGf = gfDist < 2.8f && LookDot(eye, fwd, Vector3{gfPos.x, 1.2f, gfPos.z}) > 0.86f;
                const bool nearStash = Vector2Distance(Vector2{pos.x, pos.z}, Vector2{stashPoint.x, stashPoint.z}) < 1.7f
                                       && LookDot(eye, fwd, stashPoint) > 0.80f;
                if (passTimer <= 0.0f && nearGf) {
                    switch (equipped) {
                        case SLOT_JOINT:   prompt = "[E]  Pass her the joint";  break;
                        case SLOT_CART:    prompt = "[E]  Pass her the cart";    break;
                        case SLOT_WHISKEY: prompt = "[E]  Offer her a drink";    break;
                        case SLOT_NIC:     prompt = "[E]  Pass her the vape";    break;
                        default:           prompt = "[E]  Chat with her";        break;
                    }
                    if (IsKeyPressed(KEY_E)) passToHer();
                } else if (nearStash) {
                    prompt = "[E]  Open the stash  (restock)";
                    if (IsKeyPressed(KEY_E)) { restock(); toast = "Restocked: 3 fresh carts, a full bottle, 2 joints, lighter fluid"; toastTimer = 3.2f; }
                }
            }

            // ---- equip / holster / tricks / inspect
            if (IsKeyPressed(KEY_ONE))   equipSlot(SLOT_CART);
            if (IsKeyPressed(KEY_TWO))   equipSlot(SLOT_WHISKEY);
            if (IsKeyPressed(KEY_THREE)) equipSlot(SLOT_NIC);
            if (IsKeyPressed(KEY_FOUR))  equipSlot(SLOT_JOINT);
            if (IsKeyPressed(KEY_FIVE))  equipSlot(SLOT_LIGHTER);
            if (IsKeyPressed(KEY_Q) && !inhaling && lightingT <= 0.0f && passTimer <= 0.0f) { equipped = -1; inspecting = false; }
            if (IsKeyPressed(KEY_T)) { trickRings = !trickRings; toast = trickRings ? "Trick: smoke rings ON" : "Trick: smoke rings OFF"; toastTimer = 1.8f; }
            if (IsKeyPressed(KEY_M)) {
                if (equipped == SLOT_CART && !inhaling && passTimer <= 0.0f) { inspecting = !inspecting; inspectT = 0.0f; }
                else { toast = "Equip a cart (1) to inspect it"; toastTimer = 2.0f; }
            }
            if (inspecting && (equipped != SLOT_CART || IsMouseButtonPressed(MOUSE_BUTTON_LEFT))) inspecting = false;

            if (equipped != lastEquipped) { equipAmt = 0.0f; lastEquipped = equipped; useAmt = 0.0f; holdTime = 0.0f; xAmt = 0.0f; lightingT = 0.0f; inhaling = false; }
            if (passTimer > 0.0f) { passTimer -= dt; equipAmt = 0.0f; inhaling = false; }
            else equipAmt = fminf(1.0f, equipAmt + dt * 3.5f);

            // ---- the item state machine
            cooldown = fmaxf(0.0f, cooldown - dt);
            blinkT   = fmaxf(0.0f, blinkT - dt);
            flameOn  = false;
            const bool lmb = IsMouseButtonDown(MOUSE_BUTTON_LEFT);
            const bool canAct = equipped >= 0 && equipAmt >= 1.0f && passTimer <= 0.0f && !inspecting;
            if (equipped >= 0) {
                Item& it = items[equipped];
                if (equipped == SLOT_LIGHTER) {
                    flameOn = canAct && lmb && lighterFuel > 0.0f;
                    if (canAct && lmb && lighterFuel <= 0.0f && cooldown <= 0.0f) { toast = "Lighter's out of fluid"; toastTimer = 2.4f; cooldown = 1.5f; }
                    if (flameOn) lighterFuel = fmaxf(0.0f, lighterFuel - 0.018f * dt);       // ~55 s of flame
                    useAmt = flameOn ? fminf(1.0f, useAmt + dt / it.raiseTime) : fmaxf(0.0f, useAmt - dt / 0.25f);
                } else if (lightingT > 0.0f) {                                                // lighting the joint
                    lightingT -= dt;
                    useAmt = fminf(1.0f, useAmt + dt / it.raiseTime);
                    if (lightingT < 0.9f) joints[curJoint].lit = true;
                    if (lightingT <= 0.0f) { lightingT = 0.0f; cooldown = 0.5f; }
                } else {
                    if (!inhaling && canAct && cooldown <= 0.0f && lmb) {
                        bool refuse = false;
                        if (equipped == SLOT_JOINT) {
                            JointState& j = joints[curJoint];
                            if (j.life <= 0.02f) { refuse = true; toast = "That joint is finished - restock at the dresser"; toastTimer = 2.6f; }
                            else if (!j.lit) {
                                refuse = true;
                                if (lighterFuel <= 0.0f) { toast = "Lighter's out of fluid"; toastTimer = 2.4f; }
                                else { lightingT = 1.7f; lighterFuel = fmaxf(0.0f, lighterFuel - 0.03f); }
                            }
                        } else if (equipped == SLOT_CART && carts[curCart].oil <= 0.02f) {
                            refuse = true; blinkT = 1.2f; toast = "Cart is empty - restock at the dresser"; toastTimer = 2.6f;   // 3 blinks = dead
                        } else if (equipped == SLOT_WHISKEY && whiskeyVol <= 0.01f) {
                            refuse = true; toast = "The bottle's empty - restock at the dresser"; toastTimer = 2.6f;
                        }
                        if (refuse) cooldown = 0.8f; else inhaling = true;
                    }
                    if (inhaling) {
                        useAmt = fminf(1.0f, useAmt + dt / it.raiseTime);
                        if (useAmt >= 1.0f) holdTime += dt;
                        if (!lmb || holdTime >= it.maxHold) {                                 // release = finish the pull
                            if (useAmt > 0.85f) {
                                const float full = Clamp(holdTime / it.maxHold, 0.0f, 1.0f);
                                float dose = it.dose * (0.6f + 0.4f * full);
                                if (equipped == SLOT_CART) {                                   // quality decides drain speed + strength
                                    CartState& c = carts[curCart];
                                    const float used = Lerp(0.22f, 0.07f, c.q) * (0.6f + 0.4f * full);
                                    dose *= fminf(1.0f, c.oil / used) * Lerp(0.55f, 1.15f, c.q);
                                    c.oil = fmaxf(0.0f, c.oil - used);
                                    if (!c.tasted) {
                                        c.tasted = true;
                                        toast = c.q > 0.65f ? "Smooth. Thick, flavourful pull." : (c.q < 0.35f ? "Harsh and weak... that's boof." : "Decent. Nothing special.");
                                        toastTimer = 2.6f;
                                    }
                                    if (c.oil <= 0.02f) { c.oil = 0.0f; toast = "That's the last of it - cart is dry"; toastTimer = 2.8f; }
                                } else if (equipped == SLOT_WHISKEY) {
                                    const float used = 0.10f * (0.6f + 0.4f * full);
                                    dose *= fminf(1.0f, whiskeyVol / used);
                                    whiskeyVol = fmaxf(0.0f, whiskeyVol - used);
                                    if (whiskeyVol <= 0.01f) { whiskeyVol = 0.0f; toast = "The bottle's empty"; toastTimer = 2.8f; }
                                } else if (equipped == SLOT_JOINT) {
                                    JointState& j = joints[curJoint];
                                    const float used = 0.035f * (0.6f + 0.4f * full);
                                    dose *= fminf(1.0f, j.life / used);
                                    j.life = fmaxf(0.0f, j.life - used);
                                }
                                if (it.sub >= 0) sub[it.sub].target = fminf(1.0f, sub[it.sub].target + dose);
                                if (equipped == SLOT_NIC) rush = 1.0f;
                                if (it.puffSize > 0.0f) {
                                    exhaleTint = it.puffTint;
                                    if (trickRings) { ringsLeft = 5; ringTimer = 0.12f; exhaleTimer = exhaleTotal = 0.5f; exhaleSize = it.puffSize * 0.4f; }
                                    else { exhaleTimer = exhaleTotal = it.exhale * (0.6f + 0.4f * full); exhaleSize = it.puffSize * (0.7f + 0.5f * full); }
                                }
                                cooldown = 1.1f;
                            }
                            inhaling = false; holdTime = 0.0f;
                        }
                    } else {
                        useAmt = fmaxf(0.0f, useAmt - dt / 0.35f);
                    }
                }
            } else { inhaling = false; useAmt = 0.0f; holdTime = 0.0f; }

            // ---- a lit joint burns down by itself while it's in your hand
            if (equipped == SLOT_JOINT) {
                JointState& j = joints[curJoint];
                if (j.lit && j.life > 0.0f) {
                    j.life -= dt / 330.0f;                                                    // ~5.5 minutes if you never pull
                    if (j.life <= 0.0f) {
                        j.life = 0.0f; j.lit = false; toast = "That joint's done"; toastTimer = 2.8f;
                        if (joints[1 - curJoint].life > 0.02f) curJoint = 1 - curJoint;
                    }
                }
            }

            // ---- X pose (inspect / lighting) + the oil sloshing inside the tank
            float xTarget = 0.0f;
            if (equipped == SLOT_CART && inspecting) xTarget = 1.0f;
            if (equipped == SLOT_JOINT && lightingT > 0.0f) xTarget = 1.0f;
            xAmt += (xTarget - xAmt) * (1.0f - expf(-dt * 5.0f));
            if (inspecting) inspectT += dt;
            inspectTilt = (equipped == SLOT_CART) ? xAmt * 0.65f * sinf(t * 1.5f) : 0.0f;
            {
                const CartState& c = carts[curCart];
                const float target = inspecting ? Clamp(0.5f - inspectTilt * 1.8f, 0.0f, 1.0f) : 0.0f;
                const float tau = Lerp(0.10f, 1.4f, c.q);                                      // thick oil = big tau = slow
                oilSlide += (target - oilSlide) * (1.0f - expf(-dt / tau));
            }

            // ---- LED at the bottom: flashes while you inhale, blinks 3x when the cart is dead
            float ledTarget = ((equipped == SLOT_CART || equipped == SLOT_NIC) && inhaling) ? 1.0f : 0.0f;
            if (blinkT > 0.0f) ledTarget = (fmodf(blinkT * 5.0f, 1.0f) > 0.5f) ? 1.0f : 0.0f;
            ledLevel += (ledTarget - ledLevel) * (1.0f - expf(-dt * (ledTarget > ledLevel ? 30.0f : 9.0f)));

            // ---- your exhale + smoke rings
            if (exhaleTimer > 0.0f) {
                exhaleTimer -= dt;
                const float kk = Clamp(exhaleTimer / fmaxf(exhaleTotal, 0.01f), 0.0f, 1.0f);
                const float rate = 140.0f * (0.30f + 0.70f * kk) * (0.5f + exhaleSize);
                int n = (int)(rate * dt);
                if (Rand01() < rate * dt - (float)n) n++;
                for (int i = 0; i < n; i++) EmitSmoke(puffs, mouth, fwd, rightF, kk, exhaleSize, exhaleTint, inheritV, hazeLevel);
            }
            if (ringsLeft > 0) {
                ringTimer -= dt;
                if (ringTimer <= 0.0f) { EmitRing(puffs, mouth, fwd, exhaleTint, inheritV); ringsLeft--; ringTimer = 0.30f; hazeLevel = fminf(1.0f, hazeLevel + 0.01f); }
            }

            // ---- her exhale (she blows it toward you)
            if (gfSmokeDelay > 0.0f) { gfSmokeDelay -= dt; if (gfSmokeDelay <= 0.0f) gfSmokeT = 1.6f; }
            if (gfSmokeT > 0.0f) {
                gfSmokeT -= dt;
                const float kk = Clamp(gfSmokeT / 1.6f, 0.0f, 1.0f);
                const Vector3 gm{ gfPos.x + sinf(gfYaw) * 0.075f, 1.39f, gfPos.z + cosf(gfYaw) * 0.075f };
                const Vector3 gdir = Vector3Normalize(Vector3Add(Vector3Scale(Vector3Normalize(Vector3Subtract(eye, gm)), 0.7f), Vector3{0.0f, 0.15f, 0.0f}));
                const Vector3 gright = Vector3Normalize(Vector3CrossProduct(gdir, Vector3{0, 1, 0}));
                int n = (int)(110.0f * dt * (0.4f + kk));
                if (Rand01() < 110.0f * dt * (0.4f + kk) - (float)n) n++;
                for (int i = 0; i < n; i++) EmitSmoke(puffs, gm, gdir, gright, kk, gfSmokeSize * 0.8f, gfSmokeTint, Vector3{0, 0, 0}, hazeLevel);
            }

            // ---- smoke physics
            for (Puff& p : puffs) {
                p.age += dt;
                p.vel = Vector3Scale(p.vel, expf(-p.drag * dt));
                if (p.tex != 3) {
                    p.vel.y += 0.09f * dt;                                                    // warm air rises
                    p.vel.x += sinf(p.pos.y * 2.7f + p.age * 1.3f + p.seed) * 0.22f * dt;     // slow turbulence = curling
                    p.vel.z += cosf(p.pos.x * 2.3f + p.age * 1.1f + p.seed * 1.7f) * 0.22f * dt;
                    p.vel.y += sinf(p.pos.z * 2.9f + p.age * 0.9f + p.seed * 2.3f) * 0.06f * dt;
                }
                p.pos = Vector3Add(p.pos, Vector3Scale(p.vel, dt));
                p.rot += p.rotVel * dt;
            }
            puffs.erase(std::remove_if(puffs.begin(), puffs.end(), [](const Puff& p) { return p.age >= p.life; }), puffs.end());
            if (puffs.size() > 900) puffs.erase(puffs.begin(), puffs.begin() + (long)(puffs.size() - 900));
        }

        // =========================================================================================
        //  CAMERA  (the feels bend it too)
        // =========================================================================================
        const float weed = sub[SUB_WEED].level, booze = sub[SUB_BOOZE].level, nic = sub[SUB_NIC].level;
        const float rushE = Smooth01(rush);

        const float bobY = sinf(walkPhase * 2.0f) * 0.028f * speedNorm;
        const float bobX = cosf(walkPhase) * 0.014f * speedNorm;

        const float yawWob   = booze * 0.035f * sinf(t * 0.7f) + weed * 0.015f * sinf(t * 0.4f);
        const float pitchWob = weed * 0.020f * sinf(t * 0.55f) + booze * 0.020f * sinf(t * 1.1f) + rushE * 0.004f * sinf(t * 80.0f);
        const float roll     = booze * DEG2RAD * (7.0f * sinf(t * 0.9f) + 3.0f * sinf(t * 2.1f)) + weed * DEG2RAD * 2.0f * sinf(t * 0.5f);
        const float fov      = 72.0f + weed * 5.0f * sinf(t * 0.6f) + booze * (3.0f + 4.0f * sinf(t * 0.4f)) - rushE * 9.0f;

        const float cyaw = yaw + yawWob, cpitch = Clamp(pitch + pitchWob, -1.5f, 1.5f);
        Camera3D cam{};
        const Vector3 fwdCam{ cosf(cpitch) * sinf(cyaw), sinf(cpitch), cosf(cpitch) * cosf(cyaw) };
        const Vector3 rightCam = Vector3Normalize(Vector3CrossProduct(fwdCam, Vector3{0, 1, 0}));
        cam.position   = Vector3{ pos.x + rightCam.x * bobX, groundNow + 1.68f + bobY, pos.z + rightCam.z * bobX };
        cam.target     = Vector3Add(cam.position, fwdCam);
        cam.up         = Vector3RotateByAxisAngle(Vector3{0, 1, 0}, fwdCam, roll);
        cam.fovy       = fov;
        cam.projection = CAMERA_PERSPECTIVE;

        {
            const float vp[3] = { cam.position.x, cam.position.y, cam.position.z };
            SetShaderValue(lit, locViewPos, vp, SHADER_UNIFORM_VEC3);
        }

        // =========================================================================================
        //  RENDER  -  scene -> (trail feedback) -> (warp/grade) -> screen
        // =========================================================================================
        BeginTextureMode(scene);
            ClearBackground(Color{5, 6, 9, 255});
            BeginMode3D(cam);
                rlDisableBackfaceCulling();

                DrawProp(room, MatrixIdentity());
                {
                    const Matrix gm = MatrixMultiply(MatrixRotateY(gfYaw), MatrixTranslate(gfPos.x, gfPos.y, gfPos.z));
                    for (const Prop& gp : girlParts) DrawProp(gp, gm, true);
                }

                // ---- YOUR arms + the item in your hand (one shared pose blend, so hands and items always line up)
                {
                    const int   ki  = (equipped >= 0) ? equipped : 0;
                    const float eqA = (equipped >= 0) ? Smooth01(equipAmt) : 0.0f;
                    const float useA = (equipped >= 0) ? Smooth01(useAmt) : 0.0f;
                    const float xA  = Smooth01(xAmt);
                    const Vector3 off{ cosf(walkPhase) * 0.005f * speedNorm * (1.0f - useA),
                                       sinf(t * 1.6f) * 0.0025f + sinf(walkPhase * 2.0f) * 0.007f * speedNorm * (1.0f - useA), 0.0f };
                    const Vector3 inh{ vel.x * 0.6f, 0.0f, vel.z * 0.6f };

                    if (body.ok) {
                        PoseFPBody(body, KeyHold(ki), KeyUse(ki), KeyX(ki), eqA, useA, xA);
                        Matrix bm = MatrixTranslate(0.0f, -168.0f, -14.0f);          // eyes -> origin (Peter space is cm)
                        bm = MatrixMultiply(bm, MatrixScale(0.01f, 0.01f, 0.01f));
                        bm = MatrixMultiply(bm, MatrixRotateY(PI));                  // Peter looks +Z, the camera looks -Z
                        bm = MatrixMultiply(bm, MatrixTranslate(off.x, off.y, off.z));
                        bm = MatrixMultiply(bm, CamToWorld(cam));
                        for (int m = 0; m < body.model.meshCount; m++)
                            DrawMesh(body.model.meshes[m], body.model.materials[body.model.meshMaterial[m]], bm);
                    }

                    if (equipped >= 0 && passTimer <= 0.0f) {
                        const Item& it = items[equipped];
                        const HeldPose hp = BlendHeld(body, KeyHold(ki), KeyUse(ki), KeyX(ki), eqA, useA, xA);
                        const Vector3 c = Vector3Add(hp.c, off);
                        Matrix M = MatrixIdentity();
                        if (equipped == SLOT_CART) {
                            const CartState& cs = carts[curCart];
                            const float sc = it.heldLen / kCartLen;
                            M = HeldMatrix(MatrixScale(sc, sc, sc), c, hp.a, inspectTilt, cam);
                            DrawCart(gfx, M, cs.body, cs.oil, oilSlide);
                            if (ledLevel > 0.02f) {
                                const float fl = 0.75f + 0.25f * sinf(t * 45.0f);
                                const Vector3 lp = Vector3Transform(Vector3{0.0f, -0.066f, 0.0f}, M);
                                glows.push_back(Glow{ lp, 0.05f + 0.06f * ledLevel, Fade(Color{255, 160, 50, 255}, ledLevel * fl) });
                                glows.push_back(Glow{ lp, 0.02f + 0.02f * ledLevel, Fade(Color{255, 240, 200, 255}, ledLevel * fl) });
                            }
                        } else if (equipped == SLOT_JOINT) {
                            const JointState& j = joints[curJoint];
                            const float h = 0.5f * it.heldLen, s = Lerp(0.2f, 1.0f, Clamp(j.life, 0.0f, 1.0f));
                            Matrix base = PlaceMatrix(it.prop, it.heldLen);
                            base = MatrixMultiply(base, MatrixMultiply(MatrixMultiply(MatrixTranslate(0.0f, -h, 0.0f), MatrixScale(1.0f, s, 1.0f)), MatrixTranslate(0.0f, h, 0.0f)));   // burns down toward the mouth end
                            M = HeldMatrix(base, c, hp.a, 0.0f, cam);
                            DrawProp(it.prop, M);
                            if (j.lit && j.life > 0.0f) {
                                const Vector3 tip = Vector3Transform(Vector3{ it.prop.center.x, it.prop.center.y - 0.5f * it.prop.size.y, it.prop.center.z }, M);
                                const float drag = useA * (inhaling ? 1.0f : 0.0f);
                                const float fl = 0.8f + 0.2f * sinf(t * 23.0f) * sinf(t * 7.0f);
                                glows.push_back(Glow{ tip, 0.016f + 0.030f * drag, Fade(Color{255, 95, 25, 255}, (0.55f + 0.45f * drag) * fl) });
                                glows.push_back(Glow{ tip, 0.007f + 0.010f * drag, Fade(Color{255, 220, 150, 255}, 0.9f * fl) });
                                if (!paused) {                                  // smoke keeps rising off the tip even when you're not pulling
                                    wispAcc += dt * 24.0f;
                                    while (wispAcc >= 1.0f) {
                                        EmitWisp(puffs, Vector3Add(tip, Vector3{RandRange(-0.004f, 0.004f), 0.004f, RandRange(-0.004f, 0.004f)}), inh, hazeLevel);
                                        wispAcc -= 1.0f;
                                    }
                                }
                            }
                            // the LEFT hand brings the lighter while you light it
                            if (xA > 0.25f && lightingT > 0.0f) {
                                const float ls = items[SLOT_LIGHTER].heldLen / kLighterLen;
                                const Matrix ML = HeldMatrix(MatrixScale(ls, ls, ls), Vector3Add(hp.lc, off), hp.la, 0.0f, cam);
                                DrawLighter(gfx, ML, Color{30, 150, 165, 255});
                                if (lightingT > 0.25f) {
                                    const Vector3 fp = Vector3Transform(Vector3{0.0f, 0.038f, 0.0f}, ML);
                                    const float fl = 0.85f + 0.15f * sinf(t * 31.0f);
                                    glows.push_back(Glow{ fp, 0.034f * fl, Fade(Color{255, 170, 60, 255}, 0.9f) });
                                    glows.push_back(Glow{ fp, 0.017f * fl, Fade(Color{255, 235, 170, 255}, 1.0f) });
                                }
                            }
                        } else if (equipped == SLOT_LIGHTER) {
                            const float sc = it.heldLen / kLighterLen;
                            M = HeldMatrix(MatrixScale(sc, sc, sc), c, hp.a, 0.0f, cam);
                            DrawLighter(gfx, M, Color{30, 150, 165, 255});
                            if (flameOn) {
                                const Vector3 fp = Vector3Transform(Vector3{0.0f, 0.038f, 0.0f}, M);
                                const float fl = 0.85f + 0.15f * sinf(t * 31.0f);
                                glows.push_back(Glow{ fp, 0.034f * fl, Fade(Color{255, 170, 60, 255}, 0.9f) });
                                glows.push_back(Glow{ fp, 0.017f * fl, Fade(Color{255, 235, 170, 255}, 1.0f) });
                            }
                        } else {                                                  // whiskey, nic vape
                            M = HeldMatrix(PlaceMatrix(it.prop, it.heldLen), c, hp.a, 0.0f, cam);
                            DrawProp(it.prop, M);
                            if (equipped == SLOT_NIC && ledLevel > 0.02f) {
                                const float fl = 0.75f + 0.25f * sinf(t * 45.0f);
                                const Vector3 lp = Vector3Transform(Vector3{ it.prop.center.x, it.prop.center.y - 0.5f * it.prop.size.y, it.prop.center.z }, M);
                                glows.push_back(Glow{ lp, 0.05f + 0.06f * ledLevel, Fade(Color{255, 70, 110, 255}, ledLevel * fl) });
                                glows.push_back(Glow{ lp, 0.02f + 0.02f * ledLevel, Fade(Color{255, 220, 230, 255}, ledLevel * fl) });
                            }
                        }
                    }
                }

                // ---- additive lights: LED flash, ember, flame
                if (!glows.empty()) {
                    rlDisableDepthMask();
                    BeginBlendMode(BLEND_ADDITIVE);
                    for (const Glow& g : glows)
                        DrawBillboardPro(cam, glowTex, Rectangle{0, 0, 128, 128}, g.pos, cam.up,
                                         Vector2{g.size, g.size}, Vector2{g.size * 0.5f, g.size * 0.5f}, 0.0f, g.col);
                    EndBlendMode();
                    rlEnableDepthMask();
                }

                // ---- smoke: sorted far -> near, depth-tested but not depth-writing, so it layers like real haze
                if (!puffs.empty()) {
                    std::sort(puffs.begin(), puffs.end(), [&](const Puff& a, const Puff& b) {
                        return Vector3DistanceSqr(a.pos, cam.position) > Vector3DistanceSqr(b.pos, cam.position);
                    });
                    rlDisableDepthMask();
                    for (const Puff& p : puffs) {
                        const float u = p.age / p.life;
                        const float size = Lerp(p.size0, p.size1, sqrtf(u));
                        float alpha = (u < 0.10f ? u / 0.10f : powf(1.0f - (u - 0.10f) / 0.90f, 1.4f)) * 0.17f * p.strength;
                        alpha *= Clamp((sqrtf(Vector3DistanceSqr(p.pos, cam.position)) - 0.10f) / 0.30f, 0.0f, 1.0f);   // no popping at the lens
                        DrawBillboardPro(cam, smokeTex[p.tex], Rectangle{0, 0, 256, 256}, p.pos, cam.up,
                                         Vector2{size, size}, Vector2{size * 0.5f, size * 0.5f}, p.rot, Fade(p.tint, Clamp(alpha, 0.0f, 1.0f)));
                    }
                    rlEnableDepthMask();
                }

                rlEnableBackfaceCulling();
            EndMode3D();
        EndTextureMode();

        // ---- pass A: feedback trails (weed = long smear, booze = light smear)
        {
            const float persist = Clamp(weed * 0.58f + booze * 0.30f, 0.0f, 0.66f);
            const float trail = powf(persist, dt * 60.0f);
            const float zoom  = weed * 0.006f * dt * 60.0f;
            SetShaderValue(trailSh, locTrail, &trail, SHADER_UNIFORM_FLOAT);
            SetShaderValue(trailSh, locZoom, &zoom, SHADER_UNIFORM_FLOAT);
            BeginTextureMode(accum);
                BeginShaderMode(trailSh);
                    SetShaderValueTexture(trailSh, locPrevTex, prev.texture);
                    DrawTextureRec(scene.texture, Rectangle{0, 0, sw, -sh}, Vector2{0, 0}, WHITE);
                EndShaderMode();
            EndTextureMode();
        }

        // ---- pass B + HUD
        {
            const float tm = t;
            const float led = ((equipped == SLOT_CART || equipped == SLOT_NIC) ? ledLevel : 0.0f) * 0.55f;
            SetShaderValue(postSh, locTime,  &tm,    SHADER_UNIFORM_FLOAT);
            SetShaderValue(postSh, locWeed,  &weed,  SHADER_UNIFORM_FLOAT);
            SetShaderValue(postSh, locBooze, &booze, SHADER_UNIFORM_FLOAT);
            SetShaderValue(postSh, locNic,   &nic,   SHADER_UNIFORM_FLOAT);
            SetShaderValue(postSh, locRush,  &rushE, SHADER_UNIFORM_FLOAT);
            SetShaderValue(postSh, locHaze,  &hazeLevel, SHADER_UNIFORM_FLOAT);
            SetShaderValue(postSh, locLed,   &led,   SHADER_UNIFORM_FLOAT);
        }
        BeginDrawing();
            ClearBackground(BLACK);
            BeginShaderMode(postSh);
                DrawTextureRec(accum.texture, Rectangle{0, 0, sw, -sh}, Vector2{0, 0}, WHITE);
            EndShaderMode();

            const int cx = (int)(sw * 0.5f), cyy = (int)(sh * 0.5f);
            DrawCircleV(Vector2{(float)cx, (float)cyy}, 2.5f, Color{255, 255, 255, 150});

            if (!prompt.empty()) DrawTextCentered(prompt.c_str(), cx, (int)(sh * 0.62f), 26, WHITE);
            if (toastTimer > 0.0f && !toast.empty())
                DrawTextCentered(toast.c_str(), cx, (int)(sh * 0.14f), 26, Fade(Color{255, 225, 140, 255}, Clamp(toastTimer / 0.6f, 0.0f, 1.0f)));
            if (speechT > 0.0f && !speech.empty()) {
                const float a = Clamp(speechT / 0.6f, 0.0f, 1.0f);
                DrawTextCentered("Her:", cx, (int)(sh * 0.22f), 20, Fade(Color{255, 140, 200, 255}, a));
                DrawTextCentered(speech.c_str(), cx, (int)(sh * 0.22f) + 26, 26, Fade(WHITE, a));
            }
            if (inspecting && inspectT > 2.2f) {                               // what you see while it sloshes tells you the quality
                const CartState& c = carts[curCart];
                const char* v = c.q > 0.65f ? "Thick oil - barely moves.  Good cart, it'll last."
                              : (c.q < 0.35f ? "Thin oil - runs fast.  Boof, it'll drain quick."
                                             : "Medium oil.  So-so.");
                DrawTextCentered(v, cx, (int)(sh * 0.30f), 24, Color{255, 235, 170, 255});
            }
            if (inspecting) DrawTextCentered("[M] stop inspecting", cx, (int)(sh * 0.36f), 16, Color{255, 255, 255, 120});

            // ---- hotbar (your inventory)
            {
                const int slotW = 112, slotH = 62, gap = 8;
                const int total = SLOT_COUNT * slotW + (SLOT_COUNT - 1) * gap;
                const int x0 = cx - total / 2, y0 = (int)sh - slotH - 14;
                for (int i = 0; i < SLOT_COUNT; i++) {
                    const int x = x0 + i * (slotW + gap);
                    const bool sel = (i == equipped);
                    float amt = -1.0f; const char* label = items[i].name;
                    switch (i) {
                        case SLOT_CART:    label = TextFormat("Cart %s", carts[curCart].tag);                   amt = carts[curCart].oil; break;
                        case SLOT_WHISKEY: amt = whiskeyVol; break;
                        case SLOT_JOINT:   label = TextFormat("Joint %d%s", curJoint + 1, joints[curJoint].lit ? " (lit)" : ""); amt = joints[curJoint].life; break;
                        case SLOT_LIGHTER: amt = lighterFuel; break;
                        default: break;
                    }
                    const bool empty = (amt >= 0.0f && amt <= 0.02f);
                    DrawRectangle(x, y0, slotW, slotH, Color{0, 0, 0, (unsigned char)(sel ? 170 : 110)});
                    DrawRectangleLines(x, y0, slotW, slotH, sel ? items[i].accent : Color{255, 255, 255, 50});
                    DrawTextShadow(TextFormat("%d", i + 1), x + 7, y0 + 5, 14, Color{255, 255, 255, 140});
                    DrawTextShadow(label, x + 22, y0 + 6, 16, empty ? Color{255, 110, 110, 255} : (sel ? WHITE : Color{210, 210, 225, 220}));
                    if (amt >= 0.0f) {
                        DrawRectangle(x + 8, y0 + slotH - 16, slotW - 16, 6, Color{255, 255, 255, 40});
                        DrawRectangle(x + 8, y0 + slotH - 16, (int)((slotW - 16) * Clamp(amt, 0.0f, 1.0f)), 6, empty ? Color{255, 90, 90, 255} : items[i].accent);
                    }
                    if (empty) DrawTextShadow("EMPTY", x + 22, y0 + 28, 14, Color{255, 110, 110, 255});
                }
            }

            // ---- feel meters
            {
                const int bx = 20, bw = 170, bh = 8;
                int by = (int)sh - 28 - 36 * (SUB_COUNT - 1);
                const char* names[SUB_COUNT] = { "Weed - dreamy", "Booze - woozy", "Nic - buzz" };
                const Color cols[SUB_COUNT] = { Color{170, 235, 120, 255}, Color{255, 170, 70, 255}, Color{110, 215, 255, 255} };
                for (int i = 0; i < SUB_COUNT; i++) {
                    DrawTextShadow(names[i], bx, by - 18, 16, cols[i]);
                    DrawRectangle(bx, by, bw, bh, Color{255, 255, 255, 40});
                    DrawRectangle(bx, by, (int)(bw * Clamp(sub[i].level, 0.0f, 1.0f)), bh, cols[i]);
                    by += 36;
                }
            }

            DrawTextShadow(trickRings ? "[T] Smoke rings: ON" : "[T] Smoke rings: off", (int)sw - 210, 16, 16, trickRings ? Color{255, 235, 170, 255} : Color{200, 200, 215, 150});

            if (showHelp) {
                const int x = 20, y = 16;
                DrawTextShadow("CHILL VOID", x, y, 24, WHITE);
                const Color hc{210, 210, 225, 220};
                DrawTextShadow("WASD move   Shift sprint   Mouse look   (you can stand on the bed)", x, y + 30, 16, hc);
                DrawTextShadow("1-5 equip (press again to switch carts / joints)   Q holster", x, y + 50, 16, hc);
                DrawTextShadow("Hold LEFT MOUSE to inhale / sip, release to finish   (joint: lights itself)", x, y + 70, 16, hc);
                DrawTextShadow("M inspect cart   T smoke rings   E talk / share / stash   R sober up", x, y + 90, 16, hc);
                DrawTextShadow("F1 hide help   ESC pause", x, y + 110, 16, hc);
            }

            if (paused) {
                DrawRectangle(0, 0, (int)sw, (int)sh, Color{0, 0, 0, 150});
                DrawTextCentered("PAUSED", cx, cyy - 50, 48, WHITE);
                DrawTextCentered("click or ESC to resume    -    Q to quit", cx, cyy + 14, 22, Color{220, 220, 235, 255});
            }
        EndDrawing();

        std::swap(accum, prev);
    }

    CloseWindow();
    return 0;
}
