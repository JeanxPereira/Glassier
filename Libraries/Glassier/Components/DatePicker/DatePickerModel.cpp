#include <Glassier/Components/DatePicker.h>

#include <algorithm>
#include <format>

namespace Glassier::Components {

namespace {

//@re D AppKit -[NSDatePickerCell _addSubfieldForElement:]
DateUnit UnitOfLetter(char c) {
    switch (c) {
    case 's': return DateUnit::Second;
    case 'm': return DateUnit::Minute;
    case 'h': case 'H': case 'k': case 'K': return DateUnit::Hour;
    case 'a': return DateUnit::DayPeriod;
    case 'd': return DateUnit::Day;
    case 'M': case 'L': return DateUnit::Month;
    case 'y': case 'Y': case 'u': return DateUnit::Year;
    case 'G': return DateUnit::Era;
    default: return DateUnit::Literal;
    }
}

// The unit's range (rangeOfUnit:inUnit:forDate: of the Gregorian calendar): the 12-hour clock's hour 1..12.
struct Range {
    int least, most;
};
//@re D AppKit -[NSDatePickerCell _insertDigit:]
Range RangeOf(DateUnit unit, bool twelveHour, const DateValue& v) {
    switch (unit) {
    case DateUnit::Second: case DateUnit::Minute: return {0, 59};
    case DateUnit::Hour: return twelveHour ? Range{1, 12} : Range{0, 23};
    case DateUnit::Day: return {1, DaysInMonth(v.year, v.month)};
    case DateUnit::Month: return {1, 12};
    case DateUnit::Year: return {1, 9999};
    default: return {0, 0};
    }
}

//@own: one unit's overflow into the next larger one (floor division)
void Spill(int& small, int& large, int base, int count) {
    const int d = small - base;
    const int q = d >= 0 ? d / count : -((-d + count - 1) / count);
    small = d - q * count + base, large += q;
}

//@own: a step of the calendar's components, carrying into the larger units
DateValue Carry(DateValue v) {
    Spill(v.second, v.minute, 0, 60);
    Spill(v.minute, v.hour, 0, 60);
    int days = 0;
    Spill(v.hour, days, 0, 24);
    Spill(v.month, v.year, 1, 12);
    v.day += days;
    while (v.day > DaysInMonth(v.year, v.month)) {
        v.day -= DaysInMonth(v.year, v.month);
        if (++v.month > 12) v.month = 1, ++v.year;
    }
    while (v.day < 1) {
        if (--v.month < 1) v.month = 12, --v.year;
        v.day += DaysInMonth(v.year, v.month);
    }
    return v;
}

} // namespace

//@own: the Gregorian month's length
int DaysInMonth(int year, int month) {
    static constexpr int days[12] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    const bool leap = (year % 4 == 0 && year % 100 != 0) || year % 400 == 0;
    return month == 2 && leap ? 29 : days[std::clamp(month, 1, 12) - 1];
}

//@re D AppKit -[NSDatePickerCell _makeSubfieldsWithHandler:]
std::vector<DateSubfield> DateSubfieldsOf(std::string_view pattern) {
    std::vector<DateSubfield> out;
    const auto literal = [&](std::string text) {
        if (!out.empty() && out.back().unit == DateUnit::Literal) out.back().literal += text;
        else out.push_back({DateUnit::Literal, {}, std::move(text)});
    };
    for (std::size_t i = 0; i < pattern.size();) {
        const char c = pattern[i];
        if (c == '\'') {
            const std::size_t end = pattern.find('\'', i + 1);
            if (end == i + 1) {
                literal("'"), i += 2;
            } else {
                const std::size_t stop = end == std::string_view::npos ? pattern.size() : end;
                literal(std::string(pattern.substr(i + 1, stop - i - 1)));
                i = end == std::string_view::npos ? pattern.size() : end + 1;
            }
            continue;
        }
        const DateUnit unit = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ? UnitOfLetter(c) : DateUnit::Literal;
        if (unit == DateUnit::Literal) {
            literal(std::string(1, c)), ++i;
            continue;
        }
        std::size_t j = i;
        while (j < pattern.size() && pattern[j] == c) ++j;
        out.push_back({unit, std::string(pattern.substr(i, j - i)), {}});
        i = j;
    }
    return out;
}

//@own: whether the letters are the 12-hour clock's
bool DateTwelveHour(const DateSubfield& field) { return !field.letters.empty() && (field.letters[0] == 'h' || field.letters[0] == 'K'); }

//@own: an ICU pattern letter's field as text (digits only for the units the textual picker shows)
std::string DateSubfieldText(const DateSubfield& field, const DateValue& v, const std::vector<std::string>& dayPeriods) {
    const std::size_t count = field.letters.size();
    const auto padded = [count](int n) { return count >= 2 ? std::format("{:02}", n) : std::format("{}", n); };
    switch (field.unit) {
    case DateUnit::Literal: return field.literal;
    case DateUnit::Second: return padded(v.second);
    case DateUnit::Minute: return padded(v.minute);
    case DateUnit::Hour: {
        const char c = field.letters[0];
        int h = v.hour;
        if (c == 'h') h = h % 12 == 0 ? 12 : h % 12;
        else if (c == 'K') h = h % 12;
        else if (c == 'k') h = h == 0 ? 24 : h;
        return padded(h);
    }
    case DateUnit::DayPeriod: return dayPeriods.size() == 2 ? dayPeriods[v.hour < 12 ? 0 : 1] : std::string(v.hour < 12 ? "AM" : "PM");
    case DateUnit::Day: return padded(v.day);
    case DateUnit::Month: return padded(v.month);
    case DateUnit::Year: return count == 2 ? std::format("{:02}", v.year % 100) : std::format("{}", v.year);
    case DateUnit::Era: return v.year > 0 ? "AD" : "BC";
    }
    return {};
}

//@re D AppKit -[NSDatePickerCell _processKeyDownCharacters:]
DateValue DateStep(DateValue v, DateUnit unit, int delta, bool wraps) {
    if (unit == DateUnit::DayPeriod) {
        if (wraps) v.hour = (v.hour + 12) % 24;
        else v.hour += 12 * delta, v = Carry(v);
        return v;
    }
    if (wraps) {
        const Range r = RangeOf(unit, false, v);
        const int span = r.most - r.least + 1;
        const auto roll = [&](int n) { return ((n - r.least + delta) % span + span) % span + r.least; };
        switch (unit) {
        case DateUnit::Second: v.second = roll(v.second); break;
        case DateUnit::Minute: v.minute = roll(v.minute); break;
        case DateUnit::Hour: v.hour = roll(v.hour); break;
        case DateUnit::Day: v.day = roll(v.day); break;
        case DateUnit::Month: v.month = roll(v.month), v.day = std::min(v.day, DaysInMonth(v.year, v.month)); break;
        case DateUnit::Year: v.year = std::clamp(v.year + delta, 1, 9999), v.day = std::min(v.day, DaysInMonth(v.year, v.month)); break;
        default: break;
        }
        return v;
    }
    switch (unit) {
    case DateUnit::Second: v.second += delta; break;
    case DateUnit::Minute: v.minute += delta; break;
    case DateUnit::Hour: v.hour += delta; break;
    case DateUnit::Day: v.day += delta; break;
    case DateUnit::Month:
    case DateUnit::Year: {
        (unit == DateUnit::Month ? v.month : v.year) += delta;
        Spill(v.month, v.year, 1, 12);
        v.day = std::min(v.day, DaysInMonth(v.year, v.month));   // the day held in its month
        return v;
    }
    default: break;
    }
    return Carry(v);
}

//@re D AppKit -[NSDatePickerCell _insertDigit:]
DateDigitResult DateInsertDigit(const DateDigitEdit& edit, DateUnit unit, bool twelveHour, const DateValue& value, int digit) {
    const Range r = RangeOf(unit, twelveHour, value);
    const int most = unit == DateUnit::Year || unit == DateUnit::Era ? 4 : 2;
    DateDigitResult out;
    const int next = edit.digits > 0 ? edit.value * 10 + digit : digit;
    if (next > r.most || (edit.digits + 1 >= most && next < r.least)) {
        out.refused = true, out.edit = edit;
        return out;
    }
    out.edit = {next, edit.digits + 1};
    out.commit = out.edit.digits >= most || next * 10 > r.most;
    return out;
}

//@own: a unit's number into the date
DateValue DateWithUnit(DateValue v, DateUnit unit, int n, bool twelveHour) {
    switch (unit) {
    case DateUnit::Second: v.second = n; break;
    case DateUnit::Minute: v.minute = n; break;
    case DateUnit::Hour: v.hour = twelveHour ? n % 12 + (v.hour >= 12 ? 12 : 0) : n; break;
    case DateUnit::Day: v.day = std::clamp(n, 1, DaysInMonth(v.year, v.month)); break;
    case DateUnit::Month: v.month = std::clamp(n, 1, 12), v.day = std::min(v.day, DaysInMonth(v.year, v.month)); break;
    case DateUnit::Year: v.year = std::max(1, n), v.day = std::min(v.day, DaysInMonth(v.year, v.month)); break;
    default: break;
    }
    return v;
}

} // namespace Glassier::Components
