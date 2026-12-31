#include <Glassier/Platform/Printer.h>

#include "Platform/PdfPages.h"
#include "Platform/Windows/WideText.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>
#include <utility>

#include <windows.h>

#include <objbase.h>

#include <commdlg.h>

namespace Glassier::Platform {

namespace {

// The most pixels to a point: past 300 to the inch a page's picture is only larger.
constexpr double kFinest = 300.0 / 72.0;

//@own: a failed call as *error
bool Failed(const char* call, std::string* error) {
    if (error != nullptr) {
        char text[96];
        std::snprintf(text, sizeof(text), "%s failed: %lu", call, GetLastError());
        *error = text;
    }
    return false;
}

class DriverPrinter final : public Printer {
public:
    //@own: over a printer's device context, which it closes
    explicit DriverPrinter(HDC printer) : printer_(printer) {}
    DriverPrinter(const DriverPrinter&) = delete;
    DriverPrinter& operator=(const DriverPrinter&) = delete;
    //@own: a document not ended is given up
    ~DriverPrinter() override {
        if (begun_) AbortDoc(printer_);
        DeleteDC(printer_);
    }
    //@own: the printable area
    Size Page() const override { return {GetDeviceCaps(printer_, HORZRES) * 72.0 / Across(), GetDeviceCaps(printer_, VERTRES) * 72.0 / Down()}; }
    //@own: the driver's own, up to the finest
    double Scale() const override { return std::min(kFinest, Across() / 72.0); }
    //@own: StartDoc
    bool Begin(const std::string& title, std::string* error) override {
        const std::wstring name = WideOf(title);
        DOCINFOW document{};
        document.cbSize = sizeof(document), document.lpszDocName = name.c_str();
        begun_ = StartDocW(printer_, &document) > 0;
        return begun_ || Failed("StartDoc", error);
    }
    //@own: the picture over the whole of the printable area
    bool Add(const Image& page, std::string* error) override {
        const std::string pixels = PrintBytes(page, true);
        BITMAPINFO info{};
        info.bmiHeader.biSize = sizeof(info.bmiHeader), info.bmiHeader.biWidth = page.width, info.bmiHeader.biHeight = -page.height;
        info.bmiHeader.biPlanes = 1, info.bmiHeader.biBitCount = 32, info.bmiHeader.biCompression = BI_RGB;
        if (StartPage(printer_) <= 0) return Failed("StartPage", error);
        SetStretchBltMode(printer_, HALFTONE), SetBrushOrgEx(printer_, 0, 0, nullptr);
        const int drawn = StretchDIBits(printer_, 0, 0, GetDeviceCaps(printer_, HORZRES), GetDeviceCaps(printer_, VERTRES), 0, 0, page.width, page.height, pixels.data(), &info, DIB_RGB_COLORS, SRCCOPY);
        if (drawn == 0 || drawn == static_cast<int>(GDI_ERROR)) return Failed("StretchDIBits", error);
        return EndPage(printer_) > 0 || Failed("EndPage", error);
    }
    //@own: EndDoc
    bool End(std::string* error) override { return std::exchange(begun_, false) && (EndDoc(printer_) > 0 || Failed("EndDoc", error)); }

private:
    //@own: dots to the inch across
    double Across() const { return std::max(1, GetDeviceCaps(printer_, LOGPIXELSX)); }
    //@own: and down
    double Down() const { return std::max(1, GetDeviceCaps(printer_, LOGPIXELSY)); }

    HDC printer_;
    bool begun_ = false;
};

} // namespace

// The dialog is a window of this program's, the front one then: that is disabled until it closes.
//@own: PrintDlgEx, over the usual printer's settings
std::unique_ptr<Printer> Printer::Choose(const std::string&, bool landscape, std::string* error) {
    const HRESULT com = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
    HWND owner = GetForegroundWindow();
    DWORD process = 0;
    GetWindowThreadProcessId(owner, &process);
    if (process != GetCurrentProcessId()) owner = GetDesktopWindow();
    PRINTDLGEXW dialog{};
    dialog.lStructSize = sizeof(dialog), dialog.nStartPage = START_PAGE_GENERAL;
    if (landscape) {
        // The usual printer's settings turned; with none the dialog tells it.
        dialog.Flags = PD_RETURNDEFAULT, dialog.hwndOwner = owner;
        if (SUCCEEDED(PrintDlgExW(&dialog)) && dialog.hDevMode != nullptr)
            if (auto* const mode = static_cast<DEVMODEW*>(GlobalLock(dialog.hDevMode))) {
                mode->dmFields |= DM_ORIENTATION, mode->dmOrientation = DMORIENT_LANDSCAPE;
                GlobalUnlock(dialog.hDevMode);
            }
    }
    dialog.hwndOwner = owner, dialog.nCopies = 1;
    dialog.Flags = PD_RETURNDC | PD_USEDEVMODECOPIESANDCOLLATE | PD_NOPAGENUMS | PD_NOSELECTION | PD_NOCURRENTPAGE;
    const HRESULT hr = PrintDlgExW(&dialog);
    if (dialog.hDevMode != nullptr) GlobalFree(dialog.hDevMode);
    if (dialog.hDevNames != nullptr) GlobalFree(dialog.hDevNames);
    if (SUCCEEDED(com)) CoUninitialize();
    if (FAILED(hr)) {
        if (error != nullptr) {
            char text[64];
            std::snprintf(text, sizeof(text), "PrintDlgEx failed: 0x%08lX", static_cast<unsigned long>(hr));
            *error = text;
        }
        return nullptr;
    }
    if (dialog.dwResultAction == PD_RESULT_PRINT && dialog.hDC != nullptr) return std::make_unique<DriverPrinter>(dialog.hDC);
    if (dialog.hDC != nullptr) DeleteDC(dialog.hDC);
    return nullptr;
}

//@own: see PdfFile
std::unique_ptr<Printer> Printer::ToFile(const std::filesystem::path& pdf, bool landscape, std::string*) { return PdfFile(pdf, landscape); }

} // namespace Glassier::Platform
