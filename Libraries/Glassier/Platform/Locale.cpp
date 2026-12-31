#include "Icu.h"
#include "SystemLocale.h"

#include <Glassier/Platform/Locale.h>

#include <algorithm>
#include <functional>
#include <memory>
#include <mutex>
#include <numeric>
#include <optional>

namespace Glassier::Platform {

namespace {

// The process's languages and locale when set (SetProcessLanguages).
struct ProcessLocale {
    std::mutex mutex;
    std::vector<std::string> languages;
    std::string locale;
};

// Who is told of other languages. Its lock is held while they are, so one that is given up is not called any more.
struct Watchers {
    std::recursive_mutex mutex;
    std::vector<std::shared_ptr<const std::function<void()>>> all;
};

//@own: never freed, as a watch may be given up while the process ends
Watchers& Watching() {
    static Watchers& watchers = *new Watchers;
    return watchers;
}

//@own: the process's override, empty until set
ProcessLocale& Process() {
    static ProcessLocale process;
    return process;
}

using LocaleCall = int32_t (*)(const char*, char*, int32_t, UErrorCode*);

//@own: one uloc_* call into a buffer, empty on an ICU error
std::string Call(LocaleCall call, std::string_view id) {
    const std::string in(id);
    char out[ULOC_FULLNAME_CAPACITY + 1] = {};
    UErrorCode status = U_ZERO_ERROR;
    const int32_t length = call(in.c_str(), out, ULOC_FULLNAME_CAPACITY, &status);
    if (U_FAILURE(status) || length < 0 || length > ULOC_FULLNAME_CAPACITY) return {};
    return std::string(out, static_cast<std::size_t>(length));
}

//@own: UTF-16 from ICU as UTF-8
std::string Utf8(const UChar* text, int32_t length) {
    std::string out;
    UErrorCode status = U_ZERO_ERROR;
    int32_t needed = 0;
    u_strToUTF8(nullptr, 0, &needed, text, length, &status);
    if (status != U_BUFFER_OVERFLOW_ERROR && U_FAILURE(status)) return {};
    out.resize(static_cast<std::size_t>(needed));
    status = U_ZERO_ERROR;
    u_strToUTF8(out.data(), needed, nullptr, text, length, &status);
    return U_FAILURE(status) ? std::string() : out;
}

} // namespace

//@own: the process's override, else the system's list
std::vector<std::string> UserLanguages() {
    {
        ProcessLocale& process = Process();
        const std::lock_guard lock(process.mutex);
        if (!process.languages.empty()) return process.languages;
    }
    // Another display language of the system is had at the next sign-in.
    static const std::vector<std::string> system = SystemLanguages();
    return system;
}

//@own: see the header
std::vector<std::string> ProcessLanguages() {
    ProcessLocale& process = Process();
    const std::lock_guard lock(process.mutex);
    return process.languages;
}

//@own: see the header
std::shared_ptr<const void> WatchProcessLanguages(std::function<void()> changed) {
    const auto watcher = std::make_shared<const std::function<void()>>(std::move(changed));
    Watchers& watchers = Watching();
    const std::lock_guard lock(watchers.mutex);
    watchers.all.push_back(watcher);
    return {watcher.get(), [](const void* given) {
        const std::lock_guard held(Watching().mutex);
        std::erase_if(Watching().all, [given](const auto& each) { return each.get() == given; });
    }};
}

//@own: uloc_getDisplayName
std::string LanguageName(std::string_view id, std::string_view in) {
    const std::string of(id), told(in.empty() ? id : in);
    UChar name[256] = {};
    UErrorCode status = U_ZERO_ERROR;
    const int32_t length = uloc_getDisplayName(of.c_str(), told.c_str(), name, 256, &status);
    return U_FAILURE(status) || length <= 0 || length > 256 ? std::string() : Utf8(name, length);
}

//@own: uloc_getDisplayCountry
std::string RegionName(std::string_view region, std::string_view in) {
    const std::string of = "und_" + std::string(region), told(in);
    UChar name[256] = {};
    UErrorCode status = U_ZERO_ERROR;
    const int32_t length = uloc_getDisplayCountry(of.c_str(), told.c_str(), name, 256, &status);
    return U_FAILURE(status) || length <= 0 || length > 256 ? std::string() : Utf8(name, length);
}

//@own: u_strToUpper
std::string UpperCase(std::string_view text, std::string_view locale) {
    const std::string of(locale);
    UErrorCode status = U_ZERO_ERROR;
    int32_t length = 0;
    std::vector<UChar> wide(text.size() + 1), upper(3 * text.size() + 1);
    u_strFromUTF8(wide.data(), static_cast<int32_t>(wide.size()), &length, text.data(), static_cast<int32_t>(text.size()), &status);
    const int32_t written = u_strToUpper(upper.data(), static_cast<int32_t>(upper.size()), wide.data(), length, of.c_str(), &status);
    return U_FAILURE(status) ? std::string(text) : Utf8(upper.data(), written);
}

//@own: uldn_openForContext and uldn_localeDisplayName
std::string LanguageTitle(std::string_view id) {
    const std::string of(id);
    UDisplayContext contexts[] = {UDISPCTX_STANDARD_NAMES, UDISPCTX_CAPITALIZATION_FOR_BEGINNING_OF_SENTENCE, UDISPCTX_LENGTH_FULL};
    UErrorCode status = U_ZERO_ERROR;
    const std::unique_ptr<ULocaleDisplayNames, decltype(&uldn_close)> names(uldn_openForContext(of.c_str(), contexts, 3, &status), &uldn_close);
    if (U_FAILURE(status) || !names) return {};
    UChar name[256] = {};
    const int32_t length = uldn_localeDisplayName(names.get(), of.c_str(), name, 256, &status);
    return U_FAILURE(status) || length <= 0 || length > 256 ? std::string() : Utf8(name, length);
}

//@own: uloc_addLikelySubtags' script
std::string LikelyScript(std::string_view id) {
    const std::string of(id);
    char full[128] = {}, script[ULOC_SCRIPT_CAPACITY + 1] = {};
    UErrorCode status = U_ZERO_ERROR;
    uloc_addLikelySubtags(of.c_str(), full, sizeof full, &status);
    const int32_t length = U_FAILURE(status) ? 0 : uloc_getScript(full, script, ULOC_SCRIPT_CAPACITY, &status);
    return U_FAILURE(status) || length <= 0 ? std::string() : std::string(script, static_cast<std::size_t>(length));
}

//@own: uloc_isRightToLeft
bool RightToLeft(std::string_view id) { return uloc_isRightToLeft(std::string(id).c_str()) != 0; }

//@own: uloc_getISOCountries
std::vector<std::string> IsoRegions() {
    std::vector<std::string> all;
    for (const char* const* one = uloc_getISOCountries(); *one != nullptr; ++one) all.emplace_back(*one);
    return all;
}

//@own: uloc_addLikelySubtags
std::string LikelyRegion(std::string_view id) {
    const std::string of(id);
    char full[128] = {};
    UErrorCode status = U_ZERO_ERROR;
    const int32_t length = uloc_addLikelySubtags(of.c_str(), full, sizeof full, &status);
    return U_FAILURE(status) || length <= 0 || length >= static_cast<int32_t>(sizeof full) ? std::string() : LocaleRegion(full);
}

struct WordFinder::Impl {
    std::unique_ptr<UCollator, decltype(&ucol_close)> collator{nullptr, &ucol_close};
    std::unique_ptr<UBreakIterator, decltype(&ubrk_close)> words{nullptr, &ubrk_close};
    std::unique_ptr<UStringSearch, decltype(&usearch_close)> search{nullptr, &usearch_close};
    std::string written;
    std::vector<UChar> pattern, text;   // which the search reads from

    //@own: u_strFromUTF8 into what is kept
    static int32_t Wide(std::vector<UChar>& to, std::string_view from) {
        UErrorCode status = U_ZERO_ERROR;
        int32_t length = 0;
        to.resize(from.size() + 1);
        u_strFromUTF8(to.data(), static_cast<int32_t>(to.size()), &length, from.data(), static_cast<int32_t>(from.size()), &status);
        return U_FAILURE(status) ? 0 : length;
    }
};

//@own: over ICU's own
WordFinder::WordFinder(std::unique_ptr<Impl> impl) : impl_(std::move(impl)) {}
//@own: Impl is whole here
WordFinder::~WordFinder() = default;

//@re D AppSupport 0x197e8f304
std::unique_ptr<WordFinder> WordFinder::Create(std::string_view locale) {
    auto impl = std::make_unique<Impl>();
    char of[256] = {};
    UErrorCode status = U_ZERO_ERROR;
    locale.copy(of, 128);
    uloc_setKeywordValue("collation", "search", of, sizeof of, &status);
    status = U_ZERO_ERROR;
    impl->collator.reset(ucol_open(of, &status));
    if (U_FAILURE(status) || !impl->collator) return nullptr;
    ucol_setStrength(impl->collator.get(), UCOL_PRIMARY);
    impl->words.reset(ubrk_open(UBRK_WORD, of, nullptr, 0, &status));
    impl->pattern = {u'A', 0}, impl->text = {u'A', 0};
    impl->search.reset(usearch_openFromCollator(impl->pattern.data(), 1, impl->text.data(), 1, impl->collator.get(), nullptr, &status));
    if (U_FAILURE(status) || !impl->words || !impl->search) return nullptr;
    return std::unique_ptr<WordFinder>(new WordFinder(std::move(impl)));
}

//@re D AppSupport 0x197e8930c
bool WordFinder::Begins(std::string_view written, std::string_view text) {
    Impl& own = *impl_;
    if (written.empty() || text.empty()) return false;
    UErrorCode status = U_ZERO_ERROR;
    if (own.written != written) {
        const int32_t length = Impl::Wide(own.pattern, written);
        own.written.clear();
        if (length == 0) return false;
        usearch_setPattern(own.search.get(), own.pattern.data(), length, &status);
        if (U_FAILURE(status)) return false;
        own.written = written;
    }
    const int32_t length = Impl::Wide(own.text, text);
    if (length == 0) return false;
    usearch_setText(own.search.get(), own.text.data(), length, &status);
    int32_t at = usearch_first(own.search.get(), &status);
    if (U_FAILURE(status) || at == USEARCH_DONE) return false;
    ubrk_setText(own.words.get(), own.text.data(), length, &status);
    for (; U_SUCCESS(status) && at != USEARCH_DONE; at = usearch_next(own.search.get(), &status))
        if (ubrk_isBoundary(own.words.get(), at)) return true;
    return false;
}

//@own: ucol_strcollUTF8 at the second strength
std::vector<std::size_t> CollatedOrder(const std::vector<std::string>& texts, std::string_view locale) {
    std::vector<std::size_t> order(texts.size());
    std::iota(order.begin(), order.end(), std::size_t{0});
    const std::string in(locale);
    UErrorCode status = U_ZERO_ERROR;
    const std::unique_ptr<UCollator, decltype(&ucol_close)> collator(ucol_open(in.c_str(), &status), &ucol_close);
    if (U_FAILURE(status) || !collator) return order;
    ucol_setStrength(collator.get(), UCOL_SECONDARY);
    std::ranges::stable_sort(order, [&](std::size_t a, std::size_t b) {
        UErrorCode failed = U_ZERO_ERROR;
        return ucol_strcollUTF8(collator.get(), texts[a].data(), static_cast<int32_t>(texts[a].size()), texts[b].data(), static_cast<int32_t>(texts[b].size()), &failed) == UCOL_LESS;
    });
    return order;
}

//@own: the process's override, else the system's locale as ICU's base name
std::string UserLocale() {
    {
        ProcessLocale& process = Process();
        const std::lock_guard lock(process.mutex);
        if (!process.locale.empty()) return process.locale;
    }
    const std::string name = SystemLocale(), base = name.empty() ? std::string() : LocaleBaseName(name);
    return base.empty() ? std::string("en") : base;
}

//@own: the override kept for UserLanguages and UserLocale, the watchers told once it is set
void SetProcessLanguages(std::vector<std::string> languages, std::string locale) {
    ProcessLocale& process = Process();
    {
        const std::lock_guard lock(process.mutex);
        const bool same = process.languages == languages;
        process.languages = std::move(languages), process.locale = std::move(locale);
        if (same) return;
    }
    Watchers& watchers = Watching();
    const std::lock_guard lock(watchers.mutex);
    const auto told = watchers.all;   // one may give itself up, or watch again
    for (const auto& watcher : told)
        if (*watcher && std::ranges::find(watchers.all, watcher) != watchers.all.end()) (*watcher)();
}

//@own: uloc_getBaseName
std::string LocaleBaseName(std::string_view id) { return Call(uloc_getBaseName, id); }
//@own: uloc_getLanguage
std::string LocaleLanguage(std::string_view id) { return Call(uloc_getLanguage, id); }
//@own: uloc_getCountry
std::string LocaleRegion(std::string_view id) { return Call(uloc_getCountry, id); }
//@own: uloc_getParent
std::string LocaleParent(std::string_view id) { return Call(uloc_getParent, id); }
//@own: uloc_minimizeSubtags
std::string LocaleMinimized(std::string_view id) { return Call(uloc_minimizeSubtags, id); }

//@own: uplrules_open and uplrules_select, opened and closed on every call as CoreFoundation does
std::string PluralCategory(std::string_view locale, double value) {
    const std::string id(locale);
    UErrorCode status = U_ZERO_ERROR;
    UPluralRules* rules = uplrules_open(id.c_str(), &status);
    if (U_FAILURE(status) || rules == nullptr) return {};
    UChar keyword[32] = {};
    const int32_t length = uplrules_select(rules, value, keyword, 32, &status);
    uplrules_close(rules);
    if (U_FAILURE(status) || length <= 0 || length > 32) return {};
    std::string out;
    for (int32_t i = 0; i < length; ++i) out += static_cast<char>(keyword[i]);
    return out;
}

//@own: udatpg_open and udatpg_getBestPattern, opened and closed on every call
std::string DateFormatFromTemplate(std::string_view skeleton, std::string_view locale) {
    const std::string id(locale);
    UErrorCode status = U_ZERO_ERROR;
    UDateTimePatternGenerator* generator = udatpg_open(id.c_str(), &status);
    if (U_FAILURE(status) || generator == nullptr) return {};
    std::u16string wanted;
    for (const char c : skeleton) wanted += static_cast<char16_t>(c);
    UChar pattern[128] = {};
    const int32_t length = udatpg_getBestPattern(generator, reinterpret_cast<const UChar*>(wanted.c_str()), static_cast<int32_t>(wanted.size()), pattern, 128, &status);
    udatpg_close(generator);
    if (U_FAILURE(status) || length <= 0 || length > 128) return {};
    return Utf8(pattern, length);
}

//@own: the system's setting, else whether the locale's preferred hour ('j') is one of the twelve-hour ones
bool UserTwelveHourClock() {
    {
        ProcessLocale& process = Process();
        const std::lock_guard lock(process.mutex);
        if (process.locale.empty())
            if (const std::optional<bool> twelve = SystemTwelveHourClock()) return *twelve;
    }
    return DateFormatFromTemplate("j", UserLocale()).find_first_of("hK") != std::string::npos;
}

//@own: udat_open of the pattern and udat_format, opened and closed on every call
std::string FormatDate(double seconds, std::string_view pattern, std::string_view locale, std::string_view zone) {
    const std::string id(locale), utf8(pattern);
    UErrorCode status = U_ZERO_ERROR;
    std::u16string wide(utf8.size() + 1, u'\0'), place;
    int32_t length = 0;
    u_strFromUTF8(reinterpret_cast<UChar*>(wide.data()), static_cast<int32_t>(wide.size()), &length, utf8.data(), static_cast<int32_t>(utf8.size()), &status);
    for (const char c : zone) place += static_cast<char16_t>(c);
    UDateFormat* format = udat_open(UDAT_PATTERN, UDAT_PATTERN, id.c_str(), zone.empty() ? nullptr : reinterpret_cast<const UChar*>(place.c_str()), static_cast<int32_t>(place.size()),
                                    reinterpret_cast<const UChar*>(wide.data()), length, &status);
    if (U_FAILURE(status) || format == nullptr) return {};
    udat_setContext(format, UDISPCTX_CAPITALIZATION_FOR_STANDALONE, &status);
    UChar text[256] = {};
    status = U_ZERO_ERROR;
    length = udat_format(format, seconds * 1000.0, text, 256, nullptr, &status);
    udat_close(format);
    return U_FAILURE(status) || length > 256 ? std::string() : Utf8(text, length);
}

//@own: unumf_openForSkeletonAndLocale of the unit and unumf_formatDouble, opened and closed on every call
std::string UnitText(double value, std::string_view unit, std::string_view locale) {
    const std::string id(locale);
    std::u16string skeleton = u"unit/";
    for (const char c : unit) skeleton += static_cast<char16_t>(c);
    skeleton += u" unit-width-full-name";
    UErrorCode status = U_ZERO_ERROR;
    UNumberFormatter* const format = unumf_openForSkeletonAndLocale(reinterpret_cast<const UChar*>(skeleton.data()), static_cast<int32_t>(skeleton.size()), id.c_str(), &status);
    UFormattedNumber* const result = unumf_openResult(&status);
    unumf_formatDouble(format, value, result, &status);
    UChar text[128] = {};
    const int32_t length = unumf_resultToString(result, text, 128, &status);
    unumf_closeResult(result), unumf_close(format);
    return U_FAILURE(status) || length > 128 ? std::string() : Utf8(text, length);
}

//@own: udat_open of the locale and udat_getSymbols UDAT_AM_PMS
std::vector<std::string> DayPeriodSymbols(std::string_view locale) {
    const std::string id(locale);
    UErrorCode status = U_ZERO_ERROR;
    UDateFormat* format = udat_open(UDAT_DEFAULT, UDAT_DEFAULT, id.c_str(), nullptr, 0, nullptr, 0, &status);
    if (U_FAILURE(status) || format == nullptr) return {};
    std::vector<std::string> out;
    for (int32_t i = 0; i < 2; ++i) {
        UChar symbol[64] = {};
        UErrorCode got = U_ZERO_ERROR;
        const int32_t length = udat_getSymbols(format, UDAT_AM_PMS, i, symbol, 64, &got);
        if (U_FAILURE(got) || length <= 0 || length > 64) break;
        out.push_back(Utf8(symbol, length));
    }
    udat_close(format);
    return out;
}

} // namespace Glassier::Platform
