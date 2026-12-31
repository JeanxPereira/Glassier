#include <GlassierApp/App.h>
#include <GlassierApp/MainMenu.h>

#include <doctest/doctest.h>

#include <chrono>
#include <future>
#include <string>
#include "../Unverified.h"
#include <vector>

#if defined(_WIN32)
#include <process.h>
#else
#include <unistd.h>
#endif

using namespace Glassier;
using namespace Glassier::App;

namespace {

Components::MenuItem Item(std::string title) {
    Components::MenuItem item;
    item.title = std::move(title);
    return item;
}

AppMenus Sample() {
    Components::MenuItem quit = Item("Quit <Memoji> & go"), more = Item("More"), off = Item("Off");
    quit.keyEquivalent = "\xE2\x8C\x98Q", quit.symbol = "power";
    off.enabled = false, off.checked = true;
    more.submenu = {Item("Inner"), off};
    return {{{"Memoji", {Item("About"), Components::MenuItem::Separator(), quit}}, {"View", {more, Item("Last")}}}};
}

std::uint32_t OwnProcess() {
#if defined(_WIN32)
    return static_cast<std::uint32_t>(_getpid());
#else
    return static_cast<std::uint32_t>(getpid());
#endif
}

} // namespace

TEST_CASE("MainMenu: a menu read back from its text is the one written, and each item answers with its place") {
    std::vector<std::size_t> chosen;
    const auto read = ReadMenus(WriteMenus(Sample()), [&](std::size_t item) { chosen.push_back(item); });
    REQUIRE(read);
    REQUIRE(read->menus.size() == 2);
    CHECK(read->menus[0].title == "Memoji");
    REQUIRE(read->menus[0].items.size() == 3);
    CHECK(read->menus[0].items[1].separator);
    const Components::MenuItem& quit = read->menus[0].items[2];
    CHECK(quit.title == "Quit <Memoji> & go");
    CHECK(quit.keyEquivalent == "\xE2\x8C\x98Q");
    CHECK(quit.symbol == "power");
    REQUIRE(read->menus[1].items[0].submenu.size() == 2);
    const Components::MenuItem& off = read->menus[1].items[0].submenu[1];
    CHECK_FALSE(off.enabled);
    CHECK(off.checked);
    quit.action(), off.action(), read->menus[1].items[1].action();
    CHECK(chosen == std::vector<std::size_t>{2, 5, 6});
}

TEST_CASE("MainMenu: the number an item answers with finds the same item in the program that wrote it") {
    const AppMenus app = Sample();
    CHECK(ItemAt(app, 0)->title == "About");
    CHECK(ItemAt(app, 2)->title == "Quit <Memoji> & go");
    CHECK(ItemAt(app, 4)->title == "Inner");
    CHECK(ItemAt(app, 6)->title == "Last");
    CHECK(ItemAt(app, 7) == nullptr);
}

TEST_CASE("StandardMenus: the program's items in the standard places, its menus before Window, Close where a File menu is") {
    const std::filesystem::path assets = FindAssets();
    if (assets.empty()) return void(Unverified() << "Apple's files\n");
    const auto titles = [](const AppMenus& app) {
        std::string out;
        for (const AppMenus::Menu& menu : app.menus) {
            out += menu.title + ":";
            for (const Components::MenuItem& item : menu.items) out += item.separator ? " |" : " " + item.KeyText();
            out += "\n";
        }
        return out;
    };
    StandardActions actions;
    actions.close = [] {};
    std::string error;
    const auto plain = StandardMenus(assets, "Memoji", actions, &error);
    REQUIRE_MESSAGE(plain, error);
    CHECK(plain->menus.size() == 5);
    CHECK(titles(*plain).find(": \u2318W \u2318M  | \n") != std::string::npos);
    Components::MenuItem pin = Item("Pin"), save = Item("Save");
    pin.shortcut = {{Runtime::Key::P}}, save.shortcut = {{Runtime::Key::S}};
    const Commands own{.menus = {{"Note", {pin}}}, .groups = {{CommandPlacement::SaveItem, {save}}, {CommandPlacement::Help, {}, CommandGroup::Way::Replacing}}};
    const auto with = StandardMenus(assets, "Memoji", actions, &error, own);
    REQUIRE(with);
    REQUIRE(with->menus.size() == 6);   // no Help
    CHECK(titles(*with).find(": \u2318W \u2318S\n") != std::string::npos);
    CHECK(with->menus[4].title == "Note");
}

TEST_CASE("MainMenu: what is not a menu's text is refused") {
    const auto ignore = [](std::size_t) {};
    CHECK_FALSE(ReadMenus("", ignore));
    CHECK_FALSE(ReadMenus("<?xml version=\"1.0\"?><plist><string>no</string></plist>", ignore));
    CHECK_FALSE(ReadMenus("<?xml version=\"1.0\"?><plist><array><dict><key>Title</key><string>A</string></dict></array></plist>", ignore));
}

TEST_CASE("MainMenu: a published menu is found by its process, what is chosen in it runs there, and it goes with its owner") {
    const auto process = OwnProcess();
    std::promise<int> ran;
    std::future<int> answer = ran.get_future();
    {
        AppMenus app = Sample();
        app.menus[0].items[2].action = [&ran] { ran.set_value(7); };
        const MainMenu published(std::move(app));
        const auto found = MenusOfProcess(process);
        REQUIRE(found);
        REQUIRE(found->menus.size() == 2);
        found->menus[0].items[2].action();
        REQUIRE(answer.wait_for(std::chrono::seconds(5)) == std::future_status::ready);
        CHECK(answer.get() == 7);
    }
    CHECK_FALSE(MenusOfProcess(process));
}
