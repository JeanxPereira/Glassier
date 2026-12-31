#pragma once

#include "DragData.h"

#include <Glassier/Window/WindowHost.h>

#include <windows.h>
#include <ole2.h>

#include <functional>
#include <utility>

namespace Glassier::Platform {

// The window's OLE drop target: what a drag carries, handed to the callback with the pointer on the screen; it answers the DROPEFFECT.
class DropTarget final : public IDropTarget {
public:
    using Handler = std::function<DWORD(DropPhase, POINTL, const Runtime::Transfer&, Runtime::KeyModifiers)>;
    explicit DropTarget(Handler handler) : handler_(std::move(handler)) {}
    //@own: IUnknown
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID id, void** out) override {
        if (out == nullptr) return E_POINTER;
        if (id == IID_IUnknown || id == IID_IDropTarget) {
            *out = static_cast<IDropTarget*>(this);
            AddRef();
            return S_OK;
        }
        *out = nullptr;
        return E_NOINTERFACE;
    }
    //@own: IUnknown
    ULONG STDMETHODCALLTYPE AddRef() override { return ++references_; }
    //@own: IUnknown
    ULONG STDMETHODCALLTYPE Release() override {
        const ULONG left = --references_;
        if (left == 0) delete this;
        return left;
    }
    //@own: a drag comes in: what it carries read once
    HRESULT STDMETHODCALLTYPE DragEnter(IDataObject* data, DWORD keys, POINTL at, DWORD* effect) override {
        carried_ = TransferOf(data);
        return Told(DropPhase::Enter, keys, at, effect);
    }
    //@own: the drag moves
    HRESULT STDMETHODCALLTYPE DragOver(DWORD keys, POINTL at, DWORD* effect) override { return Told(DropPhase::Over, keys, at, effect); }
    //@own: the drag goes away
    HRESULT STDMETHODCALLTYPE DragLeave() override {
        if (!carried_.Empty()) handler_(DropPhase::Leave, POINTL{}, carried_, {});
        carried_ = {};
        return S_OK;
    }
    //@own: the drop
    HRESULT STDMETHODCALLTYPE Drop(IDataObject* data, DWORD keys, POINTL at, DWORD* effect) override {
        if (carried_.Empty()) carried_ = TransferOf(data);
        Told(DropPhase::Drop, keys, at, effect);
        carried_ = {};
        return S_OK;
    }

private:
    //@own: the handler's answer, as far as the drag's source allows it
    HRESULT Told(DropPhase phase, DWORD keys, POINTL at, DWORD* effect) {
        const DWORD wanted = carried_.Empty() ? DROPEFFECT_NONE : handler_(phase, at, carried_, Held(keys));
        *effect = (wanted & *effect) != 0 || wanted != DROPEFFECT_COPY ? wanted : *effect & DROPEFFECT_LINK;
        return S_OK;
    }
    //@own: the modifiers a drag is told with
    static Runtime::KeyModifiers Held(DWORD keys) { return {(keys & MK_SHIFT) != 0, (keys & MK_CONTROL) != 0, (keys & MK_ALT) != 0}; }
    Handler handler_;
    Runtime::Transfer carried_;
    ULONG references_ = 1;
};

} // namespace Glassier::Platform
