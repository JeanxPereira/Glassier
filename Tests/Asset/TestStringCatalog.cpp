// A String Catalog compiled to the loctable a program has in it, looked up and formatted (Asset/StringCatalog.h, Asset/Strings.h).
#include <Glassier/Asset/Bundle.h>
#include <Glassier/Asset/StringCatalog.h>
#include <Glassier/Components/ViewTree.h>
#include <Glassier/Platform/Locale.h>
#include <GlassierTests/Strings.h>

#include <doctest/doctest.h>

#include <algorithm>
#include <memory>
#include <string>
#include <vector>

using namespace Glassier;
using namespace Glassier::Asset;

namespace {

std::string Unit(const std::string& text) { return R"({"stringUnit":{"state":"translated","value":")" + text + R"("}})"; }
std::string CatalogOf(const std::string& strings) { return R"({"sourceLanguage":"en","version":"1.0","strings":{)" + strings + "}}"; }

struct Compiled {
    CompiledStrings made;
    std::unique_ptr<Bundle> bundle;
    std::string Text(const char* key, const char* language, std::vector<FormatArgument> arguments = {}) const {
        return Format(bundle->Localized(key, {}, {}, {language}), arguments, "en");
    }
};

Compiled Compile(const std::string& strings) {
    std::string error;
    std::optional<CompiledStrings> made = CompileStringCatalog(CatalogOf(strings), &error);
    REQUIRE_MESSAGE(made, error);
    // As a program has it: written, and read again.
    auto bundle = Bundle::FromLoctable(WriteXmlPropertyList(made->loctable), made->sourceLanguage);
    REQUIRE(bundle->Seams().empty());
    return {std::move(*made), std::move(bundle)};
}

std::string Refused(const std::string& strings) {
    std::string error;
    CHECK_FALSE(CompileStringCatalog(CatalogOf(strings), &error));
    return error;
}

} // namespace

TEST_CASE("String Catalog: a language is matched, and what it lacks is the source's with the source's plural rules") {
    const Compiled c = Compile(R"("Save":{"localizations":{"pt-BR":)" + Unit("Salvar") + R"(,"ru":)" + Unit("X & <Y>") + R"(}},)"
                               R"("greeting":{"localizations":{"en":)" + Unit("Hello, %@") + R"(}},"New":{"localizations":{"pt-BR":{"stringUnit":{"state":"new","value":""}}}},)"
                               R"("%lld left":{"localizations":{"en":{"variations":{"plural":{"one":)" + Unit("%lld file") + R"(,"other":)" + Unit("%lld files") + "}}}}}");
    CHECK(c.made.languages == std::vector<std::string>{"en", "pt-BR", "ru"});
    CHECK(c.Text("Save", "pt-PT") == "Salvar");
    CHECK(c.Text("Save", "ru") == "X & <Y>");
    CHECK(c.Text("Save", "ja") == "Save");
    CHECK(c.Text("greeting", "pt-BR", {std::string("Ana")}) == "Hello, Ana");
    CHECK(c.Text("New", "pt-BR") == "New");
    CHECK(c.Text("%lld left", "pt-BR", {std::int64_t(0)}) == "0 files");   // Portuguese's 0 is "one", English's "other"
    CHECK(c.Text("%lld left", "pt-BR", {std::int64_t(1)}) == "1 file");
    CHECK(c.made.arguments.at("greeting") == "@");
    CHECK(c.made.arguments.at("%lld left") == "i");
    CHECK(c.made.warnings.size() == 2);
}

TEST_CASE("String Catalog: a plural wherever its number is, and two in one text") {
    const Compiled c = Compile(R"("%@ has %lld files":{"localizations":{"en":{"variations":{"plural":{"one":)" + Unit("%@ has one file") + R"(,"other":)" + Unit("%@ has %lld files") + R"(}}},)"
                               R"("ru":{"variations":{"plural":{"one":)" + Unit("%2$lld F1 %1$@") + R"(,"few":)" + Unit("%2$lld F2 %1$@") + R"(,"other":)" + Unit("%2$lld F5 %1$@") + R"(}}}}},)"
                               R"("both":{"localizations":{"en":{"stringUnit":{"state":"translated","value":"%#@files@ in %#@folders@, 100%%"},"substitutions":{)"
                               R"("files":{"argNum":1,"formatSpecifier":"lld","variations":{"plural":{"one":)" + Unit("%arg file") + R"(,"other":)" + Unit("%arg files") + R"(}}},)"
                               R"("folders":{"argNum":2,"formatSpecifier":"lld","variations":{"plural":{"one":)" + Unit("%arg folder") + R"(,"other":)" + Unit("%arg folders") + "}}}}}}}");
    const auto of = [](std::int64_t n) { return std::vector<FormatArgument>{std::string("Ana"), n}; };
    CHECK(c.made.arguments.at("%@ has %lld files") == "@i");
    CHECK(c.Text("%@ has %lld files", "en", of(1)) == "Ana has one file");
    CHECK(c.Text("%@ has %lld files", "en", of(4)) == "Ana has 4 files");
    CHECK(c.Text("%@ has %lld files", "ru", of(21)) == "21 F1 Ana");
    CHECK(c.Text("%@ has %lld files", "ru", of(3)) == "3 F2 Ana");
    CHECK(c.Text("%@ has %lld files", "ru", of(11)) == "11 F5 Ana");
    CHECK(c.Text("both", "en", {std::int64_t(1), std::int64_t(2)}) == "1 file in 2 folders, 100%");
}

TEST_CASE("String Catalog: what would format wrong is refused by name") {
    CHECK(Refused(R"("%lld":{"localizations":{"de":)" + Unit("%@") + "}}").find("'%lld' in de: argument 1") == 0);
    CHECK(Refused(R"("a":{"localizations":{"de":)" + Unit("%@") + "}}").find("not the source's") != std::string::npos);
    CHECK(Refused(R"("100%":{})").find("%%") != std::string::npos);
    CHECK(Refused(R"("n %lld":{"localizations":{"en":{"variations":{"plural":{"one":)" + Unit("1") + "}}}}}").find("'other'") != std::string::npos);
    std::string error;
    CHECK_FALSE(CompileStringCatalog("[]", &error));
}

TEST_CASE("String Catalog: the strings a source writes are added, those there kept") {
    const std::vector<std::string> keys = LocalizedKeys("// \"no\"_localized\nText(\"A \\\"b\\\"\"_localized); f('\"', 1'000, \"plain\"); /* \"no\"_localized */ R\"(\"no\"_localized)\"; \"%lld x\"_localized(n); \"A \\\"b\\\"\"_localized");
    CHECK(keys == std::vector<std::string>{"A \"b\"", "%lld x"});
    const std::string json = CatalogOf(R"("Kept":{"localizations":{"de":)" + Unit("Da") + "}}");
    std::string error;
    const std::optional<std::string> grown = AddKeys(json, keys, &error);
    REQUIRE(grown);
    const std::optional<CompiledStrings> made = CompileStringCatalog(*grown, &error);
    REQUIRE_MESSAGE(made, error);
    CHECK(made->arguments.size() == 3);
    CHECK(made->loctable.Find("de")->Find("Kept")->text == "Da");
    CHECK_FALSE(AddKeys(*grown, keys, &error));
}

TEST_CASE("\"...\"_localized: a body follows the process's languages, and a view its own") {
    using namespace GlassierTests::Literals;
    struct Restore {
        ~Restore() { Platform::SetProcessLanguages({}); }
    } restore;
    struct Words {
        std::shared_ptr<std::vector<std::string>> seen;
        Runtime::State<int> count = 1;
        Runtime::Element body() {
            seen->push_back("%lld files"_localized(*count));
            return Runtime::Spacer();
        }
    };
    const auto seen = std::make_shared<std::vector<std::string>>(), fixed = std::make_shared<std::vector<std::string>>();
    Platform::SetProcessLanguages({"en"});
    int told = 0;
    auto watch = Platform::WatchProcessLanguages([&] { ++told; });
    Components::ViewTree tree(Runtime::VStack({}, std::vector<Runtime::Element>{Words{seen}, Runtime::Element(Words{fixed}).Environment<LanguagesKey>({"en"})}));
    tree.Layout({100, 100}, {});
    CHECK(seen->back() == "1 file");
    const std::size_t runs = fixed->size();
    Platform::SetProcessLanguages({"pt-BR"});
    CHECK(told == 1);
    tree.Layout({100, 100}, {});
    CHECK(seen->back() == "1 arquivo");
    CHECK(fixed->back() == "1 file");
    CHECK(fixed->size() >= runs);
    const std::string outside = "Save"_localized;
    CHECK(outside == "Salvar");
    watch.reset();
    Platform::SetProcessLanguages({"en"});
    CHECK(told == 1);
}
