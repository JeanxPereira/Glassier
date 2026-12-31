#pragma once

#include <functional>
#include <string>
#include <vector>

// What a program hands to others by the system's own means.
namespace Glassier::Platform {

struct SharedItems {
    std::string title;                     // what it is called: a message's subject
    std::string text = {};                 // UTF-8
    std::string address = {};              // http or https
    std::vector<std::string> files = {};   // their paths, UTF-8
    bool Empty() const { return text.empty() && address.empty() && files.empty(); }
};

// Whether the system has a sheet to share with: Windows does, a Linux desktop has none.
bool HasShareSheet();
// The sheet over the calling thread's active window. `failed` is told, on some thread, why it did not open or was left without its files.
void OpenShareSheet(SharedItems items, std::function<void(std::string)> failed);

// A new message in the person's mail program, with the subject and the text written; files are not taken. False, and *error, when there is none.
bool ComposeMail(const std::string& subject, const std::string& text, std::string* error);

} // namespace Glassier::Platform
