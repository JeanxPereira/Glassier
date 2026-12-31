#include "Window/TouchpadInput.h"

#include "Input.h"

#include <windows.h>
#include <directmanipulation.h>

#include <atomic>
#include <map>

// Direct Manipulation's interfaces are named by __uuidof (the SDK has no import library for their IIDs): the extension is taken for this file.
#pragma clang diagnostic ignored "-Wlanguage-extension-token"

namespace Glassier::Platform {

namespace {

// The content is a field much larger than the viewport with the viewport kept in its middle, so a pan never meets a boundary.
constexpr LONG kField = 20000;

//@own: seconds on the performance counter
double CounterSeconds() {
    LARGE_INTEGER frequency{}, counter{};
    QueryPerformanceFrequency(&frequency);
    QueryPerformanceCounter(&counter);
    return static_cast<double>(counter.QuadPart) / static_cast<double>(frequency.QuadPart);
}

class Impl;

// The update timers' owners: a TIMERPROC is told only its id.
//@own: the map of the thread's update timers
std::map<UINT_PTR, Impl*>& UpdateTimers() {
    static std::map<UINT_PTR, Impl*> timers;
    return timers;
}

// The viewport's event handler: a COM object that hands the three events to the input that made it, until the input lets go.
class Handler final : public IDirectManipulationViewportEventHandler {
public:
    explicit Handler(Impl* owner) : owner_(owner) {}
    void Detach() { owner_ = nullptr; }

    //@own: COM identity: the handler answers for IUnknown and its own interface
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID id, void** object) override {
        if (id == __uuidof(IUnknown) || id == __uuidof(IDirectManipulationViewportEventHandler)) {
            *object = static_cast<IDirectManipulationViewportEventHandler*>(this);
            AddRef();
            return S_OK;
        }
        *object = nullptr;
        return E_NOINTERFACE;
    }
    //@own: COM reference count up
    ULONG STDMETHODCALLTYPE AddRef() override { return ++references_; }
    //@own: COM reference count down, the object freed at 0
    ULONG STDMETHODCALLTYPE Release() override {
        const ULONG left = --references_;
        if (left == 0) delete this;
        return left;
    }
    HRESULT STDMETHODCALLTYPE OnViewportStatusChanged(IDirectManipulationViewport* viewport, DIRECTMANIPULATION_STATUS current,
                                                      DIRECTMANIPULATION_STATUS previous) override;
    HRESULT STDMETHODCALLTYPE OnViewportUpdated(IDirectManipulationViewport*) override { return S_OK; }
    HRESULT STDMETHODCALLTYPE OnContentUpdated(IDirectManipulationViewport* viewport, IDirectManipulationContent* content) override;

private:
    std::atomic<ULONG> references_{1};
    Impl* owner_;
};

class Impl final : public TouchpadInput {
public:
    //@own: the viewport on `window`: a translation both ways with no inertia, over a field far larger than the window, enabled
    bool Open(HWND window, std::function<void(const TouchpadPan&)> sink) {
        window_ = window;
        sink_ = std::move(sink);
        const HRESULT apartment = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
        if (FAILED(apartment) && apartment != RPC_E_CHANGED_MODE) return false;
        if (FAILED(CoCreateInstance(__uuidof(DirectManipulationManager), nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&manager_)))) return false;
        if (FAILED(manager_->Activate(window))) return false;
        if (FAILED(manager_->GetUpdateManager(IID_PPV_ARGS(&updates_)))) return false;
        if (FAILED(manager_->CreateViewport(nullptr, window, IID_PPV_ARGS(&viewport_)))) return false;
        if (FAILED(viewport_->ActivateConfiguration(DIRECTMANIPULATION_CONFIGURATION_INTERACTION | DIRECTMANIPULATION_CONFIGURATION_TRANSLATION_X | DIRECTMANIPULATION_CONFIGURATION_TRANSLATION_Y))) return false;
        if (FAILED(viewport_->SetViewportOptions(DIRECTMANIPULATION_VIEWPORT_OPTIONS_DEFAULT))) return false;
        if (FAILED(viewport_->GetPrimaryContent(IID_PPV_ARGS(&content_)))) return false;
        const RECT field{0, 0, kField, kField};
        if (FAILED(content_->SetContentRect(&field))) return false;
        handler_ = new Handler(this);
        if (FAILED(viewport_->AddEventHandler(window, handler_, &cookie_))) return false;
        SetSize(400, 300);
        return SUCCEEDED(viewport_->Enable());
    }

    //@own: the viewport and its handler let go in the order Direct Manipulation asks for
    ~Impl() override {
        StopUpdates();
        if (handler_ != nullptr) handler_->Detach();
        if (viewport_ != nullptr) {
            viewport_->Abandon();
            if (cookie_ != 0) viewport_->RemoveEventHandler(cookie_);
        }
        if (handler_ != nullptr) handler_->Release();
        if (content_ != nullptr) content_->Release();
        if (updates_ != nullptr) updates_->Release();
        if (viewport_ != nullptr) viewport_->Release();
        if (manager_ != nullptr) {
            manager_->Deactivate(window_);
            manager_->Release();
        }
    }

    //@own: a touchpad contact is given to the viewport (a touch or a pen is not)
    void OnPointerDown(unsigned long long wParam) override {
        const UINT32 id = GET_POINTERID_WPARAM(wParam);
        POINTER_INPUT_TYPE type{};
        if (GetPointerType(id, &type) && type == PT_TOUCHPAD && viewport_ != nullptr) viewport_->SetContact(id);
    }

    //@own: the viewport takes the window's size and keeps to the middle of the field
    void SetSize(int width, int height) override {
        if (viewport_ == nullptr) return;
        const RECT rect{0, 0, width, height};
        viewport_->SetViewportRect(&rect);
        Recenter();
    }

    //@own: the touchpad's wheel messages are a gesture's own while it runs and for 0.3 s after it
    bool ConsumesWheel() const override {
        return running_ || CounterSeconds() - endedAt_ < 0.3;
    }

    //@own: the status changed: the pan begins when the viewport runs and ends when it stops
    void StatusChanged(DIRECTMANIPULATION_STATUS current, DIRECTMANIPULATION_STATUS previous) {
        if (current == DIRECTMANIPULATION_RUNNING || current == DIRECTMANIPULATION_INERTIA) StartUpdates();
        else StopUpdates();
        if (current == DIRECTMANIPULATION_RUNNING && previous != DIRECTMANIPULATION_RUNNING) {
            running_ = true;
            last_ = Translation();
            Emit(PanPhase::Began, {});
        } else if (previous == DIRECTMANIPULATION_RUNNING && current != DIRECTMANIPULATION_RUNNING) {
            running_ = false;
            endedAt_ = CounterSeconds();
            Emit(PanPhase::Ended, {});
        }
        if (current == DIRECTMANIPULATION_READY) Recenter();
    }

    //@own: the content moved: the pan's step is the change of its translation
    void ContentUpdated(IDirectManipulationContent* content) {
        if (!running_ || recentering_) return;
        float matrix[6]{};
        if (FAILED(content->GetContentTransform(matrix, 6))) return;
        const Point to{matrix[4], matrix[5]}, step{to.x - last_.x, to.y - last_.y};
        last_ = to;
        if (step.x != 0.0 || step.y != 0.0) Emit(PanPhase::Changed, step);
    }

    //@own: one update of the viewport: a viewport made without a frame info provider moves only when it is told to update
    void Update() {
        if (updates_ != nullptr) updates_->Update(nullptr);
    }

private:
    // While the viewport runs it is updated every 8 ms on the window's thread, from a TIMERPROC (the host's window procedure is
    // not involved): a viewport left without updates stays RUNNING and its contact held. 8 ms is Glassier's own.
    //@own: the update timer started, once
    void StartUpdates() {
        if (timer_ != 0) return;
        timer_ = SetTimer(nullptr, 0, 8, [](HWND, UINT, UINT_PTR id, DWORD) {
            auto it = UpdateTimers().find(id);
            if (it != UpdateTimers().end()) it->second->Update();
        });
        if (timer_ != 0) UpdateTimers()[timer_] = this;
    }

    //@own: the update timer stopped
    void StopUpdates() {
        if (timer_ == 0) return;
        KillTimer(nullptr, timer_);
        UpdateTimers().erase(timer_);
        timer_ = 0;
    }

    //@own: the content's translation now
    Point Translation() const {
        float matrix[6]{};
        if (content_ == nullptr || FAILED(content_->GetContentTransform(matrix, 6))) return {};
        return {matrix[4], matrix[5]};
    }

    //@own: the viewport put back in the middle of the field at once, the updates it raises not taken as a pan
    void Recenter() {
        if (viewport_ == nullptr || running_) return;
        RECT rect{};
        viewport_->GetViewportRect(&rect);
        recentering_ = true;
        const float left = static_cast<float>((kField - (rect.right - rect.left)) / 2);
        const float top = static_cast<float>((kField - (rect.bottom - rect.top)) / 2);
        viewport_->ZoomToRect(left, top, left + static_cast<float>(rect.right - rect.left), top + static_cast<float>(rect.bottom - rect.top), FALSE);
        recentering_ = false;
    }

    //@own: one event to the sink
    void Emit(PanPhase phase, Point by) {
        if (sink_) sink_({phase, by.y, by.x, CounterSeconds()});
    }

    HWND window_ = nullptr;
    std::function<void(const TouchpadPan&)> sink_;
    IDirectManipulationManager* manager_ = nullptr;
    IDirectManipulationViewport* viewport_ = nullptr;
    IDirectManipulationContent* content_ = nullptr;
    IDirectManipulationUpdateManager* updates_ = nullptr;
    UINT_PTR timer_ = 0;
    Handler* handler_ = nullptr;
    DWORD cookie_ = 0;
    bool running_ = false;
    bool recentering_ = false;
    Point last_{};
    double endedAt_ = -1.0e9;
};

//@own: the viewport's status event, to the input
HRESULT Handler::OnViewportStatusChanged(IDirectManipulationViewport*, DIRECTMANIPULATION_STATUS current, DIRECTMANIPULATION_STATUS previous) {
    if (owner_ != nullptr) owner_->StatusChanged(current, previous);
    return S_OK;
}

//@own: the viewport's content event, to the input
HRESULT Handler::OnContentUpdated(IDirectManipulationViewport*, IDirectManipulationContent* content) {
    if (owner_ != nullptr) owner_->ContentUpdated(content);
    return S_OK;
}

} // namespace

//@own: a pan as a scroll event: the phase, the cursor in body points, the content's move in points
bool ScrollEventOfPan(const TouchpadPan& pan, void* window, double scale, ScrollEvent* event) {
    POINT cursor{};
    if (!GetCursorPos(&cursor) || !ScreenToClient(static_cast<HWND>(window), &cursor)) return false;
    event->position = {cursor.x / scale, cursor.y / scale};
    event->phase = pan.phase == PanPhase::Began     ? ScrollPhase::Began
                   : pan.phase == PanPhase::Changed ? ScrollPhase::Changed
                   : pan.phase == PanPhase::Ended   ? ScrollPhase::Ended
                                                    : ScrollPhase::Cancelled;
    event->points = pan.dy / scale, event->pointsX = pan.dx / scale;
    event->modifiers = Modifiers();
    return true;
}

//@own: a touchpad input on a window, Direct Manipulation's viewport; nothing when it cannot be made
std::unique_ptr<TouchpadInput> TouchpadInput::Create(void* window, std::function<void(const TouchpadPan&)> sink) {
    auto input = std::make_unique<Impl>();
    if (!input->Open(static_cast<HWND>(window), std::move(sink))) return nullptr;
    return input;
}

} // namespace Glassier::Platform
