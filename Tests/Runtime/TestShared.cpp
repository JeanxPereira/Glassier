// A value of the program's read by the views of several graphs, and the loop of a thread with several windows, headless.
#include <Glassier/Window/EventLoop.h>
#include <Glassier/Runtime/Shared.h>

#include <doctest/doctest.h>

#include <string>
#include <thread>
#include <vector>

using namespace Glassier;
using namespace Glassier::Runtime;

namespace {

Element Box(std::string kind) {
    return Leaf({std::move(kind), [](const ProposedSize&) { return Size{10, 10}; }, {}, nullptr});
}

struct Reads {
    Shared<int> value;
    int* runs;
    Element body() {
        ++*runs;
        return Box(std::to_string(*value));
    }
};

struct Sometimes {
    Shared<bool> which;
    Shared<int> value;
    int* runs;
    Element body() {
        ++*runs;
        return *which ? Box(std::to_string(*value)) : Box("none");
    }
};

std::string Shown(Graph& graph) {
    graph.Update();
    graph.Layout({100, 100});
    return graph.Draw().front().kind;
}

} // namespace

TEST_CASE("Shared: a write runs again the bodies that read it, in every graph, and wakes their hosts") {
    const Shared<int> value(1);
    int first = 0, second = 0, woken = 0;
    Graph a(Reads{value, &first}), b(Reads{value, &second});
    CHECK(Shown(a) == "1");
    CHECK(Shown(b) == "1");
    b.SetWake([&] { ++woken; });
    value.Set(2);
    CHECK(woken == 1);
    CHECK(a.NeedsUpdate());
    CHECK(b.NeedsUpdate());
    CHECK(Shown(a) == "2");
    CHECK(Shown(b) == "2");
    CHECK(first == 2);
    CHECK(second == 2);
    b.SetWake({});
}

TEST_CASE("Shared: a body that did not read it the last time does not run, and a graph that is gone is not told") {
    const Shared<bool> which(true);
    const Shared<int> value(1);
    int runs = 0;
    {
        Graph graph(Sometimes{which, value, &runs});
        CHECK(Shown(graph) == "1");
        which.Set(false);
        CHECK(Shown(graph) == "none");
        value.Set(2);
        CHECK_FALSE(graph.NeedsUpdate());
        CHECK(runs == 2);
        which.Set(true);
        CHECK(Shown(graph) == "2");
    }
    value.Set(3);
    CHECK(runs == 3);
}

TEST_CASE("Shared: writes of other threads are all there, and a Binding is the same value") {
    const Shared<int> value(0);
    std::vector<std::thread> threads;
    for (int i = 0; i < 4; ++i)
        threads.emplace_back([value] {
            for (int k = 0; k < 500; ++k) value.Update([](int& now) { ++now; });
        });
    for (std::thread& each : threads) each.join();
    CHECK(value.Get() == 2000);
    const Binding<int> binding = value;
    binding.Set(7);
    CHECK(*value == 7);
}

TEST_CASE("EventLoop: work of any thread runs in order on the loop's, what it posts after it, and End ends it") {
    Platform::EventLoop loop;
    std::string order;
    const std::thread::id here = std::this_thread::get_id();
    bool same = true;
    loop.Post([&] {
        order += 'a';
        loop.Post([&] { order += 'c'; });
    });
    loop.Post([&] { order += 'b'; });
    std::thread other;
    loop.Post([&] {
        other = std::thread([&] {
            loop.Post([&] { order += 'd', same = std::this_thread::get_id() == here; });
            loop.End();
        });
    });
    loop.Run();
    other.join();
    CHECK(order == "abcd");
    CHECK(same);
}

TEST_CASE("EventLoop: one that was ended does not run") {
    Platform::EventLoop loop;
    loop.End();
    loop.Run();
    CHECK(true);
}
