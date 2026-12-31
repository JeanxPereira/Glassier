#pragma once

#include <cstddef>
#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

// The user's languages and locale, and the locale data the localized-string lookup asks ICU for (CoreFoundation calls
// libicucore; Glassier calls the system's ICU: icu.dll on Windows).
namespace Glassier::Platform {

// The user's preferred languages, best first, as language identifiers ("pt-BR", "en-US"): AppleLanguages' counterpart.
std::vector<std::string> UserLanguages();
// The user's formatting locale ("pt_BR"): the locale a format call passes on.
std::string UserLocale();
// Languages and a locale that replace the user's for this process (AppleLanguages and AppleLocale given as arguments,
// the argument domain over the user's); empty restores the user's. From any thread: a program's windows are drawn again in them.
void SetProcessLanguages(std::vector<std::string> languages, std::string locale = {});
// What SetProcessLanguages gave; empty when the process follows the user's.
std::vector<std::string> ProcessLanguages();
// `changed` is called when SetProcessLanguages gives others, on its thread, for as long as what is returned is kept.
std::shared_ptr<const void> WatchProcessLanguages(std::function<void()> changed);
// A language's name in `in`, its own by default ("português (Brasil)"): uloc_getDisplayName. Empty when ICU refuses it.
std::string LanguageName(std::string_view id, std::string_view in = {});
// A text in a language's capitals (u_strToUpper); itself when ICU refuses it.
std::string UpperCase(std::string_view text, std::string_view locale);
// A region's name ("BR") in a language: uloc_getDisplayCountry. Empty when ICU refuses it.
std::string RegionName(std::string_view region, std::string_view in);
// A language's own name as a sentence begins ("Português"): uldn_localeDisplayName. Empty when ICU refuses it.
std::string LanguageTitle(std::string_view id);
// The script a language is most likely in ("Deva" for "hi"), the same way.
std::string LikelyScript(std::string_view id);
// Whether a language is written from right to left: uloc_isRightToLeft.
bool RightToLeft(std::string_view id);
// The countries' codes: uloc_getISOCountries.
std::vector<std::string> IsoRegions();
// The region a language is most likely of ("BR" for "pt"): uloc_addLikelySubtags. Empty when ICU refuses it.
std::string LikelyRegion(std::string_view id);
// The places of texts in the order a locale's collation gives them, without regard to case; as they are when ICU refuses it.
std::vector<std::size_t> CollatedOrder(const std::vector<std::string>& texts, std::string_view locale);

// Finds what is written at the beginning of a text's word as a locale searches: without regard to case or accents (usearch over the "search"
// collation at its first strength, ubrk's words). Null when ICU refuses the locale.
class WordFinder {
public:
    static std::unique_ptr<WordFinder> Create(std::string_view locale);
    ~WordFinder();
    bool Begins(std::string_view written, std::string_view text);

private:
    struct Impl;
    explicit WordFinder(std::unique_ptr<Impl> impl);
    std::unique_ptr<Impl> impl_;
};

// uloc_getBaseName, uloc_getLanguage, uloc_getCountry, uloc_getParent and uloc_minimizeSubtags of an identifier; empty when
// ICU refuses it.
std::string LocaleBaseName(std::string_view id);
std::string LocaleLanguage(std::string_view id);
std::string LocaleRegion(std::string_view id);
std::string LocaleParent(std::string_view id);
std::string LocaleMinimized(std::string_view id);

// The plural category ("zero", "one", "two", "few", "many", "other") of `value` in `locale`: uplrules_open and
// uplrules_select. Empty when ICU refuses the locale.
std::string PluralCategory(std::string_view locale, double value);

// dateFormatFromTemplate:options:locale:'s answer: the pattern ICU's date-time pattern generator gives for a skeleton ("yMd", "jm")
// in `locale` (udatpg_getBestPattern), UTF-8; empty when ICU refuses either.
std::string DateFormatFromTemplate(std::string_view skeleton, std::string_view locale);
// Whether the user's clock counts to twelve (NSLocale's _usesTwelveHourClock): the system's own setting, else the locale's custom.
bool UserTwelveHourClock();
// A moment, in seconds since 1970, in a date pattern ("EEE d MMM HH:mm") and the machine's time zone, as a formatter with
// NSFormattingContextStandalone writes it (udat_setContext UDISPCTX_CAPITALIZATION_FOR_STANDALONE); empty when ICU refuses the locale.
// `zone`: another time zone's identifier.
std::string FormatDate(double seconds, std::string_view pattern, std::string_view locale, std::string_view zone = {});
// The locale's AM and PM symbols (udat_getSymbols UDAT_AM_PMS of the Gregorian calendar), UTF-8; empty when ICU refuses the locale.
std::vector<std::string> DayPeriodSymbols(std::string_view locale);
// A length of time in one unit, written out ("2 hours", "2 horas"), as NSDateComponentsFormatter's full style writes a single component: the number
// formatter's measure unit in its full name. `unit` ICU's ("hour", "minute"); empty when ICU refuses either.
std::string UnitText(double value, std::string_view unit, std::string_view locale);

} // namespace Glassier::Platform
