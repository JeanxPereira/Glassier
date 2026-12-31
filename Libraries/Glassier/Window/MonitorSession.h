#pragma once

#include <Glassier/Render/DrawRecords.h>

#include <functional>
#include <memory>
#include <string>
#include <vector>

struct ID3D11Device5;
struct ID3D11Texture2D;

namespace Glassier::Platform {

// The pictures of a monitor without some of the windows on it, which other captures go on seeing: Windows.Graphics.Capture with its list of
// windows left out, which came after the duplication and is not in every Windows (Supported). All calls from one thread.
class MonitorSession {
public:
    static bool Supported();
    // `monitor` is an HMONITOR, `without` HWNDs, `device` the one the pictures are made on. `arrived` is called on a thread of the system's.
    static std::unique_ptr<MonitorSession> Create(ID3D11Device5* device, void* monitor, const std::vector<void*>& without, std::function<void()> arrived, std::string* error);
    ~MonitorSession();
    MonitorSession(const MonitorSession&) = delete;
    MonitorSession& operator=(const MonitorSession&) = delete;

    // Other windows from the next picture on.
    bool LeaveOut(const std::vector<void*>& windows, std::string* error);
    // Every picture there is, in order, in linear halves: `take` gets each with what changed since the one before it, in the monitor's pixels.
    // Only that part of a picture is drawn; the first is whole. False when `take` or the system fails.
    bool Take(const std::function<bool(ID3D11Texture2D* picture, const std::vector<Render::Bounds>& changed)>& take, std::string* error);

private:
    MonitorSession();
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace Glassier::Platform
