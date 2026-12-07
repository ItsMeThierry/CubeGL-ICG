#pragma once

#include "config.h"

#include <cstdint>
#include <memory>
#include <utility>
#include <vector>

class FastNoiseLite;

class NoiseField {
public:
    NoiseField();
    ~NoiseField();

    NoiseField(const NoiseField&) = delete;
    NoiseField& operator=(const NoiseField&) = delete;

    void init(const Config& cfg);

    float sample_continentalidade(float wx, float wz) const;
    float sample_erosao(float wx, float wz) const;
    float sample_temperatura(float wx, float wz) const;
    float sample_relevo(float wx, float wz) const;

    float sample_caves_large(float wx, float wy, float wz) const;
    float sample_tunnel_a(float wx, float wy, float wz) const;
    float sample_tunnel_b(float wx, float wy, float wz) const;

    static float eval_curve(const std::vector<std::pair<float, float>>& c, float x);
    static float clamp_unit(float v);
    static float lerp1d(float a, float b, float t);
    static float trilerp(float c000, float c100, float c010, float c110,
                         float c001, float c101, float c011, float c111,
                         float tx, float ty, float tz);

private:
    std::unique_ptr<FastNoiseLite> noise_cont_;
    std::unique_ptr<FastNoiseLite> noise_eros_;
    std::unique_ptr<FastNoiseLite> noise_temp_;
    std::unique_ptr<FastNoiseLite> noise_rel_;
    std::unique_ptr<FastNoiseLite> noise_caves_large_;
    std::unique_ptr<FastNoiseLite> noise_tunnel_a_;
    std::unique_ptr<FastNoiseLite> noise_tunnel_b_;
};