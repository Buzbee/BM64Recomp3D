#ifndef __ZELDA_CONFIG_NAV_H__
#define __ZELDA_CONFIG_NAV_H__

namespace Rml {
    class Element;
}

namespace zelda64 {
    // Moves the focus up or down the settings menu from a controller's or keyboard's arrow. Returns false when the move
    // isn't this function's (nothing moved: the caller lets RmlUi navigate).
    bool config_nav_vertical(Rml::Element* tabset, Rml::Element* focused, bool down);
}

#endif
