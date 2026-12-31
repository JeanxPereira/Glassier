#pragma once

#include <Glassier/Render/DrawRecords.h>

#include <algorithm>
#include <optional>
#include <utility>

namespace Glassier::Platform {

// What changed of a picture that is looked at in part: a change in the part is answered once, cut to it, and one past it is owed until the
// part reaches it. Boxes, so an answer may hold more than what changed, never less.
class WatchedChanges {
public:
    // All of the picture without a part.
    void Watch(std::optional<Render::Bounds> part) {
        const bool wider = part_ && !(part && Holds(*part_, *part));
        part_ = part;
        if (first_ || (!wider && Empty(fresh_))) return;
        Add(Join(std::exchange(owed_, {}), std::exchange(fresh_, {})));
    }
    // One change at a time: the box of two far apart meets a part that neither does.
    void Add(const Render::Bounds& changed) {
        // Until the first answer nobody has the picture, watched or not.
        if (first_ || !part_) return void(fresh_ = Join(fresh_, changed));
        fresh_ = Join(fresh_, Meet(changed, *part_));
        if (!Holds(*part_, changed)) owed_ = Join(owed_, changed);
    }
    std::optional<Render::Bounds> Take() {
        if (Empty(fresh_)) return std::nullopt;
        first_ = false;
        return std::exchange(fresh_, {});
    }
    // What changed anywhere, past the part too, for one that wants the whole picture now: nothing is owed after. Nothing before the first answer.
    std::optional<Render::Bounds> TakeAll() {
        const Render::Bounds all = first_ ? Render::Bounds{} : Join(fresh_, owed_);
        if (Empty(all)) return std::nullopt;
        fresh_ = owed_ = {};
        return all;
    }

    static bool Empty(const Render::Bounds& b) { return b.w <= 0 || b.h <= 0; }
    static bool Holds(const Render::Bounds& outer, const Render::Bounds& inner) {
        return Empty(inner) || (inner.x >= outer.x && inner.y >= outer.y && inner.x + inner.w <= outer.x + outer.w && inner.y + inner.h <= outer.y + outer.h);
    }
    static Render::Bounds Join(const Render::Bounds& a, const Render::Bounds& b) {
        if (Empty(a)) return b;
        if (Empty(b)) return a;
        const int x = std::min(a.x, b.x), y = std::min(a.y, b.y);
        return {x, y, std::max(a.x + a.w, b.x + b.w) - x, std::max(a.y + a.h, b.y + b.h) - y};
    }
    static Render::Bounds Meet(const Render::Bounds& a, const Render::Bounds& b) {
        const int x = std::max(a.x, b.x), y = std::max(a.y, b.y), right = std::min(a.x + a.w, b.x + b.w), bottom = std::min(a.y + a.h, b.y + b.h);
        return right > x && bottom > y ? Render::Bounds{x, y, right - x, bottom - y} : Render::Bounds{};
    }

private:
    Render::Bounds fresh_{}, owed_{};
    std::optional<Render::Bounds> part_;
    bool first_ = true;
};

} // namespace Glassier::Platform
