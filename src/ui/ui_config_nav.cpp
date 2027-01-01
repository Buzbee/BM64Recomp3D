// Up and Down in the settings menu. A tab's controls are taken as lines, top to bottom (the radios of one option, a
// slider, a button), from what is showing and enabled at the moment of the press, so a hidden slider or a greyed-out
// option is stepped over. Up from the first line goes to the tab bar, Down from the last line to the first, Down from
// the tab bar to the first line and Up from it to the last. The list follows the focus. Tabs whose panel holds no
// option rows (Controls, Mods) keep RmlUi's own navigation and the links ui_config.cpp and ui_mod_menu.cpp set.

#include <vector>

#include "RmlUi/Core.h"
#include "RmlUi/Core/Elements/ElementTabSet.h"

#include "ui_rml_hacks.hpp"
#include "zelda_config_nav.h"

namespace {
    bool usable(Rml::Element* element) {
        return RecompRml::CanFocusElement(element) == RecompRml::CanFocus::Yes && !element->HasAttribute("disabled");
    }

    // Lines of controls: neighbors with the same parent are one line.
    void collect(Rml::Element* element, std::vector<std::vector<Rml::Element*>>& lines) {
        if (RecompRml::CanFocusElement(element) == RecompRml::CanFocus::NoAndNoChildren) {
            return;
        }
        if (usable(element)) {
            if (lines.empty() || lines.back().front()->GetParentNode() != element->GetParentNode()) {
                lines.emplace_back();
            }
            lines.back().push_back(element);
            return;
        }
        for (int i = 0; i < element->GetNumChildren(); i++) {
            collect(element->GetChild(i), lines);
        }
    }

    // The control of a line the focus lands on: the chosen radio, else the first.
    Rml::Element* entry(const std::vector<Rml::Element*>& line) {
        for (Rml::Element* element : line) {
            if (element->HasAttribute("checked") && element->GetAttribute<Rml::String>("type", "") == "radio") {
                return element;
            }
        }
        return line.front();
    }

    void focus(Rml::Element* element) {
        element->Focus(true);
        Rml::Element* row = element->Closest(".config-option");
        (row != nullptr ? row : element)->ScrollIntoView(Rml::ScrollIntoViewOptions{
            Rml::ScrollAlignment::Nearest, Rml::ScrollAlignment::Nearest });
    }

    Rml::Element* child_by_tag(Rml::Element* parent, const char* tag) {
        for (int i = 0; i < parent->GetNumChildren(); i++) {
            if (parent->GetChild(i)->GetTagName() == tag) {
                return parent->GetChild(i);
            }
        }
        return nullptr;
    }
}

bool zelda64::config_nav_vertical(Rml::Element* tabset_element, Rml::Element* focused, bool down) {
    auto* tabset = static_cast<Rml::ElementTabSet*>(tabset_element);
    if (tabset == nullptr || focused == nullptr) {
        return false;
    }
    Rml::Element* tabs = child_by_tag(tabset, "tabs");
    Rml::Element* panels = child_by_tag(tabset, "panels");
    const int active = tabset->GetActiveTab();
    if (tabs == nullptr || panels == nullptr || active < 0 || active >= panels->GetNumChildren() || active >= tabs->GetNumChildren()) {
        return false;
    }
    Rml::Element* panel = panels->GetChild(active);
    if (panel->QuerySelector(".config-option") == nullptr) {
        return false;
    }

    bool on_tabs = false;
    bool in_panel = false;
    for (Rml::Element* element = focused; element != nullptr; element = element->GetParentNode()) {
        // An open dropdown's arrows choose in it.
        if (element->GetTagName() == "selectbox") {
            return false;
        }
        on_tabs = on_tabs || element == tabs;
        in_panel = in_panel || element == panel;
    }
    if (!on_tabs && !in_panel) {
        return false;
    }

    std::vector<std::vector<Rml::Element*>> lines;
    collect(panel, lines);
    if (lines.empty()) {
        return true;
    }

    if (on_tabs) {
        focus(entry(down ? lines.front() : lines.back()));
        return true;
    }

    size_t line = lines.size();
    for (size_t i = 0; i < lines.size() && line == lines.size(); i++) {
        for (Rml::Element* element : lines[i]) {
            if (element == focused) {
                line = i;
            }
        }
    }
    if (line == lines.size()) {
        focus(entry(lines.front()));
    }
    else if (down) {
        focus(entry(lines[line + 1 < lines.size() ? line + 1 : 0]));
    }
    else if (line > 0) {
        focus(entry(lines[line - 1]));
    }
    else {
        focus(tabs->GetChild(active));
    }
    return true;
}
