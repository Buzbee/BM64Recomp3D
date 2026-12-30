#ifndef __BM64_SAVE_STATES_HPP__
#define __BM64_SAVE_STATES_HPP__

namespace zelda64::save_states {
    void init();
    void poll();
    void set_enabled(bool enabled);
    void wait_for_writes();
}

#endif
