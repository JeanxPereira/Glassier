#pragma once

// The property bag a glass filter carries (`CAFilter` inputs, `CA::Render::KeyValueArray` in QuartzCore). Apple keys
// entries by atom, and the atoms were renumbered between builds (AtomTable.md); Glassier keys them by the atom's
// name ("inputShadowOffset"), so no atom number is needed. A value the getters accept is a numeric vector; a key that
// is absent, or whose vector is shorter than the getter needs, answers the caller's default.

#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

namespace Glassier::Material::Filter {

// CA::Vec2<T>.
template <class T>
struct Vec2 {
    T x {};
    T y {};
};

class KeyValueArray {
public:
    // One entry per key: a key already present has its numbers replaced.
    void set_numbers(std::string_view key, std::vector<double> numbers);

    double get_float_key(std::string_view key, double default_value) const;
    int get_int_key(std::string_view key, int default_value) const;
    Vec2<double> get_vec2_key(std::string_view key, const Vec2<double>& default_value) const;
    // Writes the four numbers as floats into `out` and answers true; leaves `out` alone and answers false otherwise.
    bool get_float_color_key(std::string_view key, float out[4]) const;
    // The numbers of a key that holds exactly `count` of them, narrowed to floats into `out`; false otherwise.
    bool get_floats_key(std::string_view key, std::size_t count, float* out) const;

private:
    struct Entry {
        std::string key;
        std::vector<double> numbers;
    };
    std::vector<Entry> entries_;

    const Entry* numeric_value(std::string_view key, std::size_t at_least) const;
};

// The glass filter's derived radii: the keys that gate a radius and the radius itself.
double get_glass_filter_bleed_blur_radius(const KeyValueArray& kv);
double get_glass_filter_shadow_blur_radius(const KeyValueArray& kv);
double get_glass_filter_fill_radius(const KeyValueArray& kv);
double get_glass_filter_shadow_vibrancy_contribution(const KeyValueArray& kv);

} // namespace Glassier::Material::Filter
