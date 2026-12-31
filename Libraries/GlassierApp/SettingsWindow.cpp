#include <GlassierApp/App.h>
#include <GlassierApp/SettingsSurface.h>
#include <GlassierApp/SettingsWindow.h>
#include <GlassierApp/Window.h>

#include <Glassier/Platform/ImageIo.h>

#include <cstdio>
#include <string>

namespace Glassier::App {

void SettingsWindow::Open(bool activates, std::string pane) {
    if (open_.exchange(true)) return;
    if (thread_.joinable()) thread_.join();
    thread_ = std::thread([this, activates, pane = std::move(pane)] {
        WindowOptions options;
        options.body = SettingsWindowBody();
        options.toolbar = SettingsWindowToolbar();
        options.pictureContent = false;
        options.activates = activates;
        options.follows = stage_;
        auto surface = std::make_shared<SettingsSurface>(resources_, stage_, pane, panes_, true, button_);
        options.hosted = [this, surface](Platform::WindowHost* host) {
            surface->SetHost(host);
            std::lock_guard<std::mutex> lock(mutex_);
            host_ = host, surface_ = host != nullptr ? surface.get() : nullptr;
        };
        std::string error;
        WindowContent content = surface->Content();
        if (!capture_.empty()) {
            options.drawsCovered = true;
            content.layers = [layers = std::move(content.layers), png = capture_, frames = 0](Platform::WindowRenderer& renderer, Render::Layer& parent, Size body, double scale,
                                                                                         Appearance appearance, std::string* why) mutable {
                if (++frames == 100) {
                    Image drawn;
                    std::string failure;
                    if (!renderer.ReadBack(drawn, &failure) || !SavePng(drawn, png.wstring())) std::fprintf(stderr, "Settings: the capture was not written: %s\n", failure.c_str());
                }
                return layers(renderer, parent, body, scale, appearance, why);
            };
            content.moving = [] { return true; };
        }
        if (RunWindow(resources_, options, std::move(content), &error) != 0) ReportFailure("Settings", error);
        open_ = false;
    });
}

void SettingsWindow::Refresh() {
    std::lock_guard<std::mutex> lock(mutex_);
    if (host_ == nullptr) return;
    surface_->Refresh();
    host_->RequestFrame();
}

void SettingsWindow::Close() {
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (host_ != nullptr) host_->Close();
    }
    if (thread_.joinable()) thread_.join();
}

} // namespace Glassier::App
