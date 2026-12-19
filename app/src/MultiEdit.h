#pragma once

// Several parts edited at once in the panel of properties, as KiCad's properties of a multiple selection:
// what all of them share is shown, what differs is left blank, and only what is changed is written to all.

#include <map>
#include <optional>
#include <set>
#include <string>
#include <vector>

namespace multiedit {

struct Shared {
    std::optional<std::string> value;            // empty: the values differ
    std::optional<std::string> footprint;        // the same, for a footprint shared by all (schematic only)
    std::optional<bool> doNotPlace;              // empty: some are placed, some not
    std::map<std::string, std::string> fields;   // the fields every part has, with their content ("" when it differs)
    std::set<std::string> mixed;                 // of those, the fields whose content differs
};

// What the parts share. Item has value, doNotPlace and fields; footprint is read through `footprintOf`.
template <class Item, class Footprint>
Shared shared(const std::vector<const Item*>& items, Footprint footprintOf) {
    Shared out;
    if (items.empty()) return out;
    out.value = items.front()->value;
    out.footprint = footprintOf(*items.front());
    out.doNotPlace = items.front()->doNotPlace;
    out.fields = items.front()->fields;
    for (const Item* item : items) {
        if (out.value && *out.value != item->value) out.value.reset();
        if (out.footprint && *out.footprint != footprintOf(*item)) out.footprint.reset();
        if (out.doNotPlace && *out.doNotPlace != item->doNotPlace) out.doNotPlace.reset();
        for (auto it = out.fields.begin(); it != out.fields.end();) {
            const auto own = item->fields.find(it->first);
            if (own == item->fields.end()) {
                it = out.fields.erase(it);  // not on every part: not shown
                continue;
            }
            if (own->second != it->second && !out.mixed.count(it->first)) {
                out.mixed.insert(it->first);
                it->second.clear();
            }
            ++it;
        }
    }
    return out;
}

// What the panel holds now. An empty entry of something that differed means "leave each as it is".
struct Typed {
    std::string value;
    std::string footprint;
    std::optional<bool> doNotPlace;              // empty: left as each is
    std::map<std::string, std::string> fields;   // rows with a name; an empty content clears that field
};

// Writes what was changed against `before` into the item. True when the item changed.
template <class Item, class SetFootprint>
bool apply(Item& item, const Shared& before, const Typed& now, SetFootprint setFootprint) {
    bool changed = false;
    if ((before.value ? *before.value != now.value : !now.value.empty()) && item.value != now.value) {
        item.value = now.value;
        changed = true;
    }
    if ((before.footprint ? *before.footprint != now.footprint : !now.footprint.empty()) && !now.footprint.empty()) {
        changed = setFootprint(item, now.footprint) || changed;
    }
    if (now.doNotPlace && (!before.doNotPlace || *before.doNotPlace != *now.doNotPlace) && item.doNotPlace != *now.doNotPlace) {
        item.doNotPlace = *now.doNotPlace;
        changed = true;
    }
    for (const auto& [key, content] : now.fields) {
        const auto was = before.fields.find(key);
        const bool differed = was != before.fields.end() && before.mixed.count(key);
        if (was != before.fields.end() && (differed ? content.empty() : was->second == content)) continue;  // untouched
        if (content.empty()) {
            changed = item.fields.erase(key) > 0 || changed;
        } else if (item.fields[key] != content) {
            item.fields[key] = content;
            changed = true;
        }
    }
    // A shared field whose row was emptied of its name or removed: taken off all.
    for (const auto& [key, content] : before.fields) {
        if (!now.fields.count(key) && !before.mixed.count(key)) changed = item.fields.erase(key) > 0 || changed;
    }
    return changed;
}

}  // namespace multiedit
