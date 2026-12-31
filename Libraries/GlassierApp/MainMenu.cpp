#include <GlassierApp/MainMenu.h>

#include <Glassier/Asset/PropertyList.h>

#include <memory>
#include <utility>

namespace Glassier::App {

namespace {

using Asset::Value;
using Components::MenuItem;

// Deeper than any menu a person can follow: a text that nests further is not one of ours.
constexpr int kDeepest = 16;

Value Text(std::string text) {
    Value value;
    value.text = std::move(text);
    return value;
}

Value Flag(bool on) {
    Value value;
    value.kind = Value::Kind::Boolean, value.boolean = on;
    return value;
}

Value Written(const std::vector<MenuItem>& items) {
    Value list;
    list.kind = Value::Kind::Array;
    for (const MenuItem& item : items) {
        Value entry;
        entry.kind = Value::Kind::Dictionary;
        if (item.separator) entry.entries["Separator"] = Flag(true);
        else {
            entry.entries["Title"] = Text(item.title);
            if (!item.enabled) entry.entries["Disabled"] = Flag(true);
            if (item.checked) entry.entries["Checked"] = Flag(true);
            if (std::string keys = item.KeyText(); !keys.empty()) entry.entries["Key"] = Text(std::move(keys));
            if (!item.symbol.empty()) entry.entries["Symbol"] = Text(item.symbol);
            if (!item.submenu.empty()) entry.entries["Items"] = Written(item.submenu);
        }
        list.items.push_back(std::move(entry));
    }
    return list;
}

std::string TextOf(const Value& entry, std::string_view key) {
    const Value* const value = entry.Find(key);
    return value != nullptr && value->kind == Value::Kind::String ? value->text : std::string();
}

bool FlagOf(const Value& entry, std::string_view key) {
    const Value* const value = entry.Find(key);
    return value != nullptr && value->kind == Value::Kind::Boolean && value->boolean;
}

bool ReadItems(const Value& list, const std::shared_ptr<const std::function<void(std::size_t)>>& choose, std::size_t* next, int depth, std::vector<MenuItem>* items) {
    if (list.kind != Value::Kind::Array || depth > kDeepest) return false;
    for (const Value& entry : list.items) {
        if (entry.kind != Value::Kind::Dictionary) return false;
        const std::size_t number = (*next)++;
        if (FlagOf(entry, "Separator")) {
            items->push_back(MenuItem::Separator());
            continue;
        }
        MenuItem item;
        item.title = TextOf(entry, "Title"), item.keyEquivalent = TextOf(entry, "Key"), item.symbol = TextOf(entry, "Symbol");
        item.enabled = !FlagOf(entry, "Disabled"), item.checked = FlagOf(entry, "Checked");
        if (const Value* const submenu = entry.Find("Items"); submenu != nullptr) {
            if (!ReadItems(*submenu, choose, next, depth + 1, &item.submenu)) return false;
        } else {
            item.action = [choose, number] { (*choose)(number); };
        }
        items->push_back(std::move(item));
    }
    return true;
}

const MenuItem* Find(const std::vector<MenuItem>& items, std::size_t* left) {
    for (const MenuItem& item : items) {
        if ((*left)-- == 0) return &item;
        if (const MenuItem* const found = Find(item.submenu, left); found != nullptr) return found;
    }
    return nullptr;
}

} // namespace

std::string WriteMenus(const AppMenus& app) {
    Value list;
    list.kind = Value::Kind::Array;
    for (const AppMenus::Menu& menu : app.menus) {
        Value entry;
        entry.kind = Value::Kind::Dictionary;
        entry.entries["Title"] = Text(menu.title), entry.entries["Items"] = Written(menu.items);
        list.items.push_back(std::move(entry));
    }
    return Asset::WriteXmlPropertyList(list);
}

std::optional<AppMenus> ReadMenus(std::string_view text, std::function<void(std::size_t)> choose) {
    Value list;
    std::string ignored;
    if (!Asset::ParseXmlPropertyList(text, &list, &ignored) || list.kind != Value::Kind::Array) return std::nullopt;
    const auto shared = std::make_shared<const std::function<void(std::size_t)>>(std::move(choose));
    AppMenus app;
    std::size_t next = 0;
    for (const Value& entry : list.items) {
        const Value* const items = entry.kind == Value::Kind::Dictionary ? entry.Find("Items") : nullptr;
        AppMenus::Menu menu{TextOf(entry, "Title"), {}};
        if (items == nullptr || !ReadItems(*items, shared, &next, 0, &menu.items)) return std::nullopt;
        app.menus.push_back(std::move(menu));
    }
    return app;
}

const MenuItem* ItemAt(const AppMenus& app, std::size_t item) {
    for (const AppMenus::Menu& menu : app.menus)
        if (const MenuItem* const found = Find(menu.items, &item); found != nullptr) return found;
    return nullptr;
}

} // namespace Glassier::App
