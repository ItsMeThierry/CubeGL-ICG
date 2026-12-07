// Unico ponto do projeto que define a implementacao do FastNoiseLite.
// Sem isso, o linker reclama de simbolos indefinidos.
#define FNL_IMPL
#include "FastNoiseLite.h"

#include "noise_field.h"

namespace {

std::uint32_t derive_seed(std::uint32_t base, std::uint32_t salt) {
    std::uint32_t h = base ^ salt;
    h ^= h >> 16;
    h *= 0x7feb352dU;
    h ^= h >> 15;
    h *= 0x846ca68bU;
    h ^= h >> 16;
    return h;
}

float sample_noise_2d(const FastNoiseLite& n, float x, float y) {
    return const_cast<FastNoiseLite&>(n).GetNoise(x, y);
}

float sample_noise_3d(const FastNoiseLite& n, float x, float y, float z) {
    return const_cast<FastNoiseLite&>(n).GetNoise(x, y, z);
}

void configure_noise(FastNoiseLite& n, std::uint32_t seed,
                     float freq, int octaves) {
    n.SetSeed(static_cast<int>(seed));
    n.SetNoiseType(FastNoiseLite::NoiseType_Perlin);
    n.SetFrequency(freq);
    n.SetFractalType(FastNoiseLite::FractalType_FBm);
    n.SetFractalOctaves(octaves);
}

} // namespace

NoiseField::NoiseField() = default;
NoiseField::~NoiseField() = default;

void NoiseField::init(const Config& cfg) {
    noise_cont_        = std::make_unique<FastNoiseLite>();
    noise_eros_        = std::make_unique<FastNoiseLite>();
    noise_temp_        = std::make_unique<FastNoiseLite>();
    noise_rel_         = std::make_unique<FastNoiseLite>();
    noise_caves_large_ = std::make_unique<FastNoiseLite>();
    noise_tunnel_a_    = std::make_unique<FastNoiseLite>();
    noise_tunnel_b_    = std::make_unique<FastNoiseLite>();

    const auto& R = cfg.noise;
    configure_noise(*noise_cont_,
                    derive_seed(cfg.seed, 0x9E3779B9u),
                    R.continental.frequency, R.continental.octaves);
    configure_noise(*noise_eros_,
                    derive_seed(cfg.seed, 0x85EBCA6Bu),
                    R.erosion.frequency, R.erosion.octaves);
    configure_noise(*noise_temp_,
                    derive_seed(cfg.seed, 0xC2B2AE35u),
                    R.temperature.frequency, R.temperature.octaves);
    configure_noise(*noise_rel_,
                    derive_seed(cfg.seed, 0x27D4EB2Fu),
                    R.relief.frequency, R.relief.octaves);
    configure_noise(*noise_caves_large_,
                    derive_seed(cfg.seed, 0x517CC1B7u),
                    R.caves_large.frequency, R.caves_large.octaves);
    configure_noise(*noise_tunnel_a_,
                    derive_seed(cfg.seed, 0x2C1B3C6Du),
                    R.tunnels.frequency, R.tunnels.octaves);
    configure_noise(*noise_tunnel_b_,
                    derive_seed(cfg.seed, 0x297A2D39u),
                    R.tunnels.frequency, R.tunnels.octaves);
}

float NoiseField::sample_continentalidade(float wx, float wz) const {
    return sample_noise_2d(*noise_cont_, wx, wz);
}

float NoiseField::sample_erosao(float wx, float wz) const {
    return sample_noise_2d(*noise_eros_, wx, wz);
}

float NoiseField::sample_temperatura(float wx, float wz) const {
    return sample_noise_2d(*noise_temp_, wx, wz);
}

float NoiseField::sample_relevo(float wx, float wz) const {
    return sample_noise_2d(*noise_rel_, wx, wz);
}

float NoiseField::sample_caves_large(float wx, float wy, float wz) const {
    return sample_noise_3d(*noise_caves_large_, wx, wy, wz);
}

float NoiseField::sample_tunnel_a(float wx, float wy, float wz) const {
    return sample_noise_3d(*noise_tunnel_a_, wx, wy, wz);
}

float NoiseField::sample_tunnel_b(float wx, float wy, float wz) const {
    return sample_noise_3d(*noise_tunnel_b_, wx, wy, wz);
}

float NoiseField::eval_curve(const std::vector<std::pair<float, float>>& c,
                            float x) {
    if (c.empty()) return 0.0f;
    if (c.size() == 1) return c[0].second;
    if (x <= c.front().first) return c.front().second;
    if (x >= c.back().first)  return c.back().second;

    for (std::size_t i = 0; i + 1 < c.size(); ++i) {
        const float x0 = c[i].first,     y0 = c[i].second;
        const float x1 = c[i + 1].first, y1 = c[i + 1].second;
        if (x >= x0 && x <= x1) {
            if (x1 == x0) return y0;
            const float t = (x - x0) / (x1 - x0);
            return y0 + t * (y1 - y0);
        }
    }
    return c.back().second;
}

float NoiseField::clamp_unit(float v) {
    if (v < -1.0f) return -1.0f;
    if (v >  1.0f) return  1.0f;
    return v;
}

float NoiseField::lerp1d(float a, float b, float t) {
    return a + t * (b - a);
}

float NoiseField::trilerp(float c000, float c100, float c010, float c110,
                        float c001, float c101, float c011, float c111,
                        float tx, float ty, float tz) {
    const float c00 = lerp1d(c000, c100, tx);
    const float c10 = lerp1d(c010, c110, tx);
    const float c01 = lerp1d(c001, c101, tx);
    const float c11 = lerp1d(c011, c111, tx);

    const float c0 = lerp1d(c00, c10, ty);
    const float c1 = lerp1d(c01, c11, ty);

    return lerp1d(c0, c1, tz);
}