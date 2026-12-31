#include <doctest/doctest.h>

#include <Glassier/Runtime/Input.h>
#include <Glassier/Runtime/View.h>

#include <memory>
#include <string>
#include <vector>

using namespace Glassier;
using Runtime::Key;
using Runtime::KeyModifiers;
using Runtime::KeyPhase;
using Runtime::PointerPhase;

namespace {

// A control that writes down what it is told.
class Recorder final : public Runtime::InputHandler {
public:
    explicit Recorder(bool takesKeys = false) : takesKeys_(takesKeys) {}
    void OnPointer(PointerPhase phase, Point, Size, int clicks, KeyModifiers) override {
        if (phase == PointerPhase::Down) downs.push_back(clicks);
    }
    bool OnKey(Key, KeyPhase, KeyModifiers) override { return ++keys, takesKeys_; }
    bool TakesText() const override { return true; }
    bool FocusOnPress() const override { return true; }
    std::vector<int> downs;
    int keys = 0;

private:
    bool takesKeys_;
};

// Two controls side by side, fifty points each, nodes 1 and 2.
struct Rig {
    std::shared_ptr<Recorder> left, right;
    Runtime::DrawList list;
    Runtime::InputRouter router;
    explicit Rig(bool leftTakesKeys = false) : left(std::make_shared<Recorder>(leftTakesKeys)), right(std::make_shared<Recorder>()) {
        Runtime::DrawItem a, b;
        a.node = 1, a.kind = "Recorder", a.frame = {0.0, 0.0, 50.0, 20.0}, a.input = left;
        b.node = 2, b.kind = "Recorder", b.frame = {50.0, 0.0, 50.0, 20.0}, b.input = right;
        list = {a, b};
        router.SetList(list, {});
    }
    void Click(double x, int clicks) {
        router.Pointer(PointerPhase::Down, {x, 10.0}, clicks);
        router.Pointer(PointerPhase::Up, {x, 10.0}, clicks);
    }
};

} // namespace

TEST_CASE("InputRouter: the second click of a double click is the first one's control's, wherever the pointer is; a third is hit-tested again") {
    Rig rig;
    rig.Click(10.0, 1);
    rig.Click(60.0, 2);
    CHECK(rig.left->downs == std::vector<int>{1, 2});
    CHECK(rig.right->downs.empty());
    rig.Click(60.0, 3);
    CHECK(rig.right->downs == std::vector<int>{3});
}

TEST_CASE("InputRouter: a press makes its control the first responder at a click count of one only") {
    Rig rig;
    rig.Click(10.0, 1);
    CHECK(rig.router.Focused() == std::optional<std::uint64_t>(1));
    rig.Click(60.0, 3);
    CHECK(rig.right->downs == std::vector<int>{3});
    CHECK(rig.router.Focused() == std::optional<std::uint64_t>(1));
    rig.Click(60.0, 1);
    CHECK(rig.router.Focused() == std::optional<std::uint64_t>(2));
}

TEST_CASE("InputRouter: Tab is the first responder's first; with Control it moves the focus before the responder sees it, and Option does not stop it") {
    Rig rig(true);
    rig.Click(10.0, 1);
    CHECK(rig.router.KeyEvent(Key::Tab, KeyPhase::Down));
    CHECK(rig.router.Focused() == std::optional<std::uint64_t>(1));   // the control took the key
    const int seen = rig.left->keys;
    KeyModifiers control;
    control.control = true;
    CHECK(rig.router.KeyEvent(Key::Tab, KeyPhase::Down, control));
    CHECK(rig.router.Focused() == std::optional<std::uint64_t>(2));
    CHECK(rig.left->keys == seen);
    KeyModifiers option;
    option.option = true;
    CHECK(rig.router.KeyEvent(Key::Tab, KeyPhase::Down, option));   // the right control leaves the key
    CHECK(rig.router.Focused() == std::optional<std::uint64_t>(1));
}

TEST_CASE("InputRouter: Tab goes by place, a scroll view's controls together, and stops at the ends when the loop does not close") {
    // Below a row of two lies a scroll view with two of its own, beside it a third; the list has them in another order.
    std::vector<std::shared_ptr<Recorder>> kept;
    Runtime::DrawList list;
    const auto add = [&](std::uint64_t node, Rect frame, std::optional<Rect> viewport = {}) {
        Runtime::DrawItem item;
        kept.push_back(std::make_shared<Recorder>());
        item.node = node, item.kind = "Recorder", item.frame = frame, item.viewport = viewport, item.input = kept.back();
        list.push_back(item);
    };
    const Rect scroll{0.0, 40.0, 100.0, 60.0};
    add(5, {120.0, 40.0, 50.0, 20.0});
    add(4, {0.0, 150.0, 50.0, 20.0}, scroll);
    add(2, {60.0, 5.0, 50.0, 20.0});
    add(3, {0.0, 40.0, 50.0, 20.0}, scroll);
    add(1, {0.0, 10.0, 50.0, 20.0});
    Runtime::InputRouter router;
    router.SetList(list, {});
    for (const std::uint64_t node : {1, 2, 3, 4, 5, 1}) {
        CHECK(router.KeyEvent(Key::Tab, KeyPhase::Down));
        CHECK(router.Focused() == std::optional(node));
    }
    KeyModifiers shift;
    shift.shift = true;
    CHECK(router.KeyEvent(Key::Tab, KeyPhase::Down, shift));
    CHECK(router.Focused() == std::optional<std::uint64_t>(5));
    router.SetKeyLoopCloses(false);
    CHECK_FALSE(router.KeyEvent(Key::Tab, KeyPhase::Down));
    CHECK(router.Focused() == std::optional<std::uint64_t>(5));
    CHECK(router.EnterKeyLoop(false));
    CHECK(router.Focused() == std::optional<std::uint64_t>(1));
}
