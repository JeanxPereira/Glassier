#include <GlassierApp/GlassPreference.h>

#include <Glassier/Components/GlassPreference.h>
#include <Glassier/Material/GlassRecipe.h>
#include <Glassier/Platform/Preferences.h>

#include <cstdlib>
#include <mutex>
#include <optional>
#include <utility>
#include <vector>

namespace Glassier::App {

namespace {

std::mutex watchersMutex;
std::vector<std::pair<std::size_t, std::function<void()>>> watchers;
std::size_t nextWatcher = 0;

//@own: every watcher called, outside the lock
void Notify() {
    std::vector<std::function<void()>> called;
    {
        std::lock_guard<std::mutex> lock(watchersMutex);
        for (const auto& [id, watcher] : watchers) called.push_back(watcher);
    }
    for (const auto& watcher : called) watcher();
}

//@own: the process's glass at an amount (the resolved amount(x)); true when it changed
bool SetAmount(float amount) {
    const std::optional<Material::Recipe::GlassDiffusionValue> now = Material::Recipe::SystemGlassDiffusion();
    if (now && !now->IsCase && now->Amount == amount) return false;
    Material::Recipe::SetSystemGlassDiffusion({amount, false});
    return true;
}

} // namespace

//@re D AppKit sub_18B4EF760
float GlassTintAmount() {
    // A Float, an NSNumber's floatValue, or a String's; absent, NSGlassEffectView.Legibility.apply(to:)'s 0.5.
    const std::optional<Asset::Value> value = Platform::Preferences::CopyValue(Platform::Preferences::kGlobalDomain, kGlassTintAmountKey);
    if (!value) return Components::GlassTintAmountDefault;
    switch (value->kind) {
    case Asset::Value::Kind::Real: return static_cast<float>(value->real);
    case Asset::Value::Kind::Integer: return static_cast<float>(value->integer);
    case Asset::Value::Kind::Boolean: return value->boolean ? 1.0f : 0.0f;
    case Asset::Value::Kind::String: return std::strtof(value->text.c_str(), nullptr);
    default: return Components::GlassTintAmountDefault;
    }
}

//@re D AppKit sub_18B4C4D48
void FollowGlassPreference() {
    // The observer of kSLSCoordinatedGlassAppearanceSettingsChangeNotificationName: the default read again on another program's write.
    static std::once_flag once;
    std::call_once(once, [] {
        SetAmount(GlassTintAmount());
        Platform::Preferences::Watch([] {
            if (SetAmount(GlassTintAmount())) Notify();
        });
    });
}

//@own: a watcher kept
std::size_t WatchGlassPreference(std::function<void()> changed) {
    std::lock_guard<std::mutex> lock(watchersMutex);
    watchers.emplace_back(++nextWatcher, std::move(changed));
    return nextWatcher;
}

//@own: a watcher dropped
void UnwatchGlassPreference(std::size_t id) {
    std::lock_guard<std::mutex> lock(watchersMutex);
    std::erase_if(watchers, [id](const auto& each) { return each.first == id; });
}

//@re D AppKit NSGlassEffectView.Legibility.previewSystemLegibility(_:)
void PreviewGlassTintAmount(float amount) {
    if (SetAmount(amount)) Notify();
}

//@re D AppKit NSGlassEffectView.Legibility.setSystemLegibility(_:completionHandler:)
bool CommitGlassTintAmount(float amount, std::string* error) {
    Asset::Value value;
    value.kind = Asset::Value::Kind::Real;
    value.real = amount;
    if (!Platform::Preferences::SetValue(Platform::Preferences::kGlobalDomain, kGlassTintAmountKey, value, error)) return false;
    if (SetAmount(amount)) Notify();
    return true;
}

} // namespace Glassier::App
