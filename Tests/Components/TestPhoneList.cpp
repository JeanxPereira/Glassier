#include "Components/Phone/PhoneList.h"
#include "Components/Phone/PhoneRefresh.h"
#include "Components/Phone/PhoneSwipe.h"
#include "Components/SwipeActions/SwipeRow.h"

#include <Glassier/Components/Primitives.h>
#include <Glassier/Components/ScrollContainer.h>

#include <doctest/doctest.h>

#include <memory>
#include <string>
#include <vector>

using namespace Glassier;
using namespace Glassier::Components;
using namespace Glassier::Runtime;

namespace {

// A row of 370 in a screen of 402, with two buttons of 50 at its right.
PhoneSwipeModel Row(bool destructive, bool full = true) {
    PhoneSwipeModel model;
    model.SetGeometry(370.0, 16.0, {}, {{50.0, 50.0}, full, destructive});
    return model;
}
double Settle(PhoneSwipeModel& model, double now) {
    for (int i = 0; i < 1000 && model.Step(now); ++i) now += 0.01;
    return now;
}

// Two rows of which one at most is open.
struct Rows {
    bool phone = false;
    State<std::string> open = std::string();
    Element body() {
        const auto row = [&](const std::string& id) {
            RowSwipes swipes;
            swipes.trailing = {{.title = "Delete"}};
            Element content = Shape(ShapeKind::Rectangle, Color{}).Frame(300.0, 52.0);
            return phone ? PhoneSwipingRow(std::move(content), id, std::move(swipes), open, 16.0) : SwipingRow(std::move(content), id, std::move(swipes), open, 16.0);
        };
        return VStack({.spacing = 0.0}, row("a"), row("b"));
    }
};

} // namespace

TEST_CASE("An iPhone's list: a row that is moved goes where its middle is, and the rows between make room") {
    const std::vector<LazyRowPlace> rows{{0, 0, 0.0, 50.0}, {1, 0, 100.0, 50.0}, {1, 1, 150.0, 50.0}, {1, 2, 200.0, 50.0}};
    const PhoneRowMove down{.section = 1, .from = 0, .to = 0, .pressed = 110.0, .start = 100.0, .length = 50.0};
    PhoneRowMove move = MovedTo(down, 130.0, rows);
    CHECK(move.to == 0);
    CHECK(move.by == 20.0);
    move = MovedTo(down, 190.0, rows);
    CHECK(move.to == 2);
    CHECK(move.ShiftOf(1) == -50.0);
    CHECK(move.ShiftOf(2) == -50.0);
    CHECK(move.ShiftOf(0) == 0.0);
    CHECK(move.PlaceOf(1) == 0);
    // Past the section it stays at its end.
    CHECK(MovedTo(down, 900.0, rows).to == 2);
    const PhoneRowMove up{.section = 1, .from = 2, .to = 2, .pressed = 210.0, .start = 200.0, .length = 50.0};
    move = MovedTo(up, -50.0, rows);
    CHECK(move.to == 0);
    CHECK(move.ShiftOf(1) == 50.0);
    CHECK(move.PlaceOf(0) == 1);
}

TEST_CASE("An iPhone's list: an index that has no room for every letter has dots, and keeps its ends") {
    std::vector<std::string> titles;
    for (char c = 'A'; c <= 'Z'; ++c) titles.emplace_back(1, c);
    titles.emplace_back("#");
    CHECK(IndexTitles(titles, 27.0 * 14.0, 14.0) == titles);
    const std::vector<std::string> some = IndexTitles(titles, 15.0 * 14.0, 14.0);
    CHECK(some.size() <= 15);
    CHECK(some.front() == "A");
    CHECK(some[1] == "•");
    CHECK(some[some.size() - 2] == "Z");
    CHECK(some.back() == "#");
    // The finger's height is a share of all the titles, shown or not.
    CHECK(IndexTitleAt(100.0, 100.0, 270.0, 27) == 0);
    CHECK(IndexTitleAt(235.0, 100.0, 270.0, 27) == 13);
    CHECK(IndexTitleAt(370.0, 100.0, 270.0, 27) == 26);
    CHECK_FALSE(IndexTitleAt(99.0, 100.0, 270.0, 27));
}

TEST_CASE("An iPhone's swipe: the row opens past the half at rest, and by the finger's way when it is fast") {
    PhoneSwipeModel model = Row(false);
    CHECK(model.OpensAt() == 130.0);
    CHECK_FALSE(model.Begin(10.0, 300.0, 0.0));
    CHECK(model.Begin(-60.0, 300.0, 0.0));
    model.End(1.0);
    CHECK_FALSE((Settle(model, 1.0), model.Shown()));
    model.Begin(-70.0, 300.0, 20.0), model.End(21.0);
    CHECK((Settle(model, 21.0), model.Offset()) == -130.0);
    model.Begin(1.0, 200.0, 40.0), model.Move(10.0, 210.0, 40.01), model.End(40.02);
    CHECK_FALSE((Settle(model, 40.02), model.Shown()));
}

TEST_CASE("An iPhone's swipe: one all the way does the first action, a destructive one as its row is gone") {
    for (const bool destructive : {false, true}) {
        PhoneSwipeModel model = Row(destructive);
        int done = 0;
        model.consumed = [&](bool leading) { done += leading ? 0 : 1; };
        model.Begin(-10.0, 360.0, 0.0);
        model.Move(-*model.ConfirmsAt(), 200.0, 1.0);
        CHECK(model.Confirmed());
        // Back before it, it is not.
        model.Move(60.0, 200.0, 2.0);
        CHECK_FALSE(model.Confirmed());
        model.Move(-60.0, 200.0, 3.0), Settle(model, 3.0);
        model.End(4.0);
        CHECK(done == (destructive ? 0 : 1));
        Settle(model, 4.0);
        CHECK(done == 1);
        CHECK_FALSE(model.Shown());
    }
    PhoneSwipeModel without = Row(false, false);
    without.Begin(-360.0, 0.0, 0.0);
    CHECK_FALSE(without.Confirmed());
}

TEST_CASE("An iPhone's swipe: a button's title is under its picture in a tall row, beside it in a low one, and gone where there is no room") {
    using Kind = PhoneSwipeLabel::Kind;
    const PhoneSwipeParts both{true, true, {40.0, 16.0}, 15.0};
    CHECK(PhoneSwipeLabels({both, both}, 370.0, 90.0)[0].kind == Kind::Under);
    CHECK(PhoneSwipeLabels({both, both}, 370.0, 52.0)[0].kind == Kind::Inline);
    CHECK(PhoneSwipeLabels({both, both}, 150.0, 52.0)[0].kind == Kind::Symbol);
    // A title alone is always there.
    CHECK(PhoneSwipeLabels({{false, true, {40.0, 16.0}}}, 30.0, 52.0)[0].kind == Kind::Inline);
}

TEST_CASE("Swiped rows: one that opens closes the other, on a Mac and on an iPhone") {
    for (const bool phone : {false, true}) {
        CAPTURE(phone);
        Graph graph{Element(Rows{phone})};
        const auto inputs = [&] {
            graph.Update(), graph.Layout({300.0, 104.0});
            std::vector<std::shared_ptr<InputHandler>> out;
            for (const DrawItem& item : graph.Draw())
                if (item.input && item.input->TakesPan()) out.push_back(item.input);
            return out;
        };
        double now = 1.0;
        const auto settle = [&] {
            for (int i = 0; i < 300; ++i, now += 0.02)
                for (const auto& input : inputs()) input->Wake(now);
        };
        // How far a row's content stands from its place.
        const auto swipe = [&](std::size_t row) {
            auto all = inputs();
            REQUIRE(all.size() == 2);
            ScrollEvent event;
            event.phase = ScrollPhase::Began, event.pointsX = -120.0, event.position = {150.0, 20.0};
            REQUIRE(all[row]->OnPan(event, now));
            event.phase = ScrollPhase::Ended, event.pointsX = 0.0, now += 1.0;
            inputs()[row]->OnPan(event, now);
            settle();
        };
        const auto shown = [&] {
            graph.Update(), graph.Layout({300.0, 104.0});
            int count = 0;
            for (const auto& input : inputs()) {
                ScrollEvent back;
                back.phase = ScrollPhase::Began, back.pointsX = 5.0;
                const bool open = input->OnPan(back, now);   // only an open row goes to the right
                if (open) back.phase = ScrollPhase::Cancelled, back.pointsX = 0.0, input->OnPan(back, now + 1.0);
                count += open;
            }
            return count;
        };
        swipe(0);
        CHECK(shown() == 1);
        settle(), swipe(1);
        CHECK(shown() == 1);
    }
}

TEST_CASE("An iPhone's refresh: it begins once the pull is enough under the finger, and is over when the content is back") {
    using State = PhoneRefreshModel::State;
    constexpr double kHeight = 700.0;
    const double enough = PhoneRefreshModel::Enough(kHeight);
    PhoneRefreshModel model;
    CHECK_FALSE(model.Tell(enough, false, kHeight));   // what nobody pulls
    CHECK(model.Now() == State::Idle);
    CHECK_FALSE(model.Tell(enough * 0.5, true, kHeight));
    CHECK(model.Now() == State::Revealing);
    CHECK(model.Revealed() == doctest::Approx(0.5));
    CHECK(model.Tell(enough, true, kHeight));
    CHECK_FALSE(model.Tell(enough + 9.0, true, kHeight));
    SUBCASE("let go before it is done") {
        model.Tell(PhoneRefreshHeight, false, kHeight);
        model.End(false);
        CHECK(model.Now() == State::Leaving);
        model.Tell(0.0, false, kHeight);
        CHECK(model.Now() == State::Idle);
    }
    SUBCASE("held as it is done: the same pull does not begin it again") {
        model.End(true);
        CHECK(model.Now() == State::LeavingHeld);
        CHECK_FALSE(model.Tell(enough + 20.0, true, kHeight));
        CHECK(model.Now() == State::LeavingHeld);
        model.Tell(enough, false, kHeight);
        CHECK(model.Now() == State::Leaving);
    }
}

TEST_CASE("Scroll physics: content rests under the room over it, and goes back once that is gone, however short it is") {
    for (const double content : {100.0, 1000.0}) {
        CAPTURE(content);
        ScrollPhysics physics;
        physics.SetElastic(true);
        physics.SetGeometry(400.0, content);
        physics.BeginTouch(0.0), physics.ScrollTouch(-300.0, 0.1);
        const double pulled = physics.Position();
        CHECK(pulled < -60.0);
        physics.SetTop(60.0);
        CHECK(physics.Position() == doctest::Approx(pulled));   // what shows stays
        physics.EndTouch(false, 1.0);
        for (double now = 1.0; now < 5.0; now += 0.01) physics.Advance(now);
        CHECK(physics.Position() == -60.0);
        CHECK_FALSE(physics.Animating());
        physics.SetGeometry(400.0, content);
        CHECK(physics.Position() == -60.0);
        physics.ReleaseTop(0.3, ValueAnimation::EaseInOut(0.3));
        CHECK(physics.Position() == -60.0);
        physics.Advance(6.0), physics.Advance(6.15);
        CHECK(physics.Position() > -60.0);
        CHECK(physics.Position() < 0.0);
        physics.Advance(6.5);
        CHECK(physics.Position() == 0.0);
        CHECK_FALSE(physics.Animating());
    }
}
