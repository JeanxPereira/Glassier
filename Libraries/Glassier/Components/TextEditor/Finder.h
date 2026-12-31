#pragma once

#include <Glassier/Components/FindNavigator.h>
#include <Glassier/Components/TextEditor.h>
#include <Glassier/Runtime/View.h>

#include <cstddef>
#include <functional>
#include <memory>
#include <optional>

// An editor's search: what its input, its bar and the layer over its text do of it.
namespace Glassier::Components {

struct Finder {
    std::shared_ptr<TextEditorModel> model;
    // The editor's own states: a State copied into another view would be that view's.
    Runtime::Binding<std::uint64_t> revision;
    std::function<void(std::string)> action;
    // The bar open or not, its second row, and who is typed in: the field that searches, the one that replaces, the text.
    std::function<void(bool)> show;
    Runtime::Binding<bool> replacing, searchFocused, textFocused;
    bool enabled = false, open = false, replaces = false;

    const FindMatches& Matches() const { return model->find->In(model->editor.Text()); }
    // The match that is selected.
    std::optional<std::size_t> Current() const;
    void Open(bool replace);
    void Close();
    // What is searched is another: the first match from the selection on.
    void Sought();
    bool Go(bool onward);
    void Replace();
    void ReplaceAll();
    void Changed();

private:
    void Choose(std::size_t match);
    void Moved();
};

// The bar, and the veil with its holes over a text laid by the model's lines.
Runtime::Element FindBar(Finder finder);
Runtime::Element FindLayer(const Finder& finder);

} // namespace Glassier::Components
