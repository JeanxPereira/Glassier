#include "ColorPopover.h"

#include <Glassier/Asset/Bundle.h>
#include <Glassier/Asset/Catalog.h>
#include <Glassier/Asset/ColorList.h>
#include <Glassier/Asset/Locations.h>
#include <Glassier/Components/ActionButton.h>
#include <Glassier/Components/Button.h>
#include <Glassier/Components/Canvas.h>
#include <Glassier/Components/ControlArt.h>
#include <Glassier/Components/Primitives.h>
#include <Glassier/Runtime/Input.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace Glassier::Components {

namespace {

// NSColorPopover.nib: the view is 244 wide, its two matrices of 12 columns 14 from its sides and its top and 14 apart, the button 14 under them.
//@own: NSColorPopover.nib's constraints, a resource with no function behind it
constexpr double kWidth = 244.0, kInset = 14.0;
//@re D AppKit -[NSColorPickerMatrixView initWithFrame:]
constexpr double kCell = 18.0;
//@re D AppKit -[NSColorPickerMatrixView initWithFrame:]
constexpr int kColumns = 12;
//@re D AppKit ___57-[NSColorPickerMatrixView _createColorGridImageWithSize:]_block_invoke
constexpr double kGridRadius = 6.0;

struct Lists {
    std::vector<Color> top, grid;
    std::unique_ptr<Asset::Bundle> words;
};

// +[NSColorPickerMatrixView defaultColorList] is ApplePopover.clr and the top bar's is ApplePopoverTopBar.clr, both AppKit's own.
//@re D AppKit -[NSColorPopoverController awakeFromNib]
std::shared_ptr<const Lists> ListsOf(const std::filesystem::path& resources) {
    static std::mutex mutex;
    static std::map<std::filesystem::path, std::shared_ptr<const Lists>> roots;
    const std::lock_guard<std::mutex> lock(mutex);
    std::shared_ptr<const Lists>& kept = roots[resources];
    if (kept) return kept;
    auto lists = std::make_shared<Lists>();
    const auto read = [&](const char* file, std::vector<Color>& colors) {
        std::string why;
        const std::optional<Asset::ColorList> list = Asset::ReadColorList((resources / file).parent_path(), &why);
        if (!list) return static_cast<void>(std::fprintf(stderr, "Glassier: the colour popover's colours were not read: %s\n", why.c_str()));
        for (const Asset::NamedColor& named : list->colors) colors.push_back(named.color.value_or(Color{}));
    };
    read(Asset::File<"System/Library/Frameworks/AppKit.framework/Versions/C/Resources/ApplePopoverTopBar.clr/ApplePopoverTopBar.clr">(), lists->top);
    read(Asset::File<"System/Library/Frameworks/AppKit.framework/Versions/C/Resources/ApplePopover.clr/ApplePopover.clr">(), lists->grid);
    Asset::Uses<"System/Library/Frameworks/AppKit.framework/Versions/C/Resources/Info.plist", "System/Library/Frameworks/AppKit.framework/Versions/C/Resources/*.lproj",
                "System/Library/Frameworks/AppKit.framework/Versions/C/Resources/NSColorPopover.loctable">();
    std::string why;
    lists->words = Asset::Bundle::Open(resources / "System/Library/Frameworks/AppKit.framework", &why);
    return kept = std::move(lists);
}

struct Cell {
    bool top = false;   // of the row above the grid
    int index = 0;
    bool operator==(const Cell&) const = default;
};

//@own: how many rows a matrix has
int RowsOf(const std::vector<Color>& colors) { return (static_cast<int>(colors.size()) + kColumns - 1) / kColumns; }
//@own: a matrix's place in the view
Rect MatrixOf(const Lists& lists, bool top) {
    const double topHeight = RowsOf(lists.top) * kCell;
    return top ? Rect{kInset, kInset, kColumns * kCell, topHeight} : Rect{kInset, 2.0 * kInset + topHeight, kColumns * kCell, RowsOf(lists.grid) * kCell};
}
//@re D AppKit -[NSColorPickerMatrixView _rectForColorAtIndex:]
Rect CellOf(const Lists& lists, const Cell& cell) {
    const Rect matrix = MatrixOf(lists, cell.top);
    return {matrix.x + cell.index % kColumns * kCell, matrix.y + cell.index / kColumns * kCell, kCell, kCell};
}

// The cell under a point of a matrix; past its sides the nearest, as a press that has left it is followed.
//@re D AppKit -[NSColorPickerMatrixView _colorIndexAtPoint:]
std::optional<Cell> CellAt(const Lists& lists, bool top, Point at) {
    const std::vector<Color>& colors = top ? lists.top : lists.grid;
    if (colors.empty()) return std::nullopt;
    const Rect matrix = MatrixOf(lists, top);
    const int column = std::clamp(static_cast<int>(std::floor((at.x - matrix.x) / kCell)), 0, kColumns - 1);
    const int row = std::clamp(static_cast<int>(std::floor((at.y - matrix.y) / kCell)), 0, RowsOf(colors) - 1);
    const int index = row * kColumns + column;
    return index < static_cast<int>(colors.size()) ? std::optional(Cell{top, index}) : std::nullopt;
}

//@own: whether a point is in a rectangle
bool Holds(const Rect& r, Point at) { return at.x >= r.x && at.x < r.x + r.width && at.y >= r.y && at.y < r.y + r.height; }

// One press goes over both matrices: the point is kept in the last one it was over.
class MatrixInput final : public Runtime::InputHandler {
public:
    //@own: UIKit has it as a UIControl that is dragged
    bool KeepsTouch() const override { return true; }
    //@own: the input of one description of the matrices
    MatrixInput(std::shared_ptr<const Lists> lists, ColorPopoverActions actions, bool opacity, Runtime::State<std::optional<Cell>> over, Runtime::State<std::optional<bool>> pressed)
        : lists_(std::move(lists)), actions_(std::move(actions)), opacity_(opacity), over_(std::move(over)), pressed_(std::move(pressed)) {}

    //@re D AppKit -[NSColorPopoverController _trackDragWithGestureState:]
    void OnPointer(Runtime::PointerPhase phase, Point at, Size, int, Runtime::KeyModifiers) override {
        using Phase = Runtime::PointerPhase;
        const std::optional<bool> in = Holds(MatrixOf(*lists_, true), at) ? std::optional(true) : Holds(MatrixOf(*lists_, false), at) ? std::optional(false) : std::nullopt;
        if (phase == Phase::Cancel) return pressed_.Set(std::nullopt), over_.Set(std::nullopt);
        if (phase == Phase::Down) pressed_.Set(in);
        else if (in && pressed_.Get()) pressed_.Set(in);
        const std::optional<bool> matrix = pressed_.Get();
        if (!matrix) return;
        if (const std::optional<Cell> cell = CellAt(*lists_, *matrix, at); cell && Takes(*cell)) {
            over_.Set(cell);
            if (actions_.pick) actions_.pick((*matrix ? lists_->top : lists_->grid)[static_cast<std::size_t>(cell->index)]);
        }
        if (phase != Phase::Up) return;
        pressed_.Set(std::nullopt);
        if (actions_.close) actions_.close();
    }
    //@own: a cell that can be chosen
    bool Takes(const Cell& cell) const { return opacity_ || !IsEmptyColor((cell.top ? lists_->top : lists_->grid)[static_cast<std::size_t>(cell.index)]); }

private:
    std::shared_ptr<const Lists> lists_;
    ColorPopoverActions actions_;
    bool opacity_;
    Runtime::State<std::optional<Cell>> over_;
    Runtime::State<std::optional<bool>> pressed_;   // the matrix the press is over, the top one or not
};

// The matrix in its rounded clip, each colour a cell, and a point of grey around it. A colour with an alpha has white and a black triangle under it.
//@re D AppKit ___57-[NSColorPickerMatrixView _createColorGridImageWithSize:]_block_invoke
void DrawMatrix(GraphicsContext context, const Lists& lists, bool top, const std::optional<Color>& line) {
    const std::vector<Color>& colors = top ? lists.top : lists.grid;
    if (colors.empty()) return;
    const Rect matrix = MatrixOf(lists, top);
    GraphicsContext inside = context;
    inside.Clip(matrix, kGridRadius);
    for (int i = 0; i < static_cast<int>(colors.size()); ++i) {
        const Rect cell = CellOf(lists, {top, i});
        const Color& color = colors[static_cast<std::size_t>(i)];
        const double right = cell.x + cell.width, bottom = cell.y + cell.height;
        if (color.a < 1.0f) inside.Fill(Path::Rectangle(cell), Color{1.0f, 1.0f, 1.0f, 1.0f});
        if (IsEmptyColor(color)) {
            // +[NSPopoverColorWell drawEmptyColorSwatchInRect:enabled:]: a line 4 in from the cell's sides.
            if (line) inside.Stroke(Path().MoveTo({cell.x + 4.0, bottom - 4.0}).LineTo({right - 4.0, cell.y + 4.0}), *line, {.width = 2.0, .roundCap = true});
            continue;
        }
        if (color.a < 1.0f) inside.Fill(Path().MoveTo({cell.x, bottom}).LineTo({cell.x, cell.y}).LineTo({right, cell.y}).Close(), Color{0.0f, 0.0f, 0.0f, 1.0f});
        inside.Fill(Path::Rectangle(cell), color);
    }
    context.Stroke(Path::RoundedRectangle({matrix.x + 0.5, matrix.y + 0.5, matrix.width - 1.0, matrix.height - 1.0}, kGridRadius, false), Color{0.5f, 0.5f, 0.5f, 0.25f});
}

struct ColorPopoverView {
    ColorPopoverActions actions;
    bool opacity = true;
    Runtime::State<std::optional<Cell>> over = std::optional<Cell>();
    Runtime::State<std::optional<bool>> pressed = std::optional<bool>();

    // The frame of the cell under the pointer is drawn over both matrices, and it is all that says which one it is: the well's colour has no mark.
    //@re D AppKit -[NSColorPickerMatrixView drawColorPickerHighlight]
    Runtime::Element body() {
        const std::shared_ptr<const ControlArt> art = Runtime::Env<ControlArtKey>();
        const std::shared_ptr<const Lists> lists = art ? ListsOf(art->Resources()) : std::make_shared<const Lists>();
        const double height = MatrixOf(*lists, false).y + MatrixOf(*lists, false).height;
        const auto input = std::make_shared<MatrixInput>(lists, actions, opacity, over, pressed);
        const auto hover = [lists, input, over = over, pressed = pressed](std::optional<Point> at) {
            if (pressed.Get()) return;
            std::optional<Cell> cell;
            for (const bool top : {true, false})
                if (at && Holds(MatrixOf(*lists, top), *at)) cell = CellAt(*lists, top, *at);
            if (cell && !input->Takes(*cell)) cell.reset();
            if (!(over.Get() == cell)) over.Set(cell);
        };
        Runtime::Element matrices = Runtime::ZStack(Runtime::Alignment::TopLeading(),
            Canvas([lists, line = opacity ? EmptyColorLine() : std::optional(Color{1.0f, 0.0f, 0.0f, 0.5f})](GraphicsContext& context, Size) {
                DrawMatrix(context, *lists, true, line);
                DrawMatrix(context, *lists, false, line);
            }),
            Canvas([lists, cell = *over](GraphicsContext& context, Size) {
                if (!cell) return;
                const Rect at = CellOf(*lists, *cell);
                const Path frame = Path::RoundedRectangle({at.x - 2.5, at.y - 2.5, at.width + 5.0, at.height + 5.0}, 8.5, false);
                context.Stroke(frame, Color{0.0f, 0.0f, 0.0f, 0.25f}, {.width = 7.0});
                context.Stroke(frame, Color{1.0f, 1.0f, 1.0f, 1.0f}, {.width = 5.0});
            }),
            Area(input).OnContinuousHover(hover)).Frame({.width = kWidth, .height = height});
        if (!actions.showPanel) return std::move(matrices).Padding(Runtime::EdgeSet::Bottom, kInset);
        const std::string title = lists->words ? lists->words->Localized("tfV-MK-6TF.title", "Show Colors\u2026", "NSColorPopover").text : "Show Colors\u2026";
        return Runtime::VStack({Runtime::HorizontalAlignment::Center, kInset}, std::move(matrices), ActionButton(title, actions.showPanel).ControlSize(ControlSize::Small)).Padding(Runtime::EdgeSet::Bottom, kInset);
    }
};

} // namespace

//@re D AppKit ___isEmptyColor
bool IsEmptyColor(const Color& color) { return color.a == 0.0f && color.r == 0.0f && color.g == 0.0f && color.b == 0.0f; }

//@re D AppKit +[NSPopoverColorWell drawEmptyColorSwatchInRect:enabled:]
std::optional<Color> EmptyColorLine() {
    const std::shared_ptr<const ControlArt> art = Runtime::Env<ControlArtKey>();
    if (!art) return std::nullopt;
    const Asset::Catalog* const catalog = Asset::SharedCatalog(Runtime::Env<AppearanceKey>() == Appearance::Dark ? Asset::DarkAquaCatalog(art->Resources()) : Asset::AquaCatalog(art->Resources()), nullptr);
    return catalog != nullptr ? catalog->SystemColor("systemRedColor") : std::nullopt;
}

//@own: see the header
Runtime::Element ColorPopover(ColorPopoverActions actions, bool opacity) { return ColorPopoverView{std::move(actions), opacity}; }

} // namespace Glassier::Components
