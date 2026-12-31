#pragma once

#include "Platform/Windows/WideText.h"

#include <Glassier/Runtime/Transfer.h>

#include <windows.h>
#include <ole2.h>
#include <shellapi.h>
#include <shlobj.h>

#include <atomic>
#include <cstring>
#include <functional>
#include <mutex>
#include <optional>
#include <string>
#include <utility>
#include <vector>

// A drag's data as OLE has it, both ways: files as CF_HDROP, a text as CF_UNICODETEXT, and a format of Glassier's own that tells this process the
// drag is its own, whose program's value it then takes from here.
namespace Glassier::Platform {

//@own: wide text to UTF-8
inline std::string NarrowOf(const std::wstring& wide) {
    const int size = WideCharToMultiByte(CP_UTF8, 0, wide.data(), static_cast<int>(wide.size()), nullptr, 0, nullptr, nullptr);
    std::string text(static_cast<std::size_t>(size), '\0');
    WideCharToMultiByte(CP_UTF8, 0, wide.data(), static_cast<int>(wide.size()), text.data(), size, nullptr, nullptr);
    return text;
}

//@own: a format of memory
inline FORMATETC MemoryFormat(UINT format) { return {static_cast<CLIPFORMAT>(format), nullptr, DVASPECT_CONTENT, -1, TYMED_HGLOBAL}; }

// The drag of this process, while it goes on: one at a time, as there is one pointer.
struct OwnDrag {
    // What the format holds: whose drag it is.
    struct Mark {
        DWORD process = 0;
        ULONG number = 0;
    };
    //@own: the format's name
    static UINT Format() {
        static const UINT format = RegisterClipboardFormatW(L"Glassier Transfer");
        return format;
    }
    static inline std::mutex mutex;
    static inline ULONG number = 0;
    static inline std::optional<Runtime::Transfer> transfer;
};

// What a drag out of a window carries.
class DragData final : public IDataObject {
public:
    //@own: the drag of this process from now on
    explicit DragData(const Runtime::Transfer& transfer) : transfer_(transfer) {
        const std::lock_guard<std::mutex> lock(OwnDrag::mutex);
        number_ = ++OwnDrag::number, OwnDrag::transfer = transfer;
        formats_.push_back(MemoryFormat(OwnDrag::Format()));
        if (!transfer_.files.empty()) formats_.push_back(MemoryFormat(CF_HDROP));
        if (transfer_.text) formats_.push_back(MemoryFormat(CF_UNICODETEXT));
    }
    //@own: no drag of this process any more
    ~DragData() {
        const std::lock_guard<std::mutex> lock(OwnDrag::mutex);
        if (OwnDrag::number == number_) OwnDrag::transfer.reset();
    }
    //@own: IUnknown
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID id, void** out) override {
        if (out == nullptr) return E_POINTER;
        *out = id == IID_IUnknown || id == IID_IDataObject ? static_cast<IDataObject*>(this) : nullptr;
        if (*out == nullptr) return E_NOINTERFACE;
        AddRef();
        return S_OK;
    }
    //@own: IUnknown
    ULONG STDMETHODCALLTYPE AddRef() override { return ++references_; }
    //@own: IUnknown
    ULONG STDMETHODCALLTYPE Release() override {
        const ULONG left = --references_;
        if (left == 0) delete this;
        return left;
    }
    //@own: the memory of a format it has
    HRESULT STDMETHODCALLTYPE GetData(FORMATETC* format, STGMEDIUM* medium) override {
        if (format == nullptr || medium == nullptr) return E_INVALIDARG;
        if (const HRESULT has = QueryGetData(format); has != S_OK) return has;
        *medium = {};
        medium->tymed = TYMED_HGLOBAL;
        if (format->cfFormat == CF_UNICODETEXT) {
            const std::wstring text = WideOf(*transfer_.text);
            medium->hGlobal = Memory(text.c_str(), (text.size() + 1) * sizeof(wchar_t));
        } else if (format->cfFormat == CF_HDROP) {
            std::wstring names;
            for (const std::string& file : transfer_.files) names += WideOf(file), names += L'\0';
            names += L'\0';
            DROPFILES head{};
            head.pFiles = sizeof head, head.fWide = TRUE;
            std::string bytes(sizeof head + names.size() * sizeof(wchar_t), '\0');
            std::memcpy(bytes.data(), &head, sizeof head);
            std::memcpy(bytes.data() + sizeof head, names.data(), names.size() * sizeof(wchar_t));
            medium->hGlobal = Memory(bytes.data(), bytes.size());
        } else {
            const OwnDrag::Mark mark{GetCurrentProcessId(), number_};
            medium->hGlobal = Memory(&mark, sizeof mark);
        }
        return medium->hGlobal != nullptr ? S_OK : E_OUTOFMEMORY;
    }
    //@own: into memory of the caller's: not offered
    HRESULT STDMETHODCALLTYPE GetDataHere(FORMATETC*, STGMEDIUM*) override { return DATA_E_FORMATETC; }
    //@own: whether it has a format
    HRESULT STDMETHODCALLTYPE QueryGetData(FORMATETC* format) override {
        if (format == nullptr) return E_INVALIDARG;
        for (const FORMATETC& one : formats_)
            if (one.cfFormat == format->cfFormat && (format->tymed & TYMED_HGLOBAL) != 0 && format->dwAspect == DVASPECT_CONTENT) return S_OK;
        return DV_E_FORMATETC;
    }
    //@own: each format is its own
    HRESULT STDMETHODCALLTYPE GetCanonicalFormatEtc(FORMATETC*, FORMATETC* out) override {
        if (out == nullptr) return E_INVALIDARG;
        out->ptd = nullptr;
        return DATA_S_SAMEFORMATETC;
    }
    //@own: nothing is put into it
    HRESULT STDMETHODCALLTYPE SetData(FORMATETC*, STGMEDIUM*, BOOL) override { return E_NOTIMPL; }
    //@own: its formats
    HRESULT STDMETHODCALLTYPE EnumFormatEtc(DWORD direction, IEnumFORMATETC** out) override {
        return direction == DATADIR_GET ? SHCreateStdEnumFmtEtc(static_cast<UINT>(formats_.size()), formats_.data(), out) : E_NOTIMPL;
    }
    //@own: it does not change
    HRESULT STDMETHODCALLTYPE DAdvise(FORMATETC*, DWORD, IAdviseSink*, DWORD*) override { return OLE_E_ADVISENOTSUPPORTED; }
    //@own: it does not change
    HRESULT STDMETHODCALLTYPE DUnadvise(DWORD) override { return OLE_E_ADVISENOTSUPPORTED; }
    //@own: it does not change
    HRESULT STDMETHODCALLTYPE EnumDAdvise(IEnumSTATDATA**) override { return OLE_E_ADVISENOTSUPPORTED; }

private:
    //@own: bytes in the system's memory; null without room
    static HGLOBAL Memory(const void* bytes, std::size_t size) {
        HGLOBAL memory = GlobalAlloc(GMEM_MOVEABLE, size);
        if (void* const at = memory != nullptr ? GlobalLock(memory) : nullptr) std::memcpy(at, bytes, size), GlobalUnlock(memory);
        return memory;
    }
    Runtime::Transfer transfer_;
    std::vector<FORMATETC> formats_;
    ULONG number_ = 0;
    std::atomic<ULONG> references_ = 1;
};

//@own: what a drag over a window carries, with the program's own value when the drag is this process's
inline Runtime::Transfer TransferOf(IDataObject* data) {
    Runtime::Transfer out;
    if (data == nullptr) return out;
    const auto read = [&](UINT which, const auto& take) {
        FORMATETC format = MemoryFormat(which);
        STGMEDIUM medium{};
        if (FAILED(data->GetData(&format, &medium))) return;
        if (const void* const at = medium.tymed == TYMED_HGLOBAL ? GlobalLock(medium.hGlobal) : nullptr) take(at, GlobalSize(medium.hGlobal)), GlobalUnlock(medium.hGlobal);
        ReleaseStgMedium(&medium);
    };
    bool own = false;
    read(OwnDrag::Format(), [&](const void* at, std::size_t size) {
        OwnDrag::Mark mark;
        if (size < sizeof mark) return;
        std::memcpy(&mark, at, sizeof mark);
        const std::lock_guard<std::mutex> lock(OwnDrag::mutex);
        if (mark.process == GetCurrentProcessId() && mark.number == OwnDrag::number && OwnDrag::transfer) out = *OwnDrag::transfer, own = true;
    });
    if (own) return out;
    read(CF_HDROP, [&](const void* at, std::size_t) {
        const auto drop = static_cast<HDROP>(const_cast<void*>(at));
        const UINT count = DragQueryFileW(drop, 0xFFFFFFFF, nullptr, 0);
        for (UINT i = 0; i < count; ++i) {
            std::wstring path(DragQueryFileW(drop, i, nullptr, 0), L'\0');
            DragQueryFileW(drop, i, path.data(), static_cast<UINT>(path.size() + 1));
            out.files.push_back(NarrowOf(path));
        }
    });
    read(CF_UNICODETEXT, [&](const void* at, std::size_t size) {
        const auto* const text = static_cast<const wchar_t*>(at);
        out.text = NarrowOf(std::wstring(text, wcsnlen(text, size / sizeof(wchar_t))));
    });
    return out;
}

// Where a drag out of a window goes: on while the left button is held, given up with Escape.
class DragSource final : public IDropSource {
public:
    explicit DragSource(std::function<void()> moved) : moved_(std::move(moved)) {}
    //@own: IUnknown
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID id, void** out) override {
        if (out == nullptr) return E_POINTER;
        *out = id == IID_IUnknown || id == IID_IDropSource ? static_cast<IDropSource*>(this) : nullptr;
        if (*out == nullptr) return E_NOINTERFACE;
        AddRef();
        return S_OK;
    }
    //@own: IUnknown
    ULONG STDMETHODCALLTYPE AddRef() override { return ++references_; }
    //@own: IUnknown
    ULONG STDMETHODCALLTYPE Release() override {
        const ULONG left = --references_;
        if (left == 0) delete this;
        return left;
    }
    //@own: whether the drag ended by the button's release
    bool Released() const { return released_; }
    //@own: the button's release drops, Escape does not
    HRESULT STDMETHODCALLTYPE QueryContinueDrag(BOOL escape, DWORD keys) override {
        moved_();
        released_ = !escape && (keys & MK_LBUTTON) == 0;
        return escape ? DRAGDROP_S_CANCEL : (keys & MK_LBUTTON) == 0 ? DRAGDROP_S_DROP : S_OK;
    }
    //@own: the system's own pointers, with their sign of a copy
    HRESULT STDMETHODCALLTYPE GiveFeedback(DWORD) override {
        moved_();
        return DRAGDROP_S_USEDEFAULTCURSORS;
    }

private:
    std::function<void()> moved_;
    bool released_ = false;
    ULONG references_ = 1;
};

} // namespace Glassier::Platform
