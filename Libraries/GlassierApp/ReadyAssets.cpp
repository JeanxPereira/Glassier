#include <GlassierApp/AlertWindow.h>
#include <GlassierApp/App.h>

#include <Glassier/Asset/Locations.h>
#include <GlassierAppWords/Strings.h>
#include <Shard/Shard.h>

#include <atomic>
#include <cstdint>
#include <fstream>
#include <iterator>
#include <memory>
#include <system_error>
#include <thread>
#include <utility>

namespace Glassier::App {

using namespace GlassierAppWords;

namespace {

std::string Text(const std::filesystem::path& file) {
    std::ifstream in(file, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

std::string Megabytes(std::uint64_t bytes) { return std::to_string((bytes + 999'999) / 1'000'000); }

// The system's font, or the desktop's own while that is still to come.
std::filesystem::path Font(const std::filesystem::path& root) {
    std::error_code ignored;
    if (const std::filesystem::path font = Asset::SystemFont(root); std::filesystem::exists(font, ignored)) return font;
    return DesktopFont();
}

// The system's alert, which asks, shows how far the download is, and says what went wrong.
class Download {
public:
    Download(std::string_view program, const Shard::Recipe& missing, const std::filesystem::path& root)
        : name_(program), missing_(missing), root_(root), weight_(Shard::Weight(missing)), icon_(OwnIcon()) {}
    ~Download() { Stop(); }
    Download(const Download&) = delete;
    Download& operator=(const Download&) = delete;

    // Whether everything arrived; false with `error` empty when the person would not have it.
    bool Run(std::string* error) {
        AlertWindow::Options options;
        options.program = name_, options.font = Font(root_), options.assets = root_;
        options.appearance = SystemAppearance(), options.reduceMotion = SystemReduceMotion();
        options.step = [this] { Step(); };
        window_ = AlertWindow::Create(std::move(options), Asking(), error);
        const bool shown = window_ && window_->Run(error) == 0;
        Stop();
        window_.reset();
        return shown && made_;
    }

private:
    Components::AlertContent Page(std::string message, std::string informative) const {
        Components::AlertContent page;
        page.icon = icon_, page.iconKey = "program", page.message = std::move(message), page.informative = std::move(informative);
        return page;
    }
    Components::AlertButton Cancel() {
        return {"Cancel"_localized, [this] {
                    progress_.stop = true;
                    window_->Close(true);
                }};
    }

    Components::AlertContent Asking() {
        Components::AlertContent page = Page("%@ needs a few files of macOS"_localized(name_), "Its text, icons and controls are Apple's own. Only what %@ uses is downloaded from Apple, this once: %@ MB."_localized(name_, Megabytes(weight_)));
        page.buttons = {{"Download"_localized, [this] { Start(); }}, Cancel()};
        return page;
    }

    Components::AlertContent Working() {
        Components::AlertContent page = Page("Downloading from Apple"_localized, "%@ of %@ MB"_localized(Megabytes(shown_), Megabytes(weight_)));
        page.progress = weight_ != 0 ? static_cast<double>(shown_) / static_cast<double>(weight_) : 0.0;
        page.buttons = {Cancel()};
        return page;
    }

    Components::AlertContent Failed() {
        Components::AlertContent page = Page("The files did not arrive"_localized, why_);
        page.buttons = {{"Try Again"_localized, [this] { Start(); }}, Cancel()};
        return page;
    }

    // On the window's thread, before each frame and ten times a second.
    void Step() {
        if (!working_) return;
        if (!done_) {
            if (const std::uint64_t arrived = progress_.arrived; Megabytes(arrived) != Megabytes(shown_)) shown_ = arrived, window_->Show(Working());
            return;
        }
        working_ = false;
        worker_.join();
        if (made_) window_->Close(false);
        else if (!progress_.stop) window_->Show(Failed());
    }

    void Start() {
        progress_.arrived = 0, progress_.stop = false, shown_ = 0;
        done_ = false, working_ = true;
        worker_ = std::thread([this] {
            made_ = Shard::Fetch(missing_, root_, &progress_, &why_);
            done_ = true;
        });
        window_->Show(Working());
    }

    void Stop() {
        progress_.stop = true;
        if (worker_.joinable()) worker_.join();
    }

    std::string name_;
    const Shard::Recipe& missing_;
    std::filesystem::path root_;
    std::uint64_t weight_ = 0, shown_ = 0;   // `shown_`: what the page says has arrived
    std::shared_ptr<const Image> icon_;
    std::unique_ptr<AlertWindow> window_;
    Shard::Progress progress_;
    std::string why_;
    bool working_ = false, made_ = false;   // `made_` and `why_` are the worker's until `done_`
    std::atomic<bool> done_ = false;
    std::thread worker_;
};

} // namespace

std::filesystem::path ReadyAssets(std::string_view program, std::filesystem::path found, std::string* error) {
    const std::filesystem::path data = DataFolder(), shared = data / "Assets";
    std::error_code ignored;
    // The build names the recipe as the executable; the program's own name may be another.
    std::filesystem::path recipe = ExecutableFolder() / (std::string(program) + ".shard");
    if (!std::filesystem::exists(recipe, ignored)) recipe = ExecutableFile().replace_extension(".shard");
    if (data.empty() || (!found.empty() && !std::filesystem::equivalent(found, shared, ignored)) || !std::filesystem::exists(recipe, ignored)) return found;
    // Once everything was there for a recipe, the recipe is left beside the files: the same one is not looked into again.
    const std::filesystem::path met = shared / "Shard" / recipe.filename();
    const std::string asked = Text(recipe);
    if (!asked.empty() && asked == Text(met)) return shared;
    const std::optional<Shard::Recipe> read = Shard::Read(recipe, error);
    if (!read) return {};
    if (const Shard::Recipe missing = Shard::Missing(*read, shared); !Shard::Nothing(missing) && !Download(program, missing, shared).Run(error)) return {};
    std::filesystem::create_directories(met.parent_path(), ignored);
    std::ofstream(met, std::ios::binary) << asked;
    return shared;
}

} // namespace Glassier::App
