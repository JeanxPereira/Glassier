// NSDatePickerCell's textual model: subfields of a pattern, their text, a unit's step and typed digits.

#include <Glassier/Components/DatePicker.h>
#include <Glassier/Platform/Locale.h>

#include <doctest/doctest.h>

using namespace Glassier;
using namespace Glassier::Components;

TEST_CASE("DatePicker: a pattern's subfields, quoted text and literals between them") {
    const auto fields = DateSubfieldsOf("M/d/y, h:mm a 'at' ss");
    REQUIRE(fields.size() == 13);
    CHECK(fields[0].unit == DateUnit::Month);
    CHECK(fields[1].literal == "/");
    CHECK(fields[5].literal == ", ");
    CHECK(fields[6].unit == DateUnit::Hour);
    CHECK(fields[10].unit == DateUnit::DayPeriod);
    CHECK(fields[11].literal == " at ");
    CHECK(fields[12].letters == "ss");
}

TEST_CASE("DatePicker: the text of a subfield, padded by its letters, the 12-hour clock") {
    const DateValue v{2026, 12, 5, 0, 7, 3};
    CHECK(DateSubfieldText({DateUnit::Day, "dd", {}}, v, {}) == "05");
    CHECK(DateSubfieldText({DateUnit::Day, "d", {}}, v, {}) == "5");
    CHECK(DateSubfieldText({DateUnit::Hour, "h", {}}, v, {}) == "12");
    CHECK(DateSubfieldText({DateUnit::Hour, "HH", {}}, v, {}) == "00");
    CHECK(DateSubfieldText({DateUnit::Year, "yy", {}}, v, {}) == "26");
    CHECK(DateSubfieldText({DateUnit::DayPeriod, "a", {}}, v, {"am", "pm"}) == "am");
}

TEST_CASE("DatePicker: a step wraps within the larger unit or carries into it") {
    const DateValue v{2026, 1, 31, 23, 59, 0};
    CHECK(DateStep(v, DateUnit::Day, 1, true) == DateValue{2026, 1, 1, 23, 59, 0});
    CHECK(DateStep(v, DateUnit::Day, 1, false) == DateValue{2026, 2, 1, 23, 59, 0});
    CHECK(DateStep(v, DateUnit::Month, 1, true) == DateValue{2026, 2, 28, 23, 59, 0});
    CHECK(DateStep(v, DateUnit::Minute, 1, false) == DateValue{2026, 2, 1, 0, 0, 0});
    CHECK(DateStep(v, DateUnit::DayPeriod, 1, true).hour == 11);
}

TEST_CASE("DatePicker: digits append, commit at the unit's most digits or when another cannot fit, and are refused out of range") {
    const DateValue v{2026, 2, 1, 0, 0, 0};
    DateDigitResult r = DateInsertDigit({}, DateUnit::Day, false, v, 2);
    CHECK_FALSE(r.commit);
    r = DateInsertDigit(r.edit, DateUnit::Day, false, v, 8);
    CHECK(r.commit);
    CHECK(r.edit.value == 28);
    CHECK(DateInsertDigit({}, DateUnit::Day, false, v, 4).commit);   // 40 would pass 28
    CHECK(DateInsertDigit({3, 1}, DateUnit::Day, false, v, 0).refused);
    CHECK(DateInsertDigit({}, DateUnit::Year, false, v, 2).edit.digits == 1);
}

TEST_CASE("DatePicker: ICU gives a pattern for a skeleton") {
    CHECK(DateSubfieldsOf(Platform::DateFormatFromTemplate("yMd", "en_US")).size() == 5);
    CHECK(Platform::DayPeriodSymbols("en_US").size() == 2);
}
