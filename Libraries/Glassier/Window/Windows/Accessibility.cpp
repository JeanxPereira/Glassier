#include "Accessibility.h"
#include "Window/AccessibleNodes.h"

#include <objbase.h>
#include <oleauto.h>
#include <uiautomationcore.h>
#include <uiautomationcoreapi.h>
#include <uiautomationclient.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <map>
#include <optional>
#include <string>
#include <utility>

// The interfaces' ids come by __uuidof, a Microsoft extension token that -Wpedantic flags.
#pragma clang diagnostic ignored "-Wlanguage-extension-token"

namespace Glassier::Platform {

namespace {

using Node = Runtime::AccessibilityNode;
using Id = Runtime::AccessibilityId;
using Role = Runtime::AccessibilityRole;

// UIAutomationCore, loaded with the first reader.
struct Library {
    decltype(&UiaReturnRawElementProvider) answer = nullptr;
    decltype(&UiaHostProviderFromHwnd) host = nullptr;
    decltype(&UiaClientsAreListening) listening = nullptr;
    decltype(&UiaRaiseAutomationEvent) event = nullptr;
    decltype(&UiaRaiseAutomationPropertyChangedEvent) property = nullptr;
    decltype(&UiaRaiseStructureChangedEvent) structure = nullptr;
    decltype(&UiaDisconnectProvider) disconnect = nullptr;
    bool ready = false;

    //@own: the functions by name; the library stays for the process
    Library() {
        const HMODULE module = LoadLibraryExW(L"uiautomationcore.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
        if (module == nullptr) return;
        const auto take = [&](auto& function, const char* name) {
            function = reinterpret_cast<std::remove_reference_t<decltype(function)>>(reinterpret_cast<void*>(GetProcAddress(module, name)));
            return function != nullptr;
        };
        ready = take(answer, "UiaReturnRawElementProvider") && take(host, "UiaHostProviderFromHwnd") && take(listening, "UiaClientsAreListening") && take(event, "UiaRaiseAutomationEvent") &&
                take(property, "UiaRaiseAutomationPropertyChangedEvent") && take(structure, "UiaRaiseStructureChangedEvent") && take(disconnect, "UiaDisconnectProvider");
    }
    //@own: one for the process
    static const Library& Get() {
        static const Library library;
        return library;
    }
};

//@own: UTF-8 as a string of COM's, the caller's to free
BSTR Wide(const std::string& utf8) {
    const int length = MultiByteToWideChar(CP_UTF8, 0, utf8.data(), static_cast<int>(utf8.size()), nullptr, 0);
    const BSTR out = SysAllocStringLen(nullptr, static_cast<UINT>(length));
    if (out != nullptr && length > 0) MultiByteToWideChar(CP_UTF8, 0, utf8.data(), static_cast<int>(utf8.size()), out, length);
    return out;
}
//@own: the way back
std::string Narrow(const wchar_t* text) {
    if (text == nullptr) return {};
    const int units = lstrlenW(text), length = WideCharToMultiByte(CP_UTF8, 0, text, units, nullptr, 0, nullptr, nullptr);
    std::string out(static_cast<std::size_t>(length), '\0');
    WideCharToMultiByte(CP_UTF8, 0, text, units, out.data(), length, nullptr, nullptr);
    return out;
}

//@own: what each role is among the control types of Windows
CONTROLTYPEID TypeOf(const Node& node) {
    switch (node.role) {
    case Role::StaticText:
    case Role::Heading: return UIA_TextControlTypeId;
    case Role::Image: return UIA_ImageControlTypeId;
    case Role::Link: return UIA_HyperlinkControlTypeId;
    case Role::Button:
    case Role::MenuButton:
    case Role::Switch:
    case Role::ColorWell:
    case Role::DisclosureTriangle: return UIA_ButtonControlTypeId;
    case Role::PopUpButton:
    case Role::ComboBox: return UIA_ComboBoxControlTypeId;
    case Role::CheckBox: return UIA_CheckBoxControlTypeId;
    case Role::RadioButton: return UIA_RadioButtonControlTypeId;
    case Role::TabList: return UIA_TabControlTypeId;
    case Role::Tab: return UIA_TabItemControlTypeId;
    case Role::Slider: return UIA_SliderControlTypeId;
    case Role::Stepper:
    case Role::DateField: return UIA_SpinnerControlTypeId;
    case Role::Progress: return UIA_ProgressBarControlTypeId;
    case Role::TextField:
    case Role::SearchField:
    case Role::TextEditor: return UIA_EditControlTypeId;
    case Role::List:
    case Role::Outline:
    case Role::Table: return UIA_ListControlTypeId;
    case Role::Row: return UIA_ListItemControlTypeId;
    case Role::ColumnHeader: return UIA_HeaderItemControlTypeId;
    case Role::Toolbar: return UIA_ToolBarControlTypeId;
    case Role::Menu: return UIA_MenuControlTypeId;
    case Role::MenuItem: return UIA_MenuItemControlTypeId;
    case Role::Separator: return UIA_SeparatorControlTypeId;
    case Role::Dialog: return UIA_PaneControlTypeId;
    case Role::RadioGroup:
    case Role::Group:
    case Role::None: break;
    }
    return node.adjust ? UIA_SliderControlTypeId : UIA_GroupControlTypeId;
}

using Placed = AccessibleNodes::Placed;

class Provider;

} // namespace

struct AccessibilityBridge::Shared {
    Window window;
    AccessibleNodes nodes{[this] { return window.tree ? window.tree() : std::vector<Node>{}; }};
    bool asked = false, posted = false, gone = false, apartment = false;
    std::vector<std::pair<Id, std::function<void(const Node&)>>> waiting;
    AccessibleStates told;
    std::optional<Id> focused;
    std::vector<Id> roots;
    Provider* root = nullptr;
    double raised = 0.0;

    //@own: something done to an element, at once, on the tree as it is
    template <class F>
    HRESULT Do(const Id& id, const F& action) {
        if (gone) return static_cast<HRESULT>(UIA_E_ELEMENTNOTAVAILABLE);
        nodes.Stale();
        const Placed* const at = nodes.Find(id);
        if (at == nullptr) return static_cast<HRESULT>(UIA_E_ELEMENTNOTAVAILABLE);
        if (!at->node->enabled) return static_cast<HRESULT>(UIA_E_ELEMENTNOTENABLED);
        // The action may make another tree, and a window that closes in it takes the functions away.
        const Node node = *at->node;
        const std::function<void(const std::function<void()>&)> perform = window.perform;
        HRESULT done = S_OK;
        const auto run = [&] { done = action(node) ? S_OK : static_cast<HRESULT>(UIA_E_INVALIDOPERATION); };
        if (perform) perform(run);
        else run();
        nodes.Stale();
        if (!gone && window.acted) window.acted();
        return done;
    }
    //@own: the same once the reader has its answer: what it opens may run a loop of its own
    HRESULT Later(const Id& id, std::function<void(const Node&)> action) {
        if (gone || nodes.Find(id) == nullptr) return static_cast<HRESULT>(UIA_E_ELEMENTNOTAVAILABLE);
        if (!nodes.Find(id)->node->enabled) return static_cast<HRESULT>(UIA_E_ELEMENTNOTENABLED);
        waiting.emplace_back(id, std::move(action));
        Post();
        return S_OK;
    }
    //@own: one message at a time
    void Post() {
        if (!std::exchange(posted, true)) PostMessageW(window.handle, window.message, 0, 0);
    }
};

namespace {

using Shared = AccessibilityBridge::Shared;

// An element of the window, or the window itself without an id. It finds its node anew at each question.
class Provider final : public IRawElementProviderSimple2, public IRawElementProviderFragmentRoot, public IRawElementProviderFragment, public IInvokeProvider, public IToggleProvider,
                       public IRangeValueProvider, public IValueProvider, public ISelectionProvider, public ISelectionItemProvider, public IExpandCollapseProvider, public IScrollItemProvider {
public:
    Provider(std::shared_ptr<Shared> shared, std::optional<Id> id) : shared_(std::move(shared)), id_(std::move(id)) {}

    //@own: IUnknown
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID id, void** out) override {
        if (out == nullptr) return E_POINTER;
        *out = nullptr;
        if (id == __uuidof(IUnknown) || id == __uuidof(IRawElementProviderSimple) || id == __uuidof(IRawElementProviderSimple2))
            *out = static_cast<IRawElementProviderSimple2*>(this);
        else if (id == __uuidof(IRawElementProviderFragment)) *out = static_cast<IRawElementProviderFragment*>(this);
        else if (id == __uuidof(IRawElementProviderFragmentRoot) && !id_) *out = static_cast<IRawElementProviderFragmentRoot*>(this);
        else if (id_ && id == __uuidof(IInvokeProvider)) *out = static_cast<IInvokeProvider*>(this);
        else if (id_ && id == __uuidof(IToggleProvider)) *out = static_cast<IToggleProvider*>(this);
        else if (id_ && id == __uuidof(IRangeValueProvider)) *out = static_cast<IRangeValueProvider*>(this);
        else if (id_ && id == __uuidof(IValueProvider)) *out = static_cast<IValueProvider*>(this);
        else if (id_ && id == __uuidof(ISelectionProvider)) *out = static_cast<ISelectionProvider*>(this);
        else if (id_ && id == __uuidof(ISelectionItemProvider)) *out = static_cast<ISelectionItemProvider*>(this);
        else if (id_ && id == __uuidof(IExpandCollapseProvider)) *out = static_cast<IExpandCollapseProvider*>(this);
        else if (id_ && id == __uuidof(IScrollItemProvider)) *out = static_cast<IScrollItemProvider*>(this);
        else return E_NOINTERFACE;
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

    //@own: a provider in the window's process, called on the window's thread
    HRESULT STDMETHODCALLTYPE get_ProviderOptions(ProviderOptions* out) override {
        *out = static_cast<ProviderOptions>(ProviderOptions_ServerSideProvider | ProviderOptions_UseComThreading);
        return S_OK;
    }
    //@own: the patterns an element has, by what it can do
    HRESULT STDMETHODCALLTYPE GetPatternProvider(PATTERNID pattern, IUnknown** out) override {
        *out = nullptr;
        if (!id_) return Alive();
        const Node* const node = Here();
        if (node == nullptr) return kGone;
        bool has = false;
        switch (pattern) {
        case UIA_InvokePatternId: has = node->press && !node->expanded && (node->role == Role::MenuItem || (!Toggles(*node) && node->role != Role::RadioButton && node->role != Role::Tab)); break;
        case UIA_TogglePatternId: has = Toggles(*node); break;
        case UIA_RangeValuePatternId: has = Ranged(*node); break;
        case UIA_ValuePatternId: has = Valued(*node); break;
        case UIA_SelectionPatternId: has = Selects(node->role); break;
        case UIA_SelectionItemPatternId: has = node->selected.has_value(); break;
        case UIA_ExpandCollapsePatternId: has = node->expanded.has_value(); break;
        case UIA_ScrollItemPatternId: has = static_cast<bool>(node->reveal); break;
        default: break;
        }
        if (!has) return S_OK;
        IUnknown* const face = pattern == UIA_InvokePatternId        ? static_cast<IUnknown*>(static_cast<IInvokeProvider*>(this))
                               : pattern == UIA_TogglePatternId        ? static_cast<IUnknown*>(static_cast<IToggleProvider*>(this))
                               : pattern == UIA_RangeValuePatternId    ? static_cast<IUnknown*>(static_cast<IRangeValueProvider*>(this))
                               : pattern == UIA_ValuePatternId         ? static_cast<IUnknown*>(static_cast<IValueProvider*>(this))
                               : pattern == UIA_SelectionPatternId     ? static_cast<IUnknown*>(static_cast<ISelectionProvider*>(this))
                               : pattern == UIA_SelectionItemPatternId ? static_cast<IUnknown*>(static_cast<ISelectionItemProvider*>(this))
                               : pattern == UIA_ExpandCollapsePatternId ? static_cast<IUnknown*>(static_cast<IExpandCollapseProvider*>(this))
                                                                       : static_cast<IUnknown*>(static_cast<IScrollItemProvider*>(this));
        face->AddRef();
        *out = face;
        return S_OK;
    }
    //@own: what an element says of itself
    HRESULT STDMETHODCALLTYPE GetPropertyValue(PROPERTYID property, VARIANT* out) override {
        VariantInit(out);
        const auto text = [&](const std::string& s) { out->vt = VT_BSTR, out->bstrVal = Wide(s); };
        const auto truth = [&](bool b) { out->vt = VT_BOOL, out->boolVal = b ? VARIANT_TRUE : VARIANT_FALSE; };
        const auto number = [&](long n) { out->vt = VT_I4, out->lVal = n; };
        if (property == UIA_FrameworkIdPropertyId) return text("Glassier"), S_OK;
        if (property == UIA_ProviderDescriptionPropertyId) return text("Glassier"), S_OK;
        // The window's own name and place are the system's (HostRawElementProvider), which knows it for no window: it has no caption.
        if (!id_ && property == UIA_ControlTypePropertyId) return number(UIA_WindowControlTypeId), Alive();
        if (!id_) return Alive();
        const Node* const node = Here();
        if (node == nullptr) return kGone;
        switch (property) {
        case UIA_ControlTypePropertyId: number(TypeOf(*node)); break;
        case UIA_NamePropertyId: text(!node->label.empty() ? node->label : node->placeholder); break;
        case UIA_AutomationIdPropertyId: if (!node->identifier.empty()) text(node->identifier); break;
        case UIA_HelpTextPropertyId: if (!node->hint.empty() || !node->placeholder.empty()) text(!node->hint.empty() ? node->hint : node->placeholder); break;
        case UIA_IsEnabledPropertyId: truth(node->enabled); break;
        case UIA_IsKeyboardFocusablePropertyId: truth(node->focusable); break;
        case UIA_HasKeyboardFocusPropertyId: truth(node->focused && ::GetFocus() == shared_->window.handle); break;
        case UIA_IsOffscreenPropertyId: truth(node->offscreen); break;
        case UIA_IsControlElementPropertyId: truth(true); break;
        case UIA_IsContentElementPropertyId: truth(node->role != Role::Separator); break;
        case UIA_HeadingLevelPropertyId: number(node->role == Role::Heading ? HeadingLevel1 : HeadingLevel_None); break;
        case UIA_IsPasswordPropertyId: truth(node->secret); break;
        case UIA_IsDialogPropertyId: truth(node->role == Role::Dialog); break;
        case UIA_PositionInSetPropertyId: if (node->position > 0) number(node->position); break;
        case UIA_SizeOfSetPropertyId: if (node->count > 0) number(node->count); break;
        default: break;
        }
        return S_OK;
    }
    //@own: the window's own provider under its root
    HRESULT STDMETHODCALLTYPE get_HostRawElementProvider(IRawElementProviderSimple** out) override {
        *out = nullptr;
        if (id_) return S_OK;
        return shared_->gone ? kGone : Library::Get().host(shared_->window.handle, out);
    }
    //@own: the element's context menu
    HRESULT STDMETHODCALLTYPE ShowContextMenu() override {
        const Node* const node = id_ ? Here() : nullptr;
        if (node == nullptr || !node->menu) return kRefused;
        return shared_->Later(*id_, [](const Node& n) { if (n.menu) n.menu(); });
    }

    //@own: the elements around this one
    HRESULT STDMETHODCALLTYPE Navigate(NavigateDirection direction, IRawElementProviderFragment** out) override {
        *out = nullptr;
        if (shared_->gone) return kGone;
        const std::vector<Node>& tree = shared_->nodes.Tree();
        const Placed* const at = id_ ? shared_->nodes.Find(*id_) : nullptr;
        if (id_ && at == nullptr) return kGone;
        const std::vector<Node>& inside = at ? at->node->children : tree;
        const Node* to = nullptr;
        if (direction == NavigateDirection_FirstChild) to = inside.empty() ? nullptr : &inside.front();
        else if (direction == NavigateDirection_LastChild) to = inside.empty() ? nullptr : &inside.back();
        else if (at == nullptr) return S_OK;
        else if (direction == NavigateDirection_Parent) {
            *out = Make(at->parent);
            return S_OK;
        } else {
            const Placed* const parent = at->parent ? shared_->nodes.Find(*at->parent) : nullptr;
            const std::vector<Node>& beside = parent ? parent->node->children : tree;
            if (direction == NavigateDirection_NextSibling && at->at + 1 < beside.size()) to = &beside[at->at + 1];
            if (direction == NavigateDirection_PreviousSibling && at->at > 0) to = &beside[at->at - 1];
        }
        if (to != nullptr) *out = Make(to->id);
        return S_OK;
    }
    //@own: its id as the system keeps it, the window's part before it
    HRESULT STDMETHODCALLTYPE GetRuntimeId(SAFEARRAY** out) override {
        *out = nullptr;
        if (!id_) return S_OK;
        const auto low = [](std::uint64_t v) { return static_cast<int>(static_cast<std::uint32_t>(v)); };
        const int parts[] = {UiaAppendRuntimeId, low(id_->space), low(id_->node), low(id_->node >> 32), low(id_->part)};
        SAFEARRAY* const array = SafeArrayCreateVector(VT_I4, 0, static_cast<ULONG>(std::size(parts)));
        if (array == nullptr) return E_OUTOFMEMORY;
        for (LONG i = 0; i < static_cast<LONG>(std::size(parts)); ++i) SafeArrayPutElement(array, &i, const_cast<int*>(&parts[i]));
        *out = array;
        return S_OK;
    }
    //@own: its frame on the screen, in pixels
    HRESULT STDMETHODCALLTYPE get_BoundingRectangle(UiaRect* out) override {
        *out = {};
        if (!id_) return Alive();
        const Node* const node = Here();
        if (node == nullptr) return kGone;
        POINT corner{};
        ClientToScreen(shared_->window.handle, &corner);
        const double scale = shared_->window.scale();
        *out = {corner.x + node->frame.x * scale, corner.y + node->frame.y * scale, node->frame.width * scale, node->frame.height * scale};
        return S_OK;
    }
    //@own: no other providers in it
    HRESULT STDMETHODCALLTYPE GetEmbeddedFragmentRoots(SAFEARRAY** out) override {
        *out = nullptr;
        return S_OK;
    }
    //@own: the keys to the element, and to the window
    HRESULT STDMETHODCALLTYPE SetFocus() override {
        if (shared_->gone) return kGone;
        if (::GetFocus() != shared_->window.handle) ::SetFocus(shared_->window.handle);
        if (!id_) return S_OK;
        return shared_->Do(*id_, [](const Node& node) {
            if (node.offscreen && node.reveal) node.reveal();
            if (node.focus) node.focus();
            return static_cast<bool>(node.focus);
        });
    }
    //@own: the window's root
    HRESULT STDMETHODCALLTYPE get_FragmentRoot(IRawElementProviderFragmentRoot** out) override {
        *out = nullptr;
        if (shared_->gone || shared_->root == nullptr) return kGone;
        *out = shared_->root;
        (*out)->AddRef();
        return S_OK;
    }

    //@own: the front element at a point of the screen
    HRESULT STDMETHODCALLTYPE ElementProviderFromPoint(double x, double y, IRawElementProviderFragment** out) override {
        *out = nullptr;
        if (shared_->gone) return kGone;
        POINT corner{};
        ClientToScreen(shared_->window.handle, &corner);
        const double scale = shared_->window.scale();
        if (const Node* const node = ElementAt(shared_->nodes.Tree(), {(x - corner.x) / scale, (y - corner.y) / scale})) *out = Make(node->id);
        return S_OK;
    }
    //@own: the element with the keys
    HRESULT STDMETHODCALLTYPE GetFocus(IRawElementProviderFragment** out) override {
        *out = nullptr;
        if (shared_->gone) return kGone;
        if (const std::optional<Id> focus = FocusIn(shared_->nodes.Tree())) *out = Make(focus);
        return S_OK;
    }

    //@own: IInvokeProvider
    HRESULT STDMETHODCALLTYPE Invoke() override {
        return shared_->Later(*id_, [](const Node& n) { if (n.press) n.press(); });
    }

    //@own: IToggleProvider
    HRESULT STDMETHODCALLTYPE Toggle() override { return shared_->Do(*id_, [](const Node& n) { return n.press ? (n.press(), true) : false; }); }
    //@own: IToggleProvider
    HRESULT STDMETHODCALLTYPE get_ToggleState(ToggleState* out) override {
        return Read([&](const Node& n) { *out = !n.checked || *n.checked == 0 ? ToggleState_Off : *n.checked == 1 ? ToggleState_On : ToggleState_Indeterminate; });
    }

    //@own: IRangeValueProvider: to a value, else a step towards it
    HRESULT STDMETHODCALLTYPE SetValue(double value) override {
        return shared_->Do(*id_, [&](const Node& n) { return SetRange(n, value); });
    }
    //@own: IRangeValueProvider
    HRESULT STDMETHODCALLTYPE get_Value(double* out) override { return Read([&](const Node& n) { *out = RangeOf(n).value; }); }
    //@own: IRangeValueProvider and IValueProvider: the two interfaces ask it by one name, of a range where there is one
    HRESULT STDMETHODCALLTYPE get_IsReadOnly(BOOL* out) override {
        return Read([&](const Node& n) { *out = !n.enabled || !(n.editable ? static_cast<bool>(n.setText) : Ranged(n) && (n.setValue || n.adjust)); });
    }
    //@own: IRangeValueProvider
    HRESULT STDMETHODCALLTYPE get_Maximum(double* out) override { return Read([&](const Node& n) { *out = RangeOf(n).maximum; }); }
    //@own: IRangeValueProvider
    HRESULT STDMETHODCALLTYPE get_Minimum(double* out) override { return Read([&](const Node& n) { *out = RangeOf(n).minimum; }); }
    //@own: IRangeValueProvider
    HRESULT STDMETHODCALLTYPE get_LargeChange(double* out) override { return get_SmallChange(out); }
    //@own: IRangeValueProvider
    HRESULT STDMETHODCALLTYPE get_SmallChange(double* out) override { return Read([&](const Node& n) { *out = RangeOf(n).step; }); }

    //@own: IValueProvider: another text in place of the whole
    HRESULT STDMETHODCALLTYPE SetValue(LPCWSTR value) override {
        return shared_->Do(*id_, [&](const Node& n) { return n.setText ? (n.setText(Narrow(value)), true) : false; });
    }
    //@own: IValueProvider
    HRESULT STDMETHODCALLTYPE get_Value(BSTR* out) override {
        *out = nullptr;
        return Read([&](const Node& n) { *out = Wide(n.value); });
    }

    //@own: ISelectionProvider: the parts and the rows that are selected
    HRESULT STDMETHODCALLTYPE GetSelection(SAFEARRAY** out) override {
        *out = nullptr;
        return Read([&](const Node& n) {
            const std::vector<Id> selected = SelectedIn(n);
            SAFEARRAY* const array = SafeArrayCreateVector(VT_UNKNOWN, 0, static_cast<ULONG>(selected.size()));
            for (LONG i = 0; array != nullptr && i < static_cast<LONG>(selected.size()); ++i) {
                IRawElementProviderSimple* const one = static_cast<IRawElementProviderSimple2*>(new Provider(shared_, selected[static_cast<std::size_t>(i)]));
                SafeArrayPutElement(array, &i, one);
                one->Release();
            }
            *out = array;
        });
    }
    //@own: ISelectionProvider
    HRESULT STDMETHODCALLTYPE get_CanSelectMultiple(BOOL* out) override { return *out = FALSE, S_OK; }
    //@own: ISelectionProvider
    HRESULT STDMETHODCALLTYPE get_IsSelectionRequired(BOOL* out) override {
        return Read([&](const Node& n) { *out = n.role == Role::TabList || n.role == Role::RadioGroup; });
    }

    //@own: ISelectionItemProvider
    HRESULT STDMETHODCALLTYPE Select() override {
        return shared_->Do(*id_, [](const Node& n) { return n.select ? (n.select(), true) : n.press ? (n.press(), true) : false; });
    }
    //@own: ISelectionItemProvider: the rows are selected one at a time
    HRESULT STDMETHODCALLTYPE AddToSelection() override { return Select(); }
    //@own: ISelectionItemProvider
    HRESULT STDMETHODCALLTYPE RemoveFromSelection() override { return kRefused; }
    //@own: ISelectionItemProvider
    HRESULT STDMETHODCALLTYPE get_IsSelected(BOOL* out) override { return Read([&](const Node& n) { *out = n.selected.value_or(false); }); }
    //@own: ISelectionItemProvider: the nearest element that selects among what it holds
    HRESULT STDMETHODCALLTYPE get_SelectionContainer(IRawElementProviderSimple** out) override {
        *out = nullptr;
        if (shared_->gone) return kGone;
        const Placed* at = shared_->nodes.Find(*id_);
        while (at != nullptr && at->parent) {
            const Id parent = *at->parent;
            at = shared_->nodes.Find(parent);
            if (at != nullptr && Selects(at->node->role)) return *out = static_cast<IRawElementProviderSimple2*>(new Provider(shared_, parent)), S_OK;
        }
        return S_OK;
    }

    //@own: IExpandCollapseProvider
    HRESULT STDMETHODCALLTYPE Expand() override {
        return shared_->Later(*id_, [](const Node& n) { if (n.expand) n.expand(true); else if (n.press && !n.expanded.value_or(false)) n.press(); });
    }
    //@own: IExpandCollapseProvider
    HRESULT STDMETHODCALLTYPE Collapse() override {
        return shared_->Later(*id_, [](const Node& n) { if (n.expand) n.expand(false); });
    }
    //@own: IExpandCollapseProvider
    HRESULT STDMETHODCALLTYPE get_ExpandCollapseState(ExpandCollapseState* out) override {
        return Read([&](const Node& n) { *out = n.expanded.value_or(false) ? ExpandCollapseState_Expanded : ExpandCollapseState_Collapsed; });
    }

    //@own: IScrollItemProvider
    HRESULT STDMETHODCALLTYPE ScrollIntoView() override { return shared_->Do(*id_, [](const Node& n) { return n.reveal ? (n.reveal(), true) : false; }); }

    //@own: a provider for an element, or the root
    IRawElementProviderFragment* Make(const std::optional<Id>& id) const {
        if (id) return new Provider(shared_, id);
        if (shared_->root != nullptr) shared_->root->AddRef();
        return shared_->root;
    }
    IRawElementProviderSimple* Simple() { return static_cast<IRawElementProviderSimple2*>(this); }

private:
    static constexpr HRESULT kGone = static_cast<HRESULT>(UIA_E_ELEMENTNOTAVAILABLE), kRefused = static_cast<HRESULT>(UIA_E_INVALIDOPERATION);

    HRESULT Alive() const { return shared_->gone ? kGone : S_OK; }
    //@own: its node; null once it has gone
    const Node* Here() const {
        if (shared_->gone) return nullptr;
        const Placed* const at = shared_->nodes.Find(*id_);
        return at ? at->node : nullptr;
    }
    template <class F>
    HRESULT Read(const F& read) const {
        const Node* const node = Here();
        if (node == nullptr) return kGone;
        read(*node);
        return S_OK;
    }
    std::shared_ptr<Shared> shared_;
    std::optional<Id> id_;
    std::atomic<ULONG> references_{1};
};

//@own: one property of an element is another
void RaiseProperty(Provider& provider, PROPERTYID property, VARIANT before, VARIANT now) {
    Library::Get().property(provider.Simple(), property, before, now);
    VariantClear(&before), VariantClear(&now);
}
//@own: the values as COM carries them
VARIANT Of(const std::string& text) {
    VARIANT v;
    VariantInit(&v);
    v.vt = VT_BSTR, v.bstrVal = Wide(text);
    return v;
}
//@own: the values as COM carries them
VARIANT Of(int number) {
    VARIANT v;
    VariantInit(&v);
    v.vt = VT_I4, v.lVal = number;
    return v;
}
//@own: the values as COM carries them
VARIANT Of(double number) {
    VARIANT v;
    VariantInit(&v);
    v.vt = VT_R8, v.dblVal = number;
    return v;
}

//@own: seconds on the steady clock
double Now() { return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count(); }

} // namespace

//@own: see the header
AccessibilityBridge::AccessibilityBridge(Window window) : shared_(std::make_shared<Shared>()) { shared_->window = std::move(window); }

//@own: the elements a reader still holds answer that they are gone
AccessibilityBridge::~AccessibilityBridge() {
    shared_->gone = true;
    shared_->nodes.End();
    shared_->window.tree = nullptr, shared_->window.perform = nullptr, shared_->window.acted = nullptr, shared_->window.scale = nullptr;
    if (Provider* const root = std::exchange(shared_->root, nullptr)) {
        Library::Get().answer(shared_->window.handle, 0, 0, nullptr);
        Library::Get().disconnect(root->Simple());
        root->Release();
    }
    if (shared_->apartment) CoUninitialize();
}

//@own: see the header
bool AccessibilityBridge::Asks(LPARAM lp) { return static_cast<long>(lp) == static_cast<long>(UiaRootObjectId); }

//@own: see the header
LRESULT AccessibilityBridge::Answer(WPARAM wp, LPARAM lp) {
    if (!Asks(lp) || !Library::Get().ready) return 0;
    if (shared_->root == nullptr) {
        shared_->apartment = SUCCEEDED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE));
        shared_->root = new Provider(shared_, std::nullopt);
        shared_->nodes.Stale();
        // What there is as the reader comes is no change.
        const std::vector<Node>& tree = shared_->nodes.Tree();
        shared_->told = StatesOf(tree);
        for (const Node& node : tree) shared_->roots.push_back(node.id);
        shared_->focused = FocusIn(tree);
    }
    shared_->asked = true;
    return Library::Get().answer(shared_->window.handle, wp, lp, shared_->root->Simple());
}

//@own: see the header
void AccessibilityBridge::Changed() {
    shared_->nodes.Stale();
    if (shared_->asked) shared_->Post();
}

//@own: see the header
void AccessibilityBridge::Run() {
    const std::shared_ptr<Shared> shared = shared_;
    shared->posted = false;
    for (auto& [id, action] : std::exchange(shared->waiting, {})) shared->Do(id, [&](const Node& node) { return action(node), true; });
    if (shared->gone || !shared->asked || !Library::Get().listening()) return;
    // A motion makes a frame after another: what it changes is told a few times a second.
    constexpr double kBetween = 0.05;
    const double now = Now();
    if (now - shared->raised < kBetween) {
        SetTimer(shared->window.handle, shared->window.timer, static_cast<UINT>(kBetween * 1000.0), nullptr);
        return;
    }
    shared->raised = now;
    const std::vector<Node>& tree = shared->nodes.Tree();
    const AccessibleStates next = StatesOf(tree);
    std::vector<Id> roots;
    for (const Node& node : tree) roots.push_back(node.id);
    const std::optional<Id> focused = FocusIn(tree);
    const AccessibleStates before = std::exchange(shared->told, next);
    const std::vector<Id> rootsBefore = std::exchange(shared->roots, roots);
    const std::optional<Id> focusBefore = std::exchange(shared->focused, focused);
    const auto with = [&](const Id& id, const auto& raise) {
        Provider* const provider = new Provider(shared, id);
        raise(*provider);
        provider->Release();
    };
    bool structure = roots != rootsBefore;
    for (const auto& [id, told] : next) {
        const auto was = before.find(id);
        if (was == before.end()) {
            if (const Placed* const at = shared->nodes.Find(id); at && at->node->role == Role::Menu) with(id, [&](Provider& p) { Library::Get().event(p.Simple(), UIA_MenuOpenedEventId); });
            continue;
        }
        const AccessibleState& old = was->second;
        structure = structure || old.children != told.children;
        if (old.name != told.name) with(id, [&](Provider& p) { RaiseProperty(p, UIA_NamePropertyId, Of(old.name), Of(told.name)); });
        if (old.value != told.value) with(id, [&](Provider& p) { RaiseProperty(p, UIA_ValueValuePropertyId, Of(old.value), Of(told.value)); });
        if (old.range != told.range && told.range) with(id, [&](Provider& p) { RaiseProperty(p, UIA_RangeValueValuePropertyId, Of(old.range.value_or(0.0)), Of(*told.range)); });
        if (old.checked != told.checked && told.checked) with(id, [&](Provider& p) { RaiseProperty(p, UIA_ToggleToggleStatePropertyId, Of(old.checked.value_or(0)), Of(*told.checked)); });
        if (old.expanded != told.expanded && told.expanded) with(id, [&](Provider& p) { RaiseProperty(p, UIA_ExpandCollapseExpandCollapseStatePropertyId, Of(old.expanded.value_or(false) ? 1 : 0), Of(*told.expanded ? 1 : 0)); });
        if (told.selected.value_or(false) && !old.selected.value_or(false)) with(id, [&](Provider& p) { Library::Get().event(p.Simple(), UIA_SelectionItem_ElementSelectedEventId); });
    }
    if (structure && shared->root != nullptr) Library::Get().structure(shared->root->Simple(), StructureChangeType_ChildrenInvalidated, nullptr, 0);
    if (focused && focused != focusBefore && ::GetFocus() == shared->window.handle) with(*focused, [&](Provider& p) { Library::Get().event(p.Simple(), UIA_AutomationFocusChangedEventId); });
}

} // namespace Glassier::Platform
