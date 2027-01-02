#include <Glassier/Components/DatePicker.h>

#include "Components/Control/Baseline.h"

#include <Glassier/Components/ControlArt.h>

#include <Glassier/Asset/Catalog.h>
#include <Glassier/Components/ColorPalettes.h>
#include <Glassier/Components/HierarchicalColors.h>
#include <Glassier/Components/LabelMeasure.h>
#include <Glassier/Components/Stepper.h>
#include <Glassier/Components/TextField.h>
#include <Glassier/Platform/Locale.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <format>
#include <utility>

namespace Glassier::Components {

namespace {

// The cell's font: monospacedDigitSystemFontOfSize(systemFontSizeForControlSize(regular)), regular weight; the cell is regular at init.
// Drawn with type 35 selector 6 added, a system font's (_drawTextFieldWithStepperWithFrame:): digit variant 2.
//@re D AppKit -[NSDatePickerCell initTextCell:]
constexpr double PointSize = 13.0;
constexpr std::uint8_t Digits = 2;
// The text area's padding over the subfields (_desiredTextAreaSize), the content rect's inset, the Solarium stepper's shift.
//@re D AppKit -[NSDatePickerCell _desiredTextAreaSize]
constexpr double AreaPadding = 5.0, ContentInset = 2.5, StepperShift = 4.0;
// _stepperCellTopAndBottomTrim: regular 2, small 1, the others 0.
//@re D AppKit -[NSDatePickerCell _stepperCellTopAndBottomTrim]
double StepperTrim(ControlSize size) { return size == ControlSize::Regular ? 2.0 : size == ControlSize::Small ? 1.0 : 0.0; }
// The selected segment: alternateSelectedControlColor, radius 4 under Solarium, its frame widened by 1 on each side (dX -1).
//@re D AppKit -[NSDatePickerCell _drawTextFieldWithStepperWithFrame:]
constexpr double SelectionRadius = 4.0;
// UniversalTextField's bezel: the automatic border shape, a rounded rectangle of 6 at regular.
//@re D DesignLibrary ResolvedControlBorderShape
constexpr double BezelRadius = 6.0;
// _resetUserEditTimer: 2 x (LMGetKeyThresh() / 60), 2.0 when that is outside [0, 1]; the platform has no KeyThresh (seam
// DatePickerEditTimer): 2.0.
//@re D AppKit -[NSDatePickerCell _resetUserEditTimer]
constexpr double EditTimeout = 2.0;

struct Segment {
    DateSubfield field;
    Rect frame;           // in the leaf, the content's coordinates
    std::string text;
    double textWidth = 0.0;
};

struct DatePickerDrawing {
    std::vector<Segment> segments;
    Rect area;            // the text area
    int selected = -1;
    bool showsSelection = false;
    bool enabled = true;
    std::shared_ptr<const DatePickerLook> look;
    double lineHeight = 16.0;
};

//@own: the date as it is written; the arrows step the subfield that is selected
void Describe(const Runtime::DrawItem& item, Runtime::AccessibilityNode& node) {
    const auto& d = *static_cast<const DatePickerDrawing*>(item.payload.get());
    node.role = Runtime::AccessibilityRole::DateField, node.enabled = d.enabled;
    for (const Segment& segment : d.segments) node.value += segment.text;
    node.adjust = Runtime::AccessibilityArrows(item);
}

//@own: whether a subfield is one the selection stops on
bool Editable(const DateSubfield& f) { return f.unit != DateUnit::Literal; }

//@own: the texts a subfield is sized for (_referenceDatesForElement:): every value of its range, a year's four places by each digit
std::vector<std::string> ReferenceTexts(const DateSubfield& f, const std::vector<std::string>& periods) {
    std::vector<std::string> out;
    DateValue v;
    const auto each = [&](int least, int most, auto set) {
        for (int n = least; n <= most; ++n) {
            set(v, n);
            out.push_back(DateSubfieldText(f, v, periods));
        }
    };
    switch (f.unit) {
    case DateUnit::Literal: out.push_back(f.literal); break;
    case DateUnit::Second: each(0, 59, [](DateValue& d, int n) { d.second = n; }); break;
    case DateUnit::Minute: each(0, 59, [](DateValue& d, int n) { d.minute = n; }); break;
    case DateUnit::Hour: each(0, 23, [](DateValue& d, int n) { d.hour = n; }); break;
    case DateUnit::DayPeriod: each(0, 23, [](DateValue& d, int n) { d.hour = n; }); break;
    case DateUnit::Day: each(1, 31, [](DateValue& d, int n) { d.day = n; }); break;
    case DateUnit::Month: each(1, 12, [](DateValue& d, int n) { d.month = n; }); break;
    case DateUnit::Year:
        if (f.letters.size() == 2) each(0, 99, [](DateValue& d, int n) { d.year = 2000 + n; });
        else for (char c = '0'; c <= '9'; ++c) out.push_back(std::string(4, c));
        break;
    case DateUnit::Era: out.push_back("AD"), out.push_back("BC"); break;
    }
    return out;
}

// The text field and stepper's input: a press selects a subfield; arrows step it or move the selection; digits go to _insertDigit:,
// letters to the day period; separators and Tab advance.
class DateInput final : public Runtime::InputHandler {
public:
    //@own: UIKit has it as a UIControl that is dragged
    bool KeepsTouch() const override { return true; }
    //@own: the input over the picker's state
    DateInput(std::shared_ptr<DatePickerState> state, Runtime::State<int> tick, std::vector<Segment> segments, DateValue value,
              std::function<void(DateValue)> action, std::vector<std::string> periods, bool enabled)
        : state_(std::move(state)), tick_(std::move(tick)), segments_(std::move(segments)), value_(value), action_(std::move(action)),
          periods_(std::move(periods)), enabled_(enabled) {}

    //@re D AppKit -[NSDatePickerCell _textFieldWithStepperTrackMouse:inRect:ofView:untilMouseUp:]
    void OnPointer(Runtime::PointerPhase phase, Point point, Size, int, Runtime::KeyModifiers) override {
        if (phase != Runtime::PointerPhase::Down || !enabled_) return;
        for (int i = 0; i < static_cast<int>(segments_.size()); ++i) {
            const Rect& f = segments_[static_cast<std::size_t>(i)].frame;
            if (Editable(segments_[static_cast<std::size_t>(i)].field) && point.x >= f.x && point.x < f.x + f.width) {
                Select(i);
                return;
            }
        }
    }

    //@re D AppKit -[NSDatePickerCell _processKeyDownCharacters:]
    bool OnKey(Runtime::Key key, Runtime::KeyPhase phase, Runtime::KeyModifiers modifiers) override {
        if (phase == Runtime::KeyPhase::Up || !enabled_ || state_->selected < 0) return false;
        switch (key) {
        case Runtime::Key::Up:
        case Runtime::Key::Down: Step(key == Runtime::Key::Up ? 1 : -1); return true;
        case Runtime::Key::Left: return Move(-1), true;
        case Runtime::Key::Right: return Move(1), true;
        case Runtime::Key::Tab: return Move(modifiers.shift ? -1 : 1);
        case Runtime::Key::Space:
        case Runtime::Key::Comma: return Move(1), true;
        case Runtime::Key::Backspace:
        case Runtime::Key::Delete:
            if (state_->edit.digits > 0) state_->edit = {state_->edit.value / 10, state_->edit.digits - 1};
            Changed();
            return true;
        case Runtime::Key::Return:
        case Runtime::Key::Escape: Commit(); return false;
        default: return false;
        }
    }

    //@re D AppKit -[NSDatePickerCell _insertDigit:]
    bool OnText(const std::string& utf8) override {
        if (!enabled_ || state_->selected < 0 || utf8.empty()) return false;
        const DateSubfield& f = segments_[static_cast<std::size_t>(state_->selected)].field;
        const char c = utf8[0];
        if (c >= '0' && c <= '9') {
            if (f.unit == DateUnit::DayPeriod || f.unit == DateUnit::Era) return true;
            const DateDigitResult r = DateInsertDigit(state_->edit, f.unit, DateTwelveHour(f), value_, c - '0');
            if (r.refused) return true;
            state_->edit = r.edit;
            if (r.commit) Commit();
            else state_->timing = true, state_->deadline.reset();
            Changed();
            return true;
        }
        if (std::string_view("-./:;").find(c) != std::string_view::npos) return Move(1), true;
        if (f.unit == DateUnit::DayPeriod && std::isalpha(static_cast<unsigned char>(c))) {
            // _setDayPeriodBasedOnChar: the symbol the letter begins.
            for (std::size_t i = 0; i < periods_.size(); ++i)
                if (!periods_[i].empty() && std::tolower(static_cast<unsigned char>(periods_[i][0])) == std::tolower(static_cast<unsigned char>(c))) {
                    const bool pm = i == 1;
                    if ((value_.hour >= 12) != pm) Set(DateStep(value_, DateUnit::DayPeriod, 1, true));
                }
            return true;
        }
        return false;
    }

    bool Focusable() const override { return enabled_; }
    bool TakesText() const override { return true; }
    bool FocusOnPress() const override { return true; }
    //@own: the first subfield is selected when the picker takes the focus without one; the pending digits commit when it leaves
    void OnFocus(bool focused) override {
        if (!focused) Commit();
        state_->focused = focused;
        if (focused && state_->selected < 0) {
            for (int i = 0; i < static_cast<int>(segments_.size()); ++i)
                if (Editable(segments_[static_cast<std::size_t>(i)].field)) {
                    state_->selected = i;
                    break;
                }
        }
        Changed();
    }
    //@own: the focus ring on the text area's bezel
    FocusShape Focus(Size) const override { return {}; }

    //@own: the pending digits commit when the edit timer lapses
    std::optional<double> Wake(double now) override {
        if (state_->timing) state_->timing = false, state_->deadline = now + EditTimeout;
        if (state_->deadline && now >= *state_->deadline) {
            Commit();
            Changed();
        }
        return state_->deadline;
    }

private:
    //@own: a subfield selected, the pending digits committed first
    void Select(int i) {
        Commit();
        state_->selected = i;
        Changed();
    }
    //@own: the selection moved to the next editable subfield that way; false at the end
    bool Move(int way) {
        for (int i = state_->selected + way; i >= 0 && i < static_cast<int>(segments_.size()); i += way)
            if (Editable(segments_[static_cast<std::size_t>(i)].field)) {
                Select(i);
                return true;
            }
        Commit();
        return false;
    }
    //@re D AppKit -[NSDatePickerCell _incrementSelectedSubfield]
    void Step(int delta) {
        Commit();
        Set(DateStep(value_, segments_[static_cast<std::size_t>(state_->selected)].field.unit, delta, false));
    }
    //@re D AppKit -[NSDatePickerCell _commitSubfieldFieldChanges]
    void Commit() {
        state_->deadline.reset(), state_->timing = false;
        if (state_->edit.digits == 0 || state_->selected < 0) return;
        const DateSubfield& f = segments_[static_cast<std::size_t>(state_->selected)].field;
        int n = state_->edit.value;
        if (f.unit == DateUnit::Year && f.letters.size() == 2 && state_->edit.digits <= 2) n += value_.year / 100 * 100;
        state_->edit = {};
        Set(DateWithUnit(value_, f.unit, n, DateTwelveHour(f)));
    }
    //@own: a new date to the owner
    void Set(DateValue v) {
        if (v == value_) return;
        value_ = v;
        if (action_) action_(v);
    }
    //@own: the picker draws again
    void Changed() { tick_ = *tick_ + 1; }

    std::shared_ptr<DatePickerState> state_;
    Runtime::State<int> tick_;
    std::vector<Segment> segments_;
    DateValue value_;
    std::function<void(DateValue)> action_;
    std::vector<std::string> periods_;
    bool enabled_;
};

} // namespace

//@re D AppKit -[NSDatePickerCell _concoctUnholyDateFormatStringFromElements]
std::string DateSkeletonOf(std::uint16_t elements) {
    std::string out;
    if (elements & 0x80) out += 'y';
    if (elements & 0x40) out += 'M';
    if (elements & 0x20) out += 'd';
    if ((elements & 0x0C) == 0x0C) out += "jm";
    if (elements & 0x02) out += 's';
    return out;
}

//@own: the catalog's control text colours
std::shared_ptr<const DatePickerLook> LoadDatePickerLook(const Asset::Catalog& catalog, Appearance appearance) {
    auto look = std::make_shared<DatePickerLook>();
    look->text = catalog.SystemColor("controlTextColor").value_or(Color{});
    look->disabledText = catalog.SystemColor("disabledControlTextColor").value_or(Color{});
    look->appearance = appearance;
    return look;
}

// The subfields of the locale's pattern, each as wide as its widest reference text and as tall as the line; the text area their union
// plus 5; the stepper's frame S less twice the trim, the text area raised to it plus 2 when it is taller; the content inset 2.5 and
// centred; the stepper 4 past the text area (Solarium, bezeled), centred on it. The sides go by the direction of the picker's locale
// (_localeIsRTL, 0x18b0f1714), whatever the view's: only then is the stepper at the left. The subfields keep their pattern's order (seam
// DateSubfieldsRightToLeft: how such a locale's are placed is not read).
//@re D AppKit -[NSDatePickerCell _getTextAreaFrame:stepperCellFrame:forDatePickerCellFrame:]
Runtime::Element DatePickerView::body() {
    const std::string locale = Platform::UserLocale();
    const std::vector<DateSubfield> fields = DateSubfieldsOf(Platform::DateFormatFromTemplate(DateSkeletonOf(elements), locale));
    const std::vector<std::string> periods = Platform::DayPeriodSymbols(locale);
    const ControlSize controlSize = Runtime::Env<ControlSizeKey>();
    const bool enabled = Runtime::Env<IsEnabledKey>();
    const auto measure = Runtime::Env<LabelMeasureKey>();
    const double scale = Runtime::Env<DisplayScaleKey>();
    std::vector<std::string> seams;
    auto drawing = std::make_shared<DatePickerDrawing>();
    double x = 0.0, lineHeight = 0.0;
    for (const DateSubfield& f : fields) {
        Segment s;
        s.field = f;
        s.text = DateSubfieldText(f, value, periods);
        double width = 0.0;
        if (measure) {
            for (const std::string& t : ReferenceTexts(f, periods)) {
                const Size size = measure->MeasureDigits(t, PointSize, scale, Digits, seams);
                width = std::max(width, size.width), lineHeight = std::max(lineHeight, size.height);
            }
            s.textWidth = measure->MeasureDigits(s.text, PointSize, scale, Digits, seams).width;
        }
        s.frame = {x, 0.0, width, 0.0};
        x += width;
        drawing->segments.push_back(std::move(s));
    }
    const std::shared_ptr<DatePickerState>& st = *state;
    const double contentHeight = lineHeight;
    double areaHeight = contentHeight + AreaPadding;
    const StepperMetrics stepper = StepperMetricsOf(controlSize);
    const double stepperHeight = StepperHeight(stepper) - 2.0 * StepperTrim(controlSize);
    if (stepperHeight > areaHeight) areaHeight = stepperHeight + 2.0;
    drawing->area = {0.0, 0.0, x + AreaPadding, areaHeight};
    const double contentY = (areaHeight - contentHeight) * 0.5;
    for (Segment& s : drawing->segments) s.frame.x += ContentInset, s.frame.y = contentY, s.frame.height = contentHeight;
    // The pending digits show in their subfield while the edit lasts.
    if (st->selected >= 0 && st->selected < static_cast<int>(drawing->segments.size()) && st->edit.digits > 0) {
        Segment& s = drawing->segments[static_cast<std::size_t>(st->selected)];
        s.text = std::format("{}", st->edit.value);
        if (measure) s.textWidth = measure->MeasureDigits(s.text, PointSize, scale, Digits, seams).width;
    }
    drawing->selected = st->selected;
    drawing->showsSelection = st->focused && Runtime::Env<AppearsActiveKey>();
    drawing->enabled = enabled;
    if (const auto art = Runtime::Env<ControlArtKey>()) drawing->look = art->DatePicker(Runtime::Env<AppearanceKey>());
    drawing->lineHeight = contentHeight;
    const Size areaSize{drawing->area.width, drawing->area.height};
    Runtime::LeafOptions leaf;
    leaf.kind = DatePickerKind;
    leaf.explicitAlignment = MiddleLine(measure.get(), PointSize, drawing->lineHeight);
    leaf.mirrors = false;
    leaf.describe = Describe;
    leaf.sizing = [areaSize](const Runtime::ProposedSize&) { return areaSize; };
    leaf.input = std::make_shared<DateInput>(st, tick, drawing->segments, value, action, periods, enabled);
    leaf.payload = std::move(drawing);
    // The stepper cell: min 0, max 1, value 0.5, increment 0.1; above 0.5 steps the selected subfield up, below down (_stepperCellValueChanged:).
    StepperModel model;
    model.value = 0.5, model.minValue = 0.0, model.maxValue = 1.0, model.increment = 0.1;
    const std::vector<DateSubfield> units = fields;
    auto stepped = [st, tick = tick, units, value = value, action = action](double v) {
        int at = st->selected;
        if (at < 0) for (int i = 0; i < static_cast<int>(units.size()) && at < 0; ++i) if (Editable(units[static_cast<std::size_t>(i)])) at = i;
        if (at < 0) return;
        st->edit = {};
        const DateValue next = DateStep(value, units[static_cast<std::size_t>(at)].unit, v > 0.5 ? 1 : -1, false);
        if (next != value && action) action(next);
        tick = *tick + 1;
    };
    const auto direction = Platform::RightToLeft(locale) ? Runtime::LayoutDirection::RightToLeft : Runtime::LayoutDirection::LeftToRight;
    return Runtime::Element(Runtime::HStack(Runtime::VerticalAlignment::Center, StepperShift, Runtime::Leaf(std::move(leaf)), Stepper(model, stepped)))
        .Environment<Runtime::LayoutDirectionKey>(direction);
}

//@own: DatePicker over a date
Runtime::Element DatePicker(DateValue value, std::function<void(DateValue)> action, std::uint16_t elements) {
    DatePickerView view;
    view.value = value, view.action = std::move(action), view.elements = elements;
    return view;
}

// The text area's bezel (the backing NSTextFieldCell, bezeled with the square bezel: UniversalTextField's fill and 1 point stroke), the
// selected subfield's fill, then the subfields: numbers right-aligned in their frames, literals left-aligned; textColor, the disabled
// colour when disabled, white on the selection.
//@re D AppKit -[NSDatePickerCell _drawTextFieldWithStepperWithFrame:]
void AppendDatePickers(Runtime::DrawSpan list, Point origin, std::vector<ControlOverlay>& parts) {
    for (const Runtime::DrawItem& item : list) {
        if (item.kind != DatePickerKind || item.payload == nullptr) continue;
        const ContainerCut cut(item, origin, parts);
        const auto& d = *static_cast<const DatePickerDrawing*>(item.payload.get());
        if (!d.look) continue;
        const Point at{origin.x + item.frame.x, origin.y + item.frame.y};
        AppendTextFieldBezel({at.x, at.y, d.area.width, d.area.height}, BezelRadius, d.look->appearance, d.enabled, parts);
        for (int i = 0; i < static_cast<int>(d.segments.size()); ++i) {
            const Segment& s = d.segments[static_cast<std::size_t>(i)];
            const bool selected = d.showsSelection && i == d.selected;
            if (selected) {
                ControlOverlay fill;
                fill.frame = {at.x + s.frame.x - 1.0, at.y + s.frame.y, s.frame.width + 2.0, s.frame.height};
                fill.cornerRadius = SelectionRadius;
                fill.color = AlternateSelectedControlColor(AccentColor(d.look->appearance), d.look->appearance);
                parts.push_back(std::move(fill));
            }
            ControlOverlay text;
            const double x = Editable(s.field) ? s.frame.x + s.frame.width - s.textWidth : s.frame.x;
            text.frame = {at.x + x, at.y + s.frame.y, s.textWidth, d.lineHeight};
            text.text = s.text, text.pointSize = PointSize, text.digits = Digits;
            text.color = selected ? Color{1.0f, 1.0f, 1.0f, 1.0f} : d.enabled ? d.look->text : d.look->disabledText;
            parts.push_back(std::move(text));
        }
    }
}

} // namespace Glassier::Components
