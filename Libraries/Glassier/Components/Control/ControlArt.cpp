#include <Glassier/Components/ControlArt.h>

#include <Glassier/Asset/Catalog.h>
#include <Glassier/Asset/Locations.h>
#include <Glassier/Components/DatePicker.h>
#include <Glassier/Components/LevelIndicator.h>
#include <Glassier/Components/ProgressIndicator.h>
#include <Glassier/Components/TabView.h>
#include <Glassier/Components/TableView.h>

#include <array>
#include <cstddef>
#include <cstdio>
#include <map>
#include <mutex>
#include <optional>
#include <string>
#include <tuple>
#include <utility>

namespace Glassier::Components {

// The key of a picture that is drawn for text from the left to the right.
constexpr std::uint16_t LeftToRight = 5;

struct ControlArt::Read {
    std::filesystem::path resources;
    std::mutex mutex;
    // Unset until asked for; null once it could not be read.
    std::optional<std::shared_ptr<const TabPaneArt>> tabPane = {};
    std::optional<std::shared_ptr<const SpinnerArt>> spinner = {};
    std::optional<std::shared_ptr<const LevelIndicatorArt>> levels = {};
    std::array<std::optional<std::shared_ptr<const TableLook>>, 2> tables = {};
    std::array<std::optional<std::shared_ptr<const DatePickerLook>>, 2> datePickers = {};
    std::map<std::pair<std::string, int>, std::shared_ptr<const Image>> templates = {};
    std::map<std::tuple<Appearance, bool, int>, std::shared_ptr<const Image>> wells = {};

    //@own: a piece read once by `load`, which is given the two catalogs and where to say why not
    template <class T, class Load>
    std::shared_ptr<const T> Once(std::optional<std::shared_ptr<const T>>& kept, const char* what, Load load) {
        std::lock_guard<std::mutex> lock(mutex);
        if (kept) return *kept;
        std::string why;
        const Asset::Catalog* aqua = Asset::SharedCatalog(Asset::AquaCatalog(resources), &why);
        const Asset::Catalog* dark = aqua != nullptr ? Asset::SharedCatalog(Asset::DarkAquaCatalog(resources), &why) : nullptr;
        kept = dark != nullptr ? load(*aqua, *dark, &why) : nullptr;
        if (!*kept) std::fprintf(stderr, "Glassier: %s was not read: %s\n", what, why.c_str());
        return *kept;
    }
};

//@own: nothing is read yet
ControlArt::ControlArt(std::filesystem::path resources) : read_(std::make_unique<Read>(std::move(resources))) {}
//@own: what was read goes with its last holder
ControlArt::~ControlArt() = default;

//@own: one for each root
std::shared_ptr<const ControlArt> ControlArt::Of(const std::filesystem::path& resources) {
    static std::mutex mutex;
    static std::map<std::filesystem::path, std::shared_ptr<const ControlArt>> roots;
    std::lock_guard<std::mutex> lock(mutex);
    std::shared_ptr<const ControlArt>& art = roots[resources];
    if (!art) art = std::make_shared<const ControlArt>(resources);
    return art;
}

//@own: the assets root it reads
const std::filesystem::path& ControlArt::Resources() const { return read_->resources; }

//@own: the tab view's box, of both appearances
std::shared_ptr<const TabPaneArt> ControlArt::TabPane() const {
    return read_->Once<TabPaneArt>(read_->tabPane, "the tab view's box", LoadTabPaneArt);
}

//@own: the spinner's sheets, of both appearances
std::shared_ptr<const SpinnerArt> ControlArt::Spinner() const {
    return read_->Once<SpinnerArt>(read_->spinner, "the spinner", LoadSpinnerArt);
}

//@own: the level indicator's colours, of both appearances, and its star
std::shared_ptr<const LevelIndicatorArt> ControlArt::Levels() const {
    return read_->Once<LevelIndicatorArt>(read_->levels, "the level indicator", [&](const Asset::Catalog& aqua, const Asset::Catalog& dark, std::string* why) -> std::shared_ptr<const LevelIndicatorArt> {
        const Asset::Catalog* const pictures = Asset::SharedCatalog(Asset::SystemAppearanceCatalog(read_->resources), why);
        return pictures != nullptr ? LoadLevelIndicatorArt(aqua, dark, *pictures, why) : nullptr;
    });
}

//@own: the table's colours and triangles in an appearance
std::shared_ptr<const TableLook> ControlArt::Table(Appearance appearance) const {
    const bool dark = appearance == Appearance::Dark;
    return read_->Once<TableLook>(read_->tables[dark ? 1 : 0], "the table's look", [&](const Asset::Catalog& aqua, const Asset::Catalog& darkAqua, std::string* why) {
        return LoadTableLook(dark ? darkAqua : aqua, appearance, why);
    });
}

//@own: the date picker's colours in an appearance
std::shared_ptr<const DatePickerLook> ControlArt::DatePicker(Appearance appearance) const {
    const bool dark = appearance == Appearance::Dark;
    return read_->Once<DatePickerLook>(read_->datePickers[dark ? 1 : 0], "the date picker's look", [&](const Asset::Catalog& aqua, const Asset::Catalog& darkAqua, std::string*) {
        return LoadDatePickerLook(dark ? darkAqua : aqua, appearance);
    });
}

//@own: the catalogs are kept for the process, so a colour is looked up each time
std::optional<Color> ControlArt::SystemColor(std::string_view name, Appearance appearance) const {
    const Asset::Catalog* const catalog = Asset::SharedCatalog(appearance == Appearance::Dark ? Asset::DarkAquaCatalog(read_->resources) : Asset::AquaCatalog(read_->resources), nullptr);
    return catalog != nullptr ? catalog->SystemColor(name) : std::nullopt;
}

//@own: the picture's alpha in each of its components
std::shared_ptr<const Image> ControlArt::Template(const std::string& facet, int scale) const {
    std::lock_guard<std::mutex> lock(read_->mutex);
    const auto [at, fresh] = read_->templates.try_emplace({facet, scale});
    if (!fresh) return at->second;
    std::string why;
    const Asset::Catalog* const catalog = Asset::SharedCatalog(Asset::SystemAppearanceCatalog(read_->resources), &why);
    Image image = catalog != nullptr ? Asset::FacetImage(*catalog, facet, 0, static_cast<std::uint16_t>(scale), &why, LeftToRight) : Image{};
    if (image.width == 0) return std::fprintf(stderr, "Glassier: %s was not read: %s\n", facet.c_str(), why.c_str()), nullptr;
    for (std::size_t i = 0; i + 3 < image.rgba.size(); i += 4) image.rgba[i] = image.rgba[i + 1] = image.rgba[i + 2] = image.rgba[i + 3];
    return at->second = std::make_shared<const Image>(std::move(image));
}

//@re D CoreUI CUICoreThemeRenderer::FrameWellRenditionKey
std::shared_ptr<const Image> ControlArt::ImageWell(Appearance appearance, bool enabled, int scale) const {
    std::lock_guard<std::mutex> lock(read_->mutex);
    const auto [at, fresh] = read_->wells.try_emplace({appearance, enabled, scale});
    if (!fresh) return at->second;
    std::string why;
    const Asset::Catalog* const catalog = Asset::SharedCatalog(appearance == Appearance::Dark ? Asset::DarkAquaCatalog(read_->resources) : Asset::AquaCatalog(read_->resources), &why);
    const Asset::Attribute key[] = {{Asset::kElement, 29}, {10, enabled ? std::uint16_t{0} : std::uint16_t{4}}, {Asset::kScale, static_cast<std::uint16_t>(scale)}};
    Asset::Bitmap bitmap;
    Image image = catalog != nullptr && catalog->Pixels(key, &bitmap, &why) ? Asset::BitmapImage(bitmap) : Image{};
    if (image.width == 0) return std::fprintf(stderr, "Glassier: the image well's frame was not read: %s\n", why.c_str()), nullptr;
    return at->second = std::make_shared<const Image>(std::move(image));
}

} // namespace Glassier::Components
