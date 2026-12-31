#pragma once

#include <Glassier/Components/Button.h>
#include <Glassier/Components/ControlParts.h>
#include <Glassier/Runtime/View.h>

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

// NSDatePickerCell of macOS 27.2.1 (26B131), its textual model: the subfields a locale's pattern gives, a subfield's text, a step of a
// unit and the digits typed into one. Notes: AppKit\ComboDate26B131.md, section 4.
namespace Glassier::Asset { class Catalog; }

namespace Glassier::Components {

// The subfield codes: 0 second, 1 minute, 2 hour, 3 AM/PM, 5 day, 6 month, 7 year, 8 era; 100 a literal.
enum class DateUnit : std::uint8_t { Second = 0, Minute = 1, Hour = 2, DayPeriod = 3, Day = 5, Month = 6, Year = 7, Era = 8, Literal = 100 };

// One subfield: a unit and its pattern letters ("yy", "MM", "h"), or a literal's text.
struct DateSubfield {
    DateUnit unit = DateUnit::Literal;
    std::string letters;
    std::string literal;
};

// The pattern of dateFormatFromTemplate (an ICU pattern: letters, quoted text, other characters literal) as subfields in order.
std::vector<DateSubfield> DateSubfieldsOf(std::string_view pattern);

// A date in the Gregorian calendar, the hour 0..23.
struct DateValue {
    int year = 2001, month = 1, day = 1, hour = 0, minute = 0, second = 0;
    bool operator==(const DateValue&) const = default;
};
int DaysInMonth(int year, int month);

// The subfield's text for `value`: digits padded to the letters' count (two letters: two digits; "yy" the last two of the year), the
// hour of "h" and "K" on the 12-hour clock, AM/PM from `dayPeriods`.
std::string DateSubfieldText(const DateSubfield& field, const DateValue& value, const std::vector<std::string>& dayPeriods);
// Whether the pattern's hour runs on the 12-hour clock (h, K).
bool DateTwelveHour(const DateSubfield& field);

// An arrow's step: +1 or -1 of the unit (AM/PM: 12 hours). `wraps`: the unit wraps within the next larger one, else it carries; the day
// is held in its month either way.
DateValue DateStep(DateValue value, DateUnit unit, int delta, bool wraps);

// The digits typed into a subfield (_insertDigit:): appended to the earlier ones while the edit lasts, refused out of the unit's range,
// committed when the text has the most digits the unit takes (2; 4 for the year and the era) or ten times the value passes the range.
struct DateDigitEdit {
    int value = 0;
    int digits = 0;
};
struct DateDigitResult {
    bool refused = false;    // a beep, nothing changes
    bool commit = false;     // the value goes to the date
    DateDigitEdit edit;      // what the field shows meanwhile
};
DateDigitResult DateInsertDigit(const DateDigitEdit& edit, DateUnit unit, bool twelveHour, const DateValue& value, int digit);
// The unit's value written into a date (the 12-hour clock's hour keeping the day period), the day held in its month.
DateValue DateWithUnit(DateValue value, DateUnit unit, int number, bool twelveHour);

// datePickerElements' flags: 0x0C hour and minute, 0x0E with seconds, 0xE0 year, month and day (0xEE the default).
enum DatePickerElements : std::uint16_t { HourMinute = 0x0C, HourMinuteSecond = 0x0E, YearMonthDay = 0xE0 };
// The skeleton _concoctUnholy... builds from the elements: "y" (0x80), "M" (0x40), "d" (0x20), "jm" (hour and minute), "s" (seconds).
std::string DateSkeletonOf(std::uint16_t elements);

// The colours from the catalog: controlTextColor and disabledControlTextColor.
struct DatePickerLook {
    Color text, disabledText;
    Appearance appearance = Appearance::Light;
};
std::shared_ptr<const DatePickerLook> LoadDatePickerLook(const Asset::Catalog& catalog, Appearance appearance);

// What the picker keeps between descriptions: the selected subfield, the digits typed into it and when the edit lapses.
struct DatePickerState {
    int selected = -1;
    DateDigitEdit edit;
    bool focused = false;
    bool timing = false;                  // a digit went in: the next wake sets the deadline
    std::optional<double> deadline;       // when the pending digits commit
};

struct DatePickerView {
    DateValue value;
    std::function<void(DateValue)> action;
    std::uint16_t elements = YearMonthDay | HourMinuteSecond;
    Runtime::State<std::shared_ptr<DatePickerState>> state = std::make_shared<DatePickerState>();
    Runtime::State<int> tick = 0;
    Runtime::Element body();
};

// DatePicker in the textFieldAndStepper style (NSDatePicker's default): the locale's subfields in a bezeled field, a stepper after it.
Runtime::Element DatePicker(DateValue value, std::function<void(DateValue)> action, std::uint16_t elements = YearMonthDay | HourMinuteSecond);
//@own: the binding's value and its write
inline Runtime::Element DatePicker(Runtime::Binding<DateValue> value, std::uint16_t elements = YearMonthDay | HourMinuteSecond) {
    return DatePicker(*value, value.Setter(), elements);
}

inline constexpr const char* DatePickerKind = "DatePicker";
void AppendDatePickers(Runtime::DrawSpan list, Point origin, std::vector<ControlOverlay>& parts);

} // namespace Glassier::Components
