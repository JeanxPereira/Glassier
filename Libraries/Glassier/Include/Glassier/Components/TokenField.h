#pragma once

#include <Glassier/Components/TextField.h>
#include <Glassier/Runtime/View.h>

#include <cstddef>
#include <functional>
#include <map>
#include <optional>
#include <memory>
#include <string>
#include <vector>

// NSTokenField of macOS 27.2.1 (26B131): a field whose value is a list of words, each in a rounded rectangle of its own that is one character of
// the line (Notes\AppKit\TokenField26B131.md). A comma or Return makes one of what is typed, and so does leaving the field.
//
// With `completions` a list under the field offers what the word may become (Notes\AppKit\TokenCompletion26B131.md): the first is written in the
// line at once, what it adds selected, so that typing goes on over it. The arrows go through the list, Return and Tab make a token of the word,
// Right keeps it as text, Left goes back to where the typing was, Escape to what was typed.
//
// A press on a token that moves takes the chosen ones along, in words.
//
// Open seams: TokenLines (a line that does not fit wraps; here it scrolls), CompletionWindow (the list is the suggestions' panel under the field, where AppKit's is a plain window under the word), TokenDrop
// (tokens are dragged out of the field, but nothing is let go in it), TokenSelectionBehind (whether the text's selection shows between chosen tokens).
namespace Glassier::Components {

// What a field keeps between descriptions. In its line a token is one character of Unicode's private plane 15, whose title is in `titles`.
struct TokenFieldModel : TextFieldModel {
    std::map<std::string, std::string> titles;
    std::vector<std::string> tokens;    // the ones it was last described with or has told
    // The word that is being completed: where it begins, how much of it was typed, and how much the line has of the completion.
    struct Completing {
        std::size_t from = 0;
        std::string typed;
        std::size_t written = 0;
        std::shared_ptr<const std::vector<SearchSuggestion>> items;
    };
    std::optional<Completing> completing;
    std::optional<std::size_t> single;   // the token pressed, where it was among several chosen
};

struct TokenFieldView {
    std::string title;
    std::vector<std::string> tokens;
    std::function<void(std::vector<std::string>)> action;
    TextFieldOptions options = {};
    Runtime::State<std::uint64_t> revision = std::uint64_t{0};
    Runtime::State<bool> focused = false;
    Runtime::State<std::shared_ptr<TokenFieldModel>> model = std::make_shared<TokenFieldModel>();
    // The list of completions: whether it shows, its row, and the one the keys went to.
    Runtime::State<bool> offering = false;
    Runtime::State<std::optional<std::size_t>> chosen = std::optional<std::size_t>();
    Runtime::State<std::optional<std::string>> reached = std::optional<std::string>();
    Runtime::Element body();
};

// `action` is told the tokens whenever they are others; what is still being typed is not among them.
Runtime::Element TokenField(std::string title, std::vector<std::string> tokens, std::function<void(std::vector<std::string>)> action, TextFieldOptions options = {});
//@own: the binding's value and its write
inline Runtime::Element TokenField(std::string title, Runtime::Binding<std::vector<std::string>> tokens, TextFieldOptions options = {}) {
    return TokenField(std::move(title), *tokens, tokens.Setter(), std::move(options));
}

// Whether the character of a line at a byte is a token's.
bool IsToken(const std::string& line, std::size_t at);
// A line with what is before each comma, and with `all` the rest too, in tokens that `make` gives for their titles. The caret stays after what it
// was after.
struct TokenLine {
    std::string text;
    std::size_t caret = 0;
};
TokenLine Tokenized(const TokenLine& line, bool all, const std::function<std::string(std::string)>& make);

} // namespace Glassier::Components
