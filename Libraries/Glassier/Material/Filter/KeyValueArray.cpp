#include <Glassier/Material/KeyValueArray.h>

#include <limits>
#include <utility>

namespace Glassier::Material::Filter {

//@own: the store a filter's keys are written into (Apple fills its array from the CAFilter's attributes); keyed by name
void KeyValueArray::set_numbers(std::string_view key, std::vector<double> numbers) {
    for (Entry& entry : entries_) {
        if (entry.key == key) {
            entry.numbers = std::move(numbers);
            return;
        }
    }
    entries_.push_back(Entry {std::string(key), std::move(numbers)});
}

//@own: find_named_object_ searches the entries for an atom; Glassier searches them for the atom's name
const KeyValueArray::Entry* KeyValueArray::numeric_value(std::string_view key, std::size_t at_least) const {
    for (const Entry& entry : entries_) {
        if (entry.key == key) {
            return entry.numbers.size() < at_least ? nullptr : &entry;
        }
    }
    return nullptr;
}

//@re D QuartzCore CA::Render::KeyValueArray::get_float_key
double KeyValueArray::get_float_key(std::string_view key, double default_value) const {
    const Entry* e = numeric_value(key, 1);
    if (e != nullptr) {
        return e->numbers[0];
    }
    return default_value;
}

//@re D QuartzCore CA::Render::KeyValueArray::get_int_key
int KeyValueArray::get_int_key(std::string_view key, int default_value) const {
    const Entry* e = numeric_value(key, 1);
    if (e != nullptr) {
        // fcvtzs: truncates toward zero, saturates, and turns a NaN into 0.
        const double d = e->numbers[0];
        if (d != d) {
            return 0;
        }
        if (d >= 2147483648.0) {
            return std::numeric_limits<int>::max();
        }
        if (d <= -2147483649.0) {
            return std::numeric_limits<int>::min();
        }
        return static_cast<int>(d);
    }
    return default_value;
}

//@re D QuartzCore CA::Render::KeyValueArray::get_vec2_key
Vec2<double> KeyValueArray::get_vec2_key(std::string_view key, const Vec2<double>& default_value) const {
    const Entry* e = numeric_value(key, 2);
    if (e != nullptr) {
        return Vec2<double> {e->numbers[0], e->numbers[1]};
    }
    return default_value;
}

// get_filter_color_matrix's read of a value of type byte 0x3F and exactly `count` numbers (QuadNode26B131.md).
//@re D QuartzCore __ZN2CA3OGL23get_filter_color_matrixEPKNS_6Render6FilterERNS_11ColorMatrixE
bool KeyValueArray::get_floats_key(std::string_view key, std::size_t count, float* out) const {
    const Entry* e = numeric_value(key, count);
    if (e == nullptr || e->numbers.size() != count) return false;
    for (std::size_t i = 0; i < count; ++i) out[i] = static_cast<float>(e->numbers[i]);
    return true;
}

//@re D QuartzCore CA::Render::KeyValueArray::get_float_color_key
bool KeyValueArray::get_float_color_key(std::string_view key, float out[4]) const {
    const Entry* e = numeric_value(key, 4);
    if (e == nullptr) {
        return false;
    }
    out[0] = static_cast<float>(e->numbers[0]);
    out[1] = static_cast<float>(e->numbers[1]);
    out[2] = static_cast<float>(e->numbers[2]);
    out[3] = static_cast<float>(e->numbers[3]);
    return true;
}

//@re D QuartzCore CA::Render::get_glass_filter_bleed_blur_radius
double get_glass_filter_bleed_blur_radius(const KeyValueArray& kv) {
    const double bleed_opacity = kv.get_float_key("inputBleedOpacity", 1.0);
    if (bleed_opacity > 0.0) {
        return kv.get_float_key("inputBleedBlurRadius", 100.0) * 0.5;
    }
    return 0.0;
}

//@re D QuartzCore CA::Render::get_glass_filter_shadow_blur_radius
double get_glass_filter_shadow_blur_radius(const KeyValueArray& kv) {
    const double vibrancy = get_glass_filter_shadow_vibrancy_contribution(kv);
    if (vibrancy > 0.0) {
        return kv.get_float_key("inputShadowBlurRadius", 25.0) * 0.5;
    }
    return 0.0;
}

//@re D QuartzCore CA::Render::get_glass_filter_fill_radius
double get_glass_filter_fill_radius(const KeyValueArray& kv) {
    if (kv.get_float_key("inputBlurFillDarkenOpacity", 0.0) <= 0.0 &&
        kv.get_float_key("inputBlurFillLightenOpacity", 0.0) <= 0.0 &&
        kv.get_float_key("inputBlurFillNormalOpacity", 0.0) <= 0.0) {
        return 0.0;
    }
    return kv.get_float_key("inputBlurFillBlurRadius", 0.0);
}

//@re D QuartzCore CA::Render::get_glass_filter_shadow_vibrancy_contribution
double get_glass_filter_shadow_vibrancy_contribution(const KeyValueArray& kv) {
    if (kv.get_float_key("inputShadowOpacity", 1.0) <= 0.0) {
        return 0.0;
    }
    return kv.get_float_key("inputShadowVibrancyContribution", 1.0);
}

} // namespace Glassier::Material::Filter
