#include "ctrlboard/io/KicadImport.h"

#include <cctype>
#include <cstdlib>
#include <stdexcept>
#include <vector>

namespace ctrlboard::io {
namespace {

using namespace ctrlboard::core;

// A node of an S-expression: an atom (text) or a list.
struct Node {
    bool isList = false;
    std::string text;
    std::vector<Node> items;

    const std::string& head() const {
        static const std::string empty;
        return isList && !items.empty() && !items[0].isList ? items[0].text : empty;
    }
    const Node* child(const std::string& name) const {
        for (const Node& item : items) {
            if (item.head() == name) {
                return &item;
            }
        }
        return nullptr;
    }
    // The n-th value after the head, as text ("" when missing).
    const std::string& value(std::size_t n) const {
        static const std::string empty;
        return n + 1 < items.size() && !items[n + 1].isList ? items[n + 1].text : empty;
    }
    double number(std::size_t n) const { return std::strtod(value(n).c_str(), nullptr); }
};

class Parser {
public:
    explicit Parser(const std::string& text) : m_text(text) {}

    Node parse() {
        skipSpace();
        if (m_at >= m_text.size() || m_text[m_at] != '(') {
            throw std::runtime_error("This is not a KiCad footprint");
        }
        return list();
    }

private:
    void skipSpace() {
        while (m_at < m_text.size() && std::isspace(static_cast<unsigned char>(m_text[m_at]))) {
            ++m_at;
        }
    }

    Node list() {
        Node node;
        node.isList = true;
        ++m_at;  // (
        for (;;) {
            skipSpace();
            if (m_at >= m_text.size()) {
                throw std::runtime_error("The KiCad footprint ends too early");
            }
            const char c = m_text[m_at];
            if (c == ')') {
                ++m_at;
                return node;
            }
            if (c == '(') {
                node.items.push_back(list());
            } else {
                node.items.push_back(atom());
            }
        }
    }

    Node atom() {
        Node node;
        if (m_text[m_at] == '"') {
            ++m_at;
            while (m_at < m_text.size() && m_text[m_at] != '"') {
                if (m_text[m_at] == '\\' && m_at + 1 < m_text.size()) {
                    ++m_at;
                }
                node.text += m_text[m_at++];
            }
            ++m_at;  // closing quote
        } else {
            while (m_at < m_text.size() && !std::isspace(static_cast<unsigned char>(m_text[m_at])) &&
                   m_text[m_at] != '(' && m_text[m_at] != ')') {
                node.text += m_text[m_at++];
            }
        }
        return node;
    }

    const std::string& m_text;
    std::size_t m_at = 0;
};

}  // namespace

Footprint importKicadFootprint(const std::string& text) {
    const Node root = Parser(text).parse();
    if (root.head() != "footprint" && root.head() != "module") {
        throw std::runtime_error("This is not a KiCad footprint");
    }
    Footprint footprint;
    footprint.name = root.value(0);

    for (const Node& item : root.items) {
        if (item.head() != "pad") {
            continue;
        }
        Pad pad;
        pad.name = item.value(0);
        const std::string& type = item.value(1);
        const std::string& shape = item.value(2);

        bool back = false;
        if (const Node* layers = item.child("layers")) {
            for (std::size_t i = 1; i < layers->items.size(); ++i) {
                back = back || layers->items[i].text == "B.Cu";
            }
        }
        if (type == "thru_hole") {
            pad.type = PadType::ThroughHole;
        } else if (type == "np_thru_hole") {
            pad.type = PadType::Mechanical;
        } else {
            pad.type = PadType::Smd;
            if (back) {
                // A surface-mount pad on the far side of its own footprint
                // (an edge connector, for one) has no place in this model yet.
                continue;
            }
        }
        pad.shape = shape == "circle" ? PadShape::Circle : shape == "oval" ? PadShape::Oval : PadShape::Rect;

        if (const Node* at = item.child("at")) {
            // KiCad's Y axis points down, ctrlBOARD's points up.
            pad.offset = {fromMm(at->number(0)), -fromMm(at->number(1))};
            pad.rotation = at->number(2);
        }
        if (const Node* size = item.child("size")) {
            pad.width = fromMm(size->number(0));
            pad.height = fromMm(size->number(1));
        }
        if (const Node* drill = item.child("drill")) {
            // (drill 0.8) or (drill oval 0.8 1.2): the first number is used.
            pad.drill = fromMm(drill->value(0) == "oval" ? drill->number(1) : drill->number(0));
        }
        if (pad.width <= 0 || pad.height <= 0) {
            continue;
        }
        footprint.pads.push_back(pad);
    }
    return footprint;
}

}  // namespace ctrlboard::io
