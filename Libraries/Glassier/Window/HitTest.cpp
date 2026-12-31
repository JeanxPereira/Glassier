#include <Glassier/Window/HitTest.h>

#include <algorithm>

namespace Glassier::Window {

namespace {

//@own: rectangle from edges, zero rectangle when an extent is not positive
Rect FromEdges(double minX, double minY, double maxX, double maxY) {
    if (maxX - minX <= 0.0 || maxY - minY <= 0.0) {
        return {};
    }
    return {minX, minY, maxX - minX, maxY - minY};
}

//@own: half-open containment, the zero rectangle contains nothing
bool Contains(const Rect& rect, Point p) {
    return p.x >= rect.x && p.x < rect.x + rect.width && p.y >= rect.y &&
           p.y < rect.y + rect.height;
}

//@own: O16, group frame as the union of the three traffic-light frames
Rect TrafficLightGroupFrame(const TitlebarToolbar& toolbar) {
    const std::array<Rect, 3> frames = TrafficLightFrames(toolbar);
    const Rect &left = toolbar.mirroredIn > 0.0 ? frames[2] : frames[0], &right = toolbar.mirroredIn > 0.0 ? frames[0] : frames[2];
    return FromEdges(left.x, left.y, right.x + right.width, right.y + right.height);
}

//@own: containment in a rectangle with circular corners of `radius`, the shape CGPathCreateWithRoundedRect builds
bool RoundRectContains(const Rect& rect, double radius, Point p) {
    if (!Contains(rect, p)) return false;
    const double cx = std::clamp(p.x, rect.x + radius, rect.x + rect.width - radius);
    const double cy = std::clamp(p.y, rect.y + radius, rect.y + rect.height - radius);
    const double dx = p.x - cx, dy = p.y - cy;
    return dx * dx + dy * dy <= radius * radius;
}

//@re D AppKit -[NSWindow _mouseLocationIsInsideRoundRectBorder:]
bool InsideRoundRectBorder(Size body, Point p) {
    // -[NSWindow _updateRoundRectEventPaths]: the inner path is the interior resize rect (the body inset by
    // the border size plus 1.0) with the corner radius plus the inner offset; the outer path is the body
    // outset by the exterior edge thicknesses with the corner radius minus the outer offset, at least 0.
    const double inset = InteriorResizeBorder + 1.0;
    const Rect inner{inset, inset, body.width - 2.0 * inset, body.height - 2.0 * inset};
    const Rect outer{-ResizeEdgeOutside, -ResizeEdgeOutside, body.width + 2.0 * ResizeEdgeOutside, body.height + 2.0 * ResizeEdgeOutside};
    const double innerRadius = CornerRadius + InnerResizeRadiusOffset;
    const double outerRadius = std::max(CornerRadius - OuterResizeRadiusOffset, 0.0);
    return RoundRectContains(outer, outerRadius, p) && !RoundRectContains(inner, innerRadius, p);
}

constexpr std::array<Zone, 8> RectZones = {Zone::Right,   Zone::TopRight,    Zone::Top,
                                           Zone::TopLeft, Zone::Left,        Zone::BottomLeft,
                                           Zone::Bottom,  Zone::BottomRight};

} // namespace

//@re D AppKit +[NSWindow _getResizeEdgeAndCornerThicknesses:forStyleMask:forTouch:]
std::array<Rect, 8> ResizeRects(Size body) {
    // AppKit\WindowBehavior.md "Resize zones": an edge extends exterior + interior across its
    // side and runs between the inner extents of the corner rectangles at its ends; a corner is
    // a square of exterior + corner thickness. Thicknesses come from Metrics.h.
    const double w = body.width;
    const double h = body.height;
    const double edgeIn = ResizeEdgeInside;
    const double edgeOut = ResizeEdgeOutside;
    const double cornerIn = ResizeCornerInside;
    const double cornerOut = ResizeCornerOutside;
    return {
        FromEdges(w - edgeIn, cornerIn, w + edgeOut, h - cornerIn),
        FromEdges(w - cornerIn, -cornerOut, w + cornerOut, cornerIn),
        FromEdges(cornerIn, -edgeOut, w - cornerIn, edgeIn),
        FromEdges(-cornerOut, -cornerOut, cornerIn, cornerIn),
        FromEdges(-edgeOut, cornerIn, edgeIn, h - cornerIn),
        FromEdges(-cornerOut, h - cornerIn, cornerIn, h + cornerOut),
        FromEdges(cornerIn, h - edgeIn, w - cornerIn, h + edgeOut),
        FromEdges(w - cornerIn, h - cornerIn, w + cornerOut, h + cornerOut),
    };
}

//@own: composes the notes' direction resolution with the caption and client rules (O11, O16)
Zone HitTest(Size body, Point p, bool resizable, const TitlebarToolbar& toolbar, bool control) {
    if (Contains(TrafficLightGroupFrame(toolbar), p)) {
        return Zone::Client;
    }
    if (resizable && InsideRoundRectBorder(body, p)) {
        const std::array<Rect, 8> rects = ResizeRects(body);
        for (std::size_t i = 0; i < rects.size(); ++i) {
            if (Contains(rects[i], p)) {
                return RectZones[i];
            }
        }
    }
    if (!Contains({0.0, 0.0, body.width, body.height}, p)) {
        return Zone::Transparent;
    }
    if (!control && Contains(TitleBarRect(body, toolbar), p)) {
        return Zone::Caption;
    }
    return Zone::Client;
}

} // namespace Glassier::Window
