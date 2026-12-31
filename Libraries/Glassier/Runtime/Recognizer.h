#pragma once

#include <Glassier/Runtime/Gesture.h>
#include <Glassier/Runtime/Input.h>

#include <memory>
#include <optional>

namespace Glassier::Runtime {

// A gesture of the press that goes on.
struct InputRouter::Recognizer {
    // Waiting: it has its taps, and another gesture of more taps may still come.
    enum class Phase { Possible, Active, Waiting, Over };
    std::uint64_t node = 0;
    Rect frame{};   // its view's, in the body
    std::shared_ptr<const Responder> responder;
    Phase phase = Phase::Possible;
    bool down = false;
    int taps = 0;
    std::optional<double> deadline;   // a long press is recognized then, a tap that waits for its next fails
    Point from{}, start{};            // the press, in the body and in the view
    std::optional<DrawTransform> back;   // from the body to the frame's coordinates, where the view is scaled or turned
    Point In(Point body) const {
        const Point p = back ? (*back)(body) : body;
        return {p.x - frame.x, p.y - frame.y};
    }
    VelocitySampler velocity;
};

} // namespace Glassier::Runtime
