// States written on other threads than their Graph's: when the write is made, in what order, in what transaction, and who is woken.
#include <Glassier/Runtime/View.h>

#include <doctest/doctest.h>

#include <atomic>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <thread>
#include <vector>

using namespace Glassier;
using namespace Glassier::Runtime;

namespace {

struct Kept {
    std::optional<State<int>> count;
    std::optional<State<std::string>> name;
    int shown = -1, runs = 0;
};

struct Counted {
    std::shared_ptr<Kept> kept;
    State<int> count = 0;
    State<std::string> name = std::string("none");
    Element body() {
        if (!kept->count) kept->count.emplace(count), kept->name.emplace(name);
        kept->shown = *count, ++kept->runs;
        return Leaf({"box", [w = 10.0 + *count](const ProposedSize&) { return Size{w, 10.0}; }, {}, nullptr});
    }
};

void Elsewhere(std::function<void()> work) { std::thread(std::move(work)).join(); }

} // namespace

TEST_CASE("A state written on another thread waits for the Graph's update, and its host is woken") {
    const auto kept = std::make_shared<Kept>();
    Graph graph{Element(Counted{kept})};
    graph.Update();
    std::atomic<int> woken = 0;
    graph.SetWake([&] { ++woken; });
    CHECK_FALSE(graph.NeedsUpdate());
    Elsewhere([count = *kept->count] { count = 5; });
    CHECK(woken == 1);
    CHECK(kept->count->Get() == 0);
    CHECK(graph.NeedsUpdate());
    graph.Update();
    CHECK(kept->shown == 5);
    CHECK(kept->runs == 2);
    CHECK_FALSE(graph.NeedsUpdate());
    // The Graph's own thread writes at once and wakes no one.
    *kept->count = 6;
    CHECK(kept->count->Get() == 6);
    CHECK(woken == 1);
}

TEST_CASE("A host that comes after a write from another thread is woken for it") {
    const auto kept = std::make_shared<Kept>();
    Graph graph{Element(Counted{kept})};
    graph.Update();
    Elsewhere([count = *kept->count] { count = 5; });
    int woken = 0;
    graph.SetWake([&] { ++woken; });
    CHECK(woken == 1);
    graph.SetWake({});
    Elsewhere([count = *kept->count] { count = 6; });
    CHECK(woken == 1);
}

TEST_CASE("Sums from many threads are all made, and writes are made in the order they came") {
    const auto kept = std::make_shared<Kept>();
    Graph graph{Element(Counted{kept})};
    graph.Update();
    std::vector<std::thread> threads;
    for (int i = 0; i < 8; ++i)
        threads.emplace_back([count = *kept->count] {
            for (int n = 0; n < 500; ++n) count += 1;
        });
    while (kept->shown < 2000) graph.Update();   // while they write
    for (std::thread& thread : threads) thread.join();
    graph.Update();
    CHECK(kept->shown == 4000);
    Elsewhere([count = *kept->count] { count += 1, count = 7, count.Update([](int& n) { n *= 2; }); });
    // A sum of the Graph's thread comes after what waits; a whole value of its replaces it.
    *kept->count += 1;
    graph.Update();
    CHECK(kept->shown == 15);
    Elsewhere([count = *kept->count] { count = 7; });
    *kept->count = 3;
    graph.Update();
    CHECK(kept->shown == 3);
}

TEST_CASE("A write from another thread keeps the animation it was made with") {
    const auto kept = std::make_shared<Kept>();
    Graph graph{Element(Counted{kept})};
    graph.Update();
    graph.Layout({200.0, 100.0});
    Elsewhere([count = *kept->count] { WithAnimation(Animation::Default(), [&] { count = 50; }); });
    graph.Update();
    graph.Layout({200.0, 100.0});
    CHECK(graph.Animating());
    CHECK(graph.Draw().at(0).frame.width == 10.0);
}

TEST_CASE("A state outlives its Graph on another thread, and what it writes goes nowhere") {
    const auto kept = std::make_shared<Kept>();
    auto graph = std::make_unique<Graph>(Element(Counted{kept}));
    graph->Update();
    int woken = 0;
    graph->SetWake([&] { ++woken; });
    std::atomic<bool> gone = false;
    std::thread late([&gone, name = *kept->name] {
        while (!gone) std::this_thread::yield();
        name = std::string("late");
    });
    graph.reset();
    gone = true;
    late.join();
    CHECK(woken == 0);
    CHECK(kept->name->Get() == "none");
}
