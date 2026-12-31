#include <Glassier/Platform/FileChooser.h>
#include <Glassier/Runtime/View.h>

#include <cstdint>
#include <cstdio>
#include <memory>
#include <thread>
#include <utility>

namespace Glassier::Runtime {

namespace {

using Files = std::vector<std::filesystem::path>;

// What a dialog answered; each answer is another, for one that was cancelled is one too.
struct Answered {
    std::uint64_t serial = 0;
    Files files;
    bool operator==(const Answered&) const = default;
};

// The view the dialog is asked for from. The dialog blocks the thread it is on, so it has one of its own, and its answer comes back as a State's.
struct FileDialog {
    Element content;
    Binding<bool> shown;
    std::function<Files(std::string*)> ask;
    std::function<void(Files)> chosen;
    State<Answered> answer = Answered{};
    State<std::shared_ptr<bool>> open = std::make_shared<bool>(false);
    //@own: the content that opens the dialog when the binding asks for it, one at a time
    Element body() const {
        return Element(content)
            .OnChange(shown.Get(), [ask = ask, answer = answer, open = *open](const bool&, const bool& now) {
                if (!now || std::exchange(*open, true)) return;
                std::thread([ask, answer, serial = answer->serial] {
                    std::string error;
                    Files files = ask(&error);
                    if (!error.empty()) std::fprintf(stderr, "file dialog: %s\n", error.c_str());
                    answer = Answered{serial + 1, std::move(files)};
                }).detach();
            }, true)
            .OnChange(*answer, [shown = shown, chosen = chosen, open = *open](const Answered&, const Answered& now) {
                *open = false;
                shown.Set(false);
                if (!now.files.empty()) chosen(now.files);
            });
    }
};

} // namespace

//@re D SwiftUI View.fileImporter(isPresented:allowedContentTypes:allowsMultipleSelection:onCompletion:)
Element Element::FileImporter(Binding<bool> shown, Platform::FileKind kind, std::function<void(Files)> chosen, bool several) && {
    Element own = std::move(*this);
    const auto ask = [kind = std::move(kind), several](std::string* error) {
        if (several) return Platform::ChooseFiles(kind.name, kind.extensions, error);
        const std::optional<std::filesystem::path> one = Platform::ChooseFile(kind.name, kind.extensions, error);
        return one ? Files{*one} : Files{};
    };
    return Element(FileDialog{own, std::move(shown), ask, std::move(chosen)}).Carrying(own);
}

//@re D SwiftUI View.fileExporter(isPresented:document:contentTypes:defaultFilename:onCompletion:onCancellation:)
Element Element::FileExporter(Binding<bool> shown, std::string name, std::vector<Platform::FileKind> kinds, std::function<void(std::filesystem::path)> chosen) && {
    Element own = std::move(*this);
    const auto ask = [name = std::move(name), kinds = std::move(kinds)](std::string* error) {
        const std::optional<std::filesystem::path> one = Platform::ChooseFileToSave(name, kinds, error);
        return one ? Files{*one} : Files{};
    };
    return Element(FileDialog{own, std::move(shown), ask, [chosen = std::move(chosen)](Files files) { chosen(std::move(files.front())); }}).Carrying(own);
}

} // namespace Glassier::Runtime
