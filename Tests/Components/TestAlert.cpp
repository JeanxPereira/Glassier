#include <Glassier/Components/Alert.h>

#include <doctest/doctest.h>

using namespace Glassier;
using namespace Glassier::Components;

namespace {

// Every character 6 points wide.
class Six : public LabelMeasure {
public:
    Size Measure(const std::string& utf8, double, double, std::vector<std::string>&) const override { return {6.0 * static_cast<double>(utf8.size()), 16.0}; }
};

AlertContent Content(std::string message, std::string informative, std::vector<std::string> buttons) {
    AlertContent content;
    content.message = std::move(message), content.informative = std::move(informative);
    for (std::string& title : buttons) content.buttons.push_back({std::move(title), {}});
    return content;
}

} // namespace

TEST_CASE("the alert's layout: the width its texts ask for, the alignment and the buttons") {
    const Six measure;
    const auto lay = [&](const AlertContent& content) { return LayOutAlert(content, measure, 2.0); };
    CHECK(lay(Content("Short", "One line", {"OK"})).centred);
    CHECK(lay(Content("Short", "One line", {"OK"})).width == 260.0);
    // 36 characters: 216 and 4 of the cell, 44 of the margins; both under 265.
    CHECK(lay(Content(std::string(36, 'a'), "", {"OK"})).width == 264.0);
    // One past 269 leaves the widening to those under 265, and wraps.
    AlertLayout layout = lay(Content(std::string(36, 'a'), "a text of several words that goes on past one line", {"OK"}));
    CHECK(layout.width == 264.0);
    CHECK_FALSE(layout.centred);
    AlertContent progress = Content("Short", "One line", {"Cancel"});
    progress.progress = 0.5;
    CHECK_FALSE(lay(progress).centred);
    CHECK(lay(Content("a", "b\n\nc", {"OK"})).textSpacing == 16.0);
    CHECK(lay(Content("a", "b", {"OK"})).textSpacing == 10.0);

    CHECK(lay(Content("a", "b", {"Download", "Cancel"})).sideBySide);
    CHECK_FALSE(lay(Content("a", "b", {"OK"})).sideBySide);
    CHECK_FALSE(lay(Content("a", "b", {"A title far too long", "Cancel"})).sideBySide);
    CHECK_FALSE(lay(Content("a", "b", {"One", "Two", "Three"})).sideBySide);
}

TEST_CASE("the alert's buttons: their order one over the other and their keys") {
    const AlertContent content = Content("a", "b", {"Save", "Cancel", "Delete"});
    CHECK(StackedAlertButtons(content) == std::vector<std::size_t>{0, 2, 1});
    CHECK(AlertButtonFor(content, Runtime::Key::Return, {}) == 0u);
    CHECK(AlertButtonFor(content, Runtime::Key::Escape, {}) == 1u);
    CHECK_FALSE(AlertButtonFor(content, Runtime::Key::Return, {.control = true}).has_value());
    CHECK_FALSE(AlertButtonFor(Content("a", "b", {"Not Now"}), Runtime::Key::Escape, {}).has_value());
    const AlertContent alone = Content("a", "b", {"Cancel"});
    CHECK_FALSE(AlertButtonFor(alone, Runtime::Key::Return, {}).has_value());
    CHECK(AlertButtonFor(alone, Runtime::Key::Escape, {}) == 0u);
}

TEST_CASE("the buttons a view's actions become: the Cancel that is added, the order of two and the room for three") {
    using Role = AlertButtonRole;
    const auto titles = [](std::vector<AlertButton> actions, bool dialog) {
        std::vector<std::string> out;
        for (const AlertButton& button : AlertButtonsOf(std::move(actions), dialog)) out.push_back(button.title + (button.role == Role::Cancel ? "*" : ""));
        return out;
    };
    const AlertButton keep{"Keep", {}, Role::Cancel}, erase{"Erase", {}, Role::Destructive}, move{"Move", {}}, copy{"Copy", {}}, off{"Off", {}, Role::None, true};
    using Titles = std::vector<std::string>;
    CHECK(titles({move}, false) == Titles{"Move"});
    CHECK(titles({}, false) == Titles{"OK"});
    CHECK(titles({off}, true) == Titles{"Off", "OK"});
    CHECK(titles({keep, erase}, true) == Titles{"Erase", "Keep*"});
    CHECK(titles({move, copy, erase, keep}, true) == Titles{"Move", "Copy", "Erase", "OK*"});
    CHECK(AlertButtonsOf({move}, true).size() == 2);
    CHECK(AlertButtonsOf({erase}, false).back().role == Role::Cancel);
}
