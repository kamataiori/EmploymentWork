// ===============================================
// JuegoParticle GPU シミュレーション（コンピュートシェーダー）
// CPU の EmitterInstance::MakeParticle / UpdateParticles と同じ順番・同じ式で粒を計算する。
// 1 つのファイルで、ルート定数 gMode により処理を切り替える：
//   0 初期化 : 全部の粒を「空き」にする
//   1 発生   : 空きから取り出して初期化する（スレッド 0 は描画数を 0 に戻す）
//   2 更新   : 生きている粒を動かし、消えたら空きに戻し、生きていれば描画リストに積む
//   3 引数   : 描画リストの数を DrawInstanced の引数に書く
// #include を使わない単体ファイル（ホストのインクルード設定に依存しないため）
// ===============================================

#define MODE_INIT 0
#define MODE_EMIT 1
#define MODE_UPDATE 2
#define MODE_ARGS 3

#define THREADS 256
#define MAX_SPAWNS 4

// flags のビット（C++ 側 GpuSimFlag と同じ）
#define F_VELOCITY_RANDOM   (1u << 0)
#define F_OFFSET_RANDOM     (1u << 1)
#define F_SCALE_RANDOM      (1u << 2)
#define F_ROTATE_RANDOM     (1u << 3)
#define F_ROTSPEED_RANDOM   (1u << 4)
#define F_SCALESPEED_RANDOM (1u << 5)
#define F_LIFETIME_RANDOM   (1u << 6)
#define F_COLOR_RANDOM      (1u << 7)
#define F_SHAPE             (1u << 8)
#define F_OUTWARD_RANDOM    (1u << 9)
#define F_LOCAL_SPACE       (1u << 10)
#define F_RANDOM_POSITION   (1u << 11)
#define F_GRAVITY           (1u << 12)
#define F_DRAG              (1u << 13)
#define F_CURL              (1u << 14)
#define F_CURL_AS_FORCE     (1u << 15)
#define F_VORTEX            (1u << 16)
#define F_KILL_AT_CENTER    (1u << 17)
#define F_FLOOR             (1u << 18)
#define F_FLOOR_KILL        (1u << 19)
#define F_GRADIENT          (1u << 20)
#define F_FOLLOW_ROTATION   (1u << 21) // 出る位置のずれ・速度をエミッタの回転で回す

// 発生の形（SpawnShape と同じ並び）
#define SHAPE_SPHERE 0
#define SHAPE_SPHERE_SURFACE 1
#define SHAPE_DISC 2
#define SHAPE_CIRCLE 3
#define SHAPE_CONE 4

static const float kPi = 3.14159265f;
static const float kTwoPi = 6.28318531f;
static const float kVortexArriveDistance = 0.05f;
static const float kFloorRestSpeed = 0.3f;
static const float3 kNoiseScrollDirection = float3(1.0f, 0.7f, 1.3f);

struct Particle
{
    float3 position;
    float life;
    float3 velocity;
    float maxLife;
    float3 rotation;
    float alive;
    float3 rotationSpeed;
    float padding0;
    float3 scale;
    float padding1;
    float3 scaleSpeed;
    float padding2;
    float3 initialScale;
    float padding3;
    float4 initialColor;
    float4 color;
};

struct SimConstants
{
    uint4 counts;       // x=未使用 y=容量 z=乱数の種 w=flags
    uint4 counts2;      // x=発生の形 y=ノイズの種 z=グラデーションのキー数 w=未使用
    uint4 curveCounts;  // x=大きさ y=明るさ z=色の進み w=速さ
    uint4 curveCounts2; // x=カールの強さ
    uint4 spawnCounts;  // 発生のまとまり 4 つ分の数
    float4 spawnFrom[MAX_SPAWNS];
    float4 spawnTo[MAX_SPAWNS];
    float4 timeInfo;    // x=dt y=経過時間 z=±ばらつき幅 w=重力
    float4 emitterPos;
    float4 emitterRot;
    float4 velocity;    // w=速さの倍率
    float4 velocityMin;
    float4 velocityMax;
    float4 offset;
    float4 offsetMin;
    float4 offsetMax;
    float4 scale;       // w=大きさの倍率
    float4 scaleMin;
    float4 scaleMax;
    float4 rotate;
    float4 rotateMin;
    float4 rotateMax;
    float4 rotSpeed;
    float4 rotSpeedMin;
    float4 rotSpeedMax;
    float4 scaleSpeed;
    float4 scaleSpeedMin;
    float4 scaleSpeedMax;
    float4 lifetime;    // x=固定 y=最小 z=最大
    float4 color;
    float4 otherColor;
    float4 paramColor;
    float4 inheritedVelocity;
    float4 shape;       // x=半径 y=円すいの cos 下限 z=外向きの速さ
    float4 shapeOutward; // x=最小 y=最大
    float4 shapeRotate; // 形の傾き（ラジアン）
    float4 drag;        // x=強さ
    float4 curl;        // x=強さ y=細かさ z=流れる速さ
    float4 vortexCenter; // xyz=中心 w=回る速さ（周/秒）
    float4 vortexAxis;   // xyz=軸 w=中心へ向かう速さ
    float4 floorParams;  // x=床の高さ y=跳ね返り z=摩擦
    float4 scaleCurve[4];
    float4 colorCurve[4];
    float4 gradTimeCurve[4];
    float4 speedCurve[4];
    float4 curlCurve[4];
    float4 gradientT[2];
    float4 gradientColor[8];
};

ConstantBuffer<SimConstants> gSim : register(b0);

struct ModeConstants
{
    uint mode;
};
ConstantBuffer<ModeConstants> gMode : register(b1);

RWStructuredBuffer<Particle> gParticles : register(u0);
RWStructuredBuffer<uint> gFreeList : register(u1);
RWByteAddressBuffer gCounters : register(u2); // +0 空きの数 / +4 描画する数
RWStructuredBuffer<uint> gDrawList : register(u3);
RWByteAddressBuffer gArgs : register(u4);     // DrawInstanced の引数（4 つの uint）

static const uint kFreeCountOffset = 0;
static const uint kDrawCountOffset = 4;

bool HasFlag(uint flag)
{
    return (gSim.counts.w & flag) != 0;
}

// ----- 乱数 -----
uint Hash(uint x)
{
    x ^= x >> 16;
    x *= 0x7feb352du;
    x ^= x >> 15;
    x *= 0x846ca68bu;
    x ^= x >> 16;
    return x;
}

float NextRandom(inout uint state)
{
    state = Hash(state + 0x9e3779b9u);
    return (float)(state >> 8) * (1.0f / 16777216.0f);
}

float RandomRange(inout uint state, float a, float b)
{
    return lerp(a, b, NextRandom(state));
}

float3 Pick3(inout uint state, uint flag, float3 fixedValue, float3 minValue, float3 maxValue)
{
    if (!HasFlag(flag))
    {
        return fixedValue;
    }
    float x = RandomRange(state, minValue.x, maxValue.x);
    float y = RandomRange(state, minValue.y, maxValue.y);
    float z = RandomRange(state, minValue.z, maxValue.z);
    return float3(x, y, z);
}

// ----- 回転（CPU の RotateEuler と同じ：X → Y → Z） -----
float3 RotateEuler(float3 v, float3 r)
{
    float c = cos(r.x);
    float s = sin(r.x);
    v = float3(v.x, v.y * c - v.z * s, v.y * s + v.z * c);
    c = cos(r.y);
    s = sin(r.y);
    v = float3(v.x * c + v.z * s, v.y, -v.x * s + v.z * c);
    c = cos(r.z);
    s = sin(r.z);
    v = float3(v.x * c - v.y * s, v.x * s + v.y * c, v.z);
    return v;
}

float3 RotateAroundAxis(float3 v, float3 axis, float angle)
{
    float c = cos(angle);
    float s = sin(angle);
    return v * c + cross(axis, v) * s + axis * (dot(axis, v) * (1.0f - c));
}

// ----- カーブ（Curve1D::Evaluate と同じ。キーが無ければ 1） -----
float2 CurveKey(float4 keys[4], uint i)
{
    float4 pair = keys[i / 2];
    return (i % 2 == 0) ? pair.xy : pair.zw;
}

float EvaluateCurve(float4 keys[4], uint count, float t)
{
    if (count == 0)
    {
        return 1.0f;
    }
    float2 first = CurveKey(keys, 0);
    float2 last = CurveKey(keys, count - 1);
    if (t <= first.x)
    {
        return first.y;
    }
    if (t >= last.x)
    {
        return last.y;
    }
    for (uint i = 0; i + 1 < count; ++i)
    {
        float2 k0 = CurveKey(keys, i);
        float2 k1 = CurveKey(keys, i + 1);
        if (t >= k0.x && t <= k1.x && k1.x > k0.x)
        {
            return k0.y + (k1.y - k0.y) * ((t - k0.x) / (k1.x - k0.x));
        }
    }
    return 1.0f;
}

float GradientKeyT(uint i)
{
    float4 v = gSim.gradientT[i / 4];
    uint c = i % 4;
    return c == 0 ? v.x : (c == 1 ? v.y : (c == 2 ? v.z : v.w));
}

float4 EvaluateGradient(float t)
{
    uint count = gSim.counts2.z;
    if (count == 0)
    {
        return float4(1.0f, 1.0f, 1.0f, 1.0f);
    }
    if (t <= GradientKeyT(0))
    {
        return gSim.gradientColor[0];
    }
    if (t >= GradientKeyT(count - 1))
    {
        return gSim.gradientColor[count - 1];
    }
    for (uint i = 0; i + 1 < count; ++i)
    {
        float t0 = GradientKeyT(i);
        float t1 = GradientKeyT(i + 1);
        if (t >= t0 && t <= t1 && t1 > t0)
        {
            return lerp(gSim.gradientColor[i], gSim.gradientColor[i + 1], (t - t0) / (t1 - t0));
        }
    }
    return gSim.gradientColor[count - 1];
}

// ----- カールノイズ（Core/CurlNoise.cpp と同じ） -----
static const uint kHashPrimeX = 0x8da6b343u;
static const uint kHashPrimeY = 0xd8163841u;
static const uint kHashPrimeZ = 0xcb1ab31fu;
static const uint kPotentialSeedStep = 0x68e31da4u;
static const float kCurlNormalize = 0.6f;

float3 CornerGradient(int x, int y, int z, uint seed)
{
    uint h = seed;
    h ^= (uint)x * kHashPrimeX;
    h ^= (uint)y * kHashPrimeY;
    h ^= (uint)z * kHashPrimeZ;
    h ^= h >> 16;
    h *= 0x85ebca6bu;
    h ^= h >> 13;
    h *= 0xc2b2ae35u;
    h ^= h >> 16;
    uint i = h % 12;
    // Perlin の 12 方向（立方体の辺の中点）
    if (i == 0) return float3(1, 1, 0);
    if (i == 1) return float3(-1, 1, 0);
    if (i == 2) return float3(1, -1, 0);
    if (i == 3) return float3(-1, -1, 0);
    if (i == 4) return float3(1, 0, 1);
    if (i == 5) return float3(-1, 0, 1);
    if (i == 6) return float3(1, 0, -1);
    if (i == 7) return float3(-1, 0, -1);
    if (i == 8) return float3(0, 1, 1);
    if (i == 9) return float3(0, -1, 1);
    if (i == 10) return float3(0, 1, -1);
    return float3(0, -1, -1);
}

float Fade(float t)
{
    return t * t * t * (t * (t * 6.0f - 15.0f) + 10.0f);
}

float FadeDerivative(float t)
{
    float s = t * (t - 1.0f);
    return 30.0f * s * s;
}

float Blend8(float ux, float uy, float uz, float a, float b, float c, float d, float e, float f, float g, float h)
{
    return a + ux * (b - a) + uy * (c - a) + uz * (d - a) +
        ux * uy * (a - b - c + e) + uy * uz * (a - c - d + g) + uz * ux * (a - b - d + f) +
        ux * uy * uz * (-a + b + c - e + d - f - g + h);
}

float3 NoiseGradient(float3 p, uint seed)
{
    float3 fl = floor(p);
    int ix = (int)fl.x;
    int iy = (int)fl.y;
    int iz = (int)fl.z;
    float x = p.x - fl.x;
    float y = p.y - fl.y;
    float z = p.z - fl.z;

    float3 ga = CornerGradient(ix, iy, iz, seed);
    float3 gb = CornerGradient(ix + 1, iy, iz, seed);
    float3 gc = CornerGradient(ix, iy + 1, iz, seed);
    float3 gd = CornerGradient(ix, iy, iz + 1, seed);
    float3 ge = CornerGradient(ix + 1, iy + 1, iz, seed);
    float3 gf = CornerGradient(ix + 1, iy, iz + 1, seed);
    float3 gg = CornerGradient(ix, iy + 1, iz + 1, seed);
    float3 gh = CornerGradient(ix + 1, iy + 1, iz + 1, seed);

    float va = dot(ga, float3(x, y, z));
    float vb = dot(gb, float3(x - 1.0f, y, z));
    float vc = dot(gc, float3(x, y - 1.0f, z));
    float vd = dot(gd, float3(x, y, z - 1.0f));
    float ve = dot(ge, float3(x - 1.0f, y - 1.0f, z));
    float vf = dot(gf, float3(x - 1.0f, y, z - 1.0f));
    float vg = dot(gg, float3(x, y - 1.0f, z - 1.0f));
    float vh = dot(gh, float3(x - 1.0f, y - 1.0f, z - 1.0f));

    float ux = Fade(x);
    float uy = Fade(y);
    float uz = Fade(z);

    float k1 = vb - va;
    float k2 = vc - va;
    float k3 = vd - va;
    float k4 = va - vb - vc + ve;
    float k5 = va - vc - vd + vg;
    float k6 = va - vb - vd + vf;
    float k7 = -va + vb + vc - ve + vd - vf - vg + vh;

    float dux = FadeDerivative(x);
    float duy = FadeDerivative(y);
    float duz = FadeDerivative(z);
    float3 g;
    g.x = Blend8(ux, uy, uz, ga.x, gb.x, gc.x, gd.x, ge.x, gf.x, gg.x, gh.x) + dux * (k1 + k4 * uy + k6 * uz + k7 * uy * uz);
    g.y = Blend8(ux, uy, uz, ga.y, gb.y, gc.y, gd.y, ge.y, gf.y, gg.y, gh.y) + duy * (k2 + k4 * ux + k5 * uz + k7 * ux * uz);
    g.z = Blend8(ux, uy, uz, ga.z, gb.z, gc.z, gd.z, ge.z, gf.z, gg.z, gh.z) + duz * (k3 + k5 * uy + k6 * ux + k7 * ux * uy);
    return g;
}

float3 CurlNoise(float3 p, uint seed)
{
    float3 g1 = NoiseGradient(p, seed);
    float3 g2 = NoiseGradient(p, seed + kPotentialSeedStep);
    float3 g3 = NoiseGradient(p, seed + kPotentialSeedStep * 2u);
    return float3(g3.y - g2.z, g1.z - g3.x, g2.x - g1.y) * kCurlNormalize;
}

// ----- 発生の形（EmitterInstance::SampleShape と同じ） -----
void SampleShape(inout uint rng, out float3 offset, out float3 direction)
{
    float angle = RandomRange(rng, 0.0f, kTwoPi);
    float radius = gSim.shape.x;
    uint shape = gSim.counts2.x;
    if (shape == SHAPE_SPHERE || shape == SHAPE_SPHERE_SURFACE)
    {
        float y = RandomRange(rng, -1.0f, 1.0f);
        float r = sqrt(max(0.0f, 1.0f - y * y));
        direction = float3(r * cos(angle), y, r * sin(angle));
        float len = shape == SHAPE_SPHERE ? radius * pow(abs(NextRandom(rng)), 1.0f / 3.0f) : radius;
        offset = direction * len;
    }
    else if (shape == SHAPE_DISC || shape == SHAPE_CIRCLE)
    {
        direction = float3(cos(angle), 0.0f, sin(angle));
        float len = shape == SHAPE_DISC ? radius * sqrt(NextRandom(rng)) : radius;
        offset = direction * len;
    }
    else
    {
        float baseAngle = RandomRange(rng, 0.0f, kTwoPi);
        float baseRadius = radius * sqrt(NextRandom(rng));
        offset = float3(baseRadius * cos(baseAngle), 0.0f, baseRadius * sin(baseAngle));
        float cosTheta = RandomRange(rng, gSim.shape.y, 1.0f);
        float sinTheta = sqrt(max(0.0f, 1.0f - cosTheta * cosTheta));
        direction = float3(sinTheta * cos(angle), cosTheta, sinTheta * sin(angle));
    }
    offset = RotateEuler(RotateEuler(offset, gSim.shapeRotate.xyz), gSim.emitterRot.xyz);
    direction = RotateEuler(RotateEuler(direction, gSim.shapeRotate.xyz), gSim.emitterRot.xyz);
}

// ----- 処理 -----
void Initialize(uint id)
{
    uint capacity = gSim.counts.y;
    if (id >= capacity)
    {
        return;
    }
    Particle p = (Particle)0;
    gParticles[id] = p;
    // 空きリストは後ろから取り出すので、0 番から順に使われるよう逆順に積む
    gFreeList[id] = capacity - 1 - id;
    if (id == 0)
    {
        gCounters.Store(kFreeCountOffset, capacity);
        gCounters.Store(kDrawCountOffset, 0);
    }
}

void Emit(uint id)
{
    if (id == 0)
    {
        gCounters.Store(kDrawCountOffset, 0);
    }

    // どのまとまりの何番目か
    uint index = id;
    uint entry = MAX_SPAWNS;
    uint counts[MAX_SPAWNS] = { gSim.spawnCounts.x, gSim.spawnCounts.y, gSim.spawnCounts.z, gSim.spawnCounts.w };
    [unroll]
    for (uint k = 0; k < MAX_SPAWNS; ++k)
    {
        if (entry == MAX_SPAWNS)
        {
            if (index < counts[k])
            {
                entry = k;
            }
            else
            {
                index -= counts[k];
            }
        }
    }
    if (entry == MAX_SPAWNS)
    {
        return;
    }

    // 空きを1つ取り出す（足りなければ出さない。0 から引くと負になるので戻す）
    uint previous;
    gCounters.InterlockedAdd(kFreeCountOffset, 0xffffffffu, previous);
    if (asint(previous) <= 0)
    {
        uint ignored;
        gCounters.InterlockedAdd(kFreeCountOffset, 1u, ignored);
        return;
    }
    uint slot = gFreeList[previous - 1];

    uint rng = Hash(gSim.counts.z ^ Hash(id + 1));
    uint count = counts[entry];
    float along = count > 1 ? (float)index / (float)(count - 1) : 0.0f;
    float3 origin = lerp(gSim.spawnFrom[entry].xyz, gSim.spawnTo[entry].xyz, along);

    Particle p = (Particle)0;
    float3 pos = HasFlag(F_LOCAL_SPACE) ? origin - gSim.emitterPos.xyz : origin;
    if (HasFlag(F_RANDOM_POSITION))
    {
        float extent = gSim.timeInfo.z;
        float rx = RandomRange(rng, -extent, extent);
        float ry = RandomRange(rng, -extent, extent);
        float rz = RandomRange(rng, -extent, extent);
        pos += float3(rx, ry, rz);
    }
    float3 offset = Pick3(rng, F_OFFSET_RANDOM, gSim.offset.xyz, gSim.offsetMin.xyz, gSim.offsetMax.xyz);
    pos += HasFlag(F_FOLLOW_ROTATION) ? RotateEuler(offset, gSim.emitterRot.xyz) : offset;

    float3 outward = float3(0.0f, 0.0f, 0.0f);
    if (HasFlag(F_SHAPE))
    {
        float3 shapeOffset;
        float3 direction;
        SampleShape(rng, shapeOffset, direction);
        pos += shapeOffset;
        float speed = HasFlag(F_OUTWARD_RANDOM) ? RandomRange(rng, gSim.shapeOutward.x, gSim.shapeOutward.y) : gSim.shape.z;
        outward = direction * speed;
    }
    p.position = pos;

    float size = gSim.scale.w;
    p.scale = Pick3(rng, F_SCALE_RANDOM, gSim.scale.xyz, gSim.scaleMin.xyz, gSim.scaleMax.xyz) * size;
    p.rotation = Pick3(rng, F_ROTATE_RANDOM, gSim.rotate.xyz, gSim.rotateMin.xyz, gSim.rotateMax.xyz);
    float4 color = gSim.color;
    if (HasFlag(F_COLOR_RANDOM))
    {
        color = lerp(gSim.color, gSim.otherColor, NextRandom(rng));
    }
    p.initialScale = p.scale;
    p.initialColor = color;
    p.color = color * gSim.paramColor;

    float3 velocity = Pick3(rng, F_VELOCITY_RANDOM, gSim.velocity.xyz, gSim.velocityMin.xyz, gSim.velocityMax.xyz);
    if (HasFlag(F_FOLLOW_ROTATION))
    {
        velocity = RotateEuler(velocity, gSim.emitterRot.xyz);
    }
    p.velocity = (velocity + outward) * gSim.velocity.w + gSim.inheritedVelocity.xyz;
    p.rotationSpeed = Pick3(rng, F_ROTSPEED_RANDOM, gSim.rotSpeed.xyz, gSim.rotSpeedMin.xyz, gSim.rotSpeedMax.xyz);
    p.scaleSpeed = Pick3(rng, F_SCALESPEED_RANDOM, gSim.scaleSpeed.xyz, gSim.scaleSpeedMin.xyz, gSim.scaleSpeedMax.xyz) * size;

    p.life = 0.0f;
    p.maxLife = HasFlag(F_LIFETIME_RANDOM) ? RandomRange(rng, gSim.lifetime.y, gSim.lifetime.z) : gSim.lifetime.x;
    p.alive = 1.0f;
    gParticles[slot] = p;
}

void Kill(uint id, Particle p)
{
    p.alive = 0.0f;
    gParticles[id] = p;
    uint previous;
    gCounters.InterlockedAdd(kFreeCountOffset, 1u, previous);
    gFreeList[previous] = id;
}

void UpdateParticle(uint id)
{
    if (id >= gSim.counts.y)
    {
        return;
    }
    Particle p = gParticles[id];
    if (p.alive < 0.5f)
    {
        return;
    }

    float dt = gSim.timeInfo.x;
    p.life += dt;
    if (p.life >= p.maxLife)
    {
        Kill(id, p);
        return;
    }
    float age = p.maxLife > 0.0f ? p.life / p.maxLife : 1.0f;

    // 移動（位置は今の速度で進め、その後で速度に力を加える）
    float3 flow = float3(0.0f, 0.0f, 0.0f);
    if (HasFlag(F_CURL))
    {
        float3 samplePos = p.position * gSim.curl.y + kNoiseScrollDirection * (gSim.timeInfo.y * gSim.curl.z);
        float3 c = CurlNoise(samplePos, gSim.counts2.y) * (gSim.curl.x * EvaluateCurve(gSim.curlCurve, gSim.curveCounts2.x, age));
        if (HasFlag(F_CURL_AS_FORCE))
        {
            p.velocity += c * dt;
        }
        else
        {
            flow = c;
        }
    }
    p.position += (p.velocity * EvaluateCurve(gSim.speedCurve, gSim.curveCounts.w, age) + flow) * dt;

    // 渦・引き寄せ
    if (HasFlag(F_VORTEX))
    {
        float3 center = gSim.vortexCenter.xyz;
        float3 axis = gSim.vortexAxis.xyz;
        float orbit = gSim.vortexCenter.w;
        float pull = gSim.vortexAxis.w;
        if (orbit != 0.0f)
        {
            float angle = orbit * kTwoPi * dt;
            p.position = center + RotateAroundAxis(p.position - center, axis, angle);
            p.velocity = RotateAroundAxis(p.velocity, axis, angle);
        }
        float3 toCenter = center - p.position;
        float distance = length(toCenter);
        if (pull != 0.0f && distance > 0.0f)
        {
            float step = pull * dt;
            p.position = step >= distance ? center : p.position + toCenter * (step / distance);
        }
        if (HasFlag(F_KILL_AT_CENTER) && length(center - p.position) <= kVortexArriveDistance)
        {
            Kill(id, p);
            return;
        }
    }

    // 床（動いた直後・今回の重力を足す前）
    if (HasFlag(F_FLOOR) && p.position.y < gSim.floorParams.x)
    {
        p.position.y = gSim.floorParams.x;
        if (HasFlag(F_FLOOR_KILL))
        {
            Kill(id, p);
            return;
        }
        if (p.velocity.y < 0.0f)
        {
            float bounced = -p.velocity.y * saturate(gSim.floorParams.y);
            p.velocity.y = bounced < kFloorRestSpeed ? 0.0f : bounced;
            float keep = 1.0f - saturate(gSim.floorParams.z);
            p.velocity.x *= keep;
            p.velocity.z *= keep;
        }
    }

    if (HasFlag(F_GRAVITY))
    {
        p.velocity.y += gSim.timeInfo.w * dt;
    }
    if (HasFlag(F_DRAG))
    {
        p.velocity *= exp(-gSim.drag.x * dt);
    }

    // 回転・大きさ
    p.rotation += p.rotationSpeed * dt;
    p.scale += p.scaleSpeed * dt;
    if (gSim.curveCounts.x > 0)
    {
        p.scale = p.initialScale * EvaluateCurve(gSim.scaleCurve, gSim.curveCounts.x, age);
    }

    // 色：時間カーブでグラデーション位置 → グラデーション → 強さカーブ → 再生ごとの色
    float gradientT = age;
    if (gSim.curveCounts.z > 0)
    {
        gradientT = EvaluateCurve(gSim.gradTimeCurve, gSim.curveCounts.z, age);
    }
    gradientT = saturate(gradientT);
    float4 color = p.initialColor;
    if (HasFlag(F_GRADIENT))
    {
        color = EvaluateGradient(gradientT);
    }
    if (gSim.curveCounts.y > 0)
    {
        color *= EvaluateCurve(gSim.colorCurve, gSim.curveCounts.y, age);
    }
    p.color = color * gSim.paramColor;
    gParticles[id] = p;

    uint drawIndex;
    gCounters.InterlockedAdd(kDrawCountOffset, 1u, drawIndex);
    gDrawList[drawIndex] = id;
}

void WriteArgs(uint id)
{
    if (id != 0)
    {
        return;
    }
    // VertexCountPerInstance はメッシュごとに C++ が counts.x に入れる
    gArgs.Store4(0, uint4(gSim.counts.x, gCounters.Load(kDrawCountOffset), 0, 0));
}

[numthreads(THREADS, 1, 1)]
void main(uint3 dispatchId : SV_DispatchThreadID)
{
    uint id = dispatchId.x;
    uint mode = gMode.mode;
    if (mode == MODE_INIT)
    {
        Initialize(id);
    }
    else if (mode == MODE_EMIT)
    {
        Emit(id);
    }
    else if (mode == MODE_UPDATE)
    {
        UpdateParticle(id);
    }
    else
    {
        WriteArgs(id);
    }
}
