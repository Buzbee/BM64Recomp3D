#include "save_states.hpp"

#include <array>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <string>
#include <system_error>
#include <thread>
#include <utility>
#include <vector>

#include "librecomp/save_states.hpp"
#include "recomp_input.h"
#include "recomp_ui.h"
#include "ultramodern/save_states.hpp"
#include "ultramodern/ultramodern.hpp"
#include "zelda_config.h"

namespace {
    using clock = std::chrono::steady_clock;

    constexpr std::array<char, 8> file_magic{ 'B', 'M', '6', '4', 'S', 'T', 'A', 'T' };
    constexpr uint32_t file_version = 1;
    constexpr int slot_count = 9;
    constexpr auto give_up_after = std::chrono::seconds(5);
    constexpr size_t maximum_state_file_size = 32 * 1024 * 1024;
    enum class Request {
        None,
        Save,
        Load
    };

    struct ActionState {
        recomp::GameInput input;
        bool keyboard_was_down = false;
        bool controller_was_down = false;
        bool individual_was_down[2] = {};
    };

    std::atomic<bool> enabled{ false };
    std::atomic<Request> request{ Request::None };
    std::atomic<int> current_slot{ 1 };
    std::mutex notice_mutex;
    std::vector<std::string> pending_notices;
    std::atomic<int> writers_pending{ 0 };
    int request_slot = 1;
    clock::time_point requested_at;
    std::vector<uint8_t> load_state;
    std::string last_failure;
    std::array<ActionState, 3> actions{{
        { recomp::GameInput::SAVE_STATE },
        { recomp::GameInput::LOAD_STATE },
        { recomp::GameInput::NEXT_STATE_SLOT }
    }};

    std::filesystem::path state_folder() {
        return zelda64::get_app_folder_path() / "savestates";
    }

    std::filesystem::path slot_path(int slot) {
        return state_folder() / ("slot" + std::to_string(slot) + ".state");
    }

    void queue_notice(std::string text) {
        std::lock_guard lock{ notice_mutex };
        pending_notices.emplace_back(std::move(text));
    }

    void show_pending_notices() {
        std::vector<std::string> notices;
        {
            std::lock_guard lock{ notice_mutex };
            notices.swap(pending_notices);
        }
        for (const std::string& text : notices) {
            recompui::open_notification("Save States", text);
        }
    }

    bool is_controller_field(const recomp::InputField& field) {
        return field.input_type == static_cast<uint32_t>(recomp::InputType::ControllerDigital) ||
            field.input_type == static_cast<uint32_t>(recomp::InputType::ControllerAnalog);
    }

    bool is_keyboard_field(const recomp::InputField& field) {
        return field.input_type == static_cast<uint32_t>(recomp::InputType::Keyboard);
    }

    bool action_fires(ActionState& state) {
        bool keyboard_down = false;
        bool bound_controller[2] = {};
        bool controller_down[2] = {};
        for (size_t i = 0; i < recomp::bindings_per_input; i++) {
            const recomp::InputField& keyboard = recomp::get_input_binding(state.input, i, recomp::InputDevice::Keyboard);
            if (is_keyboard_field(keyboard)) {
                keyboard_down = keyboard_down || recomp::get_input_digital(keyboard);
            }

            const recomp::InputField& controller = recomp::get_input_binding(state.input, i, recomp::InputDevice::Controller);
            if (is_controller_field(controller)) {
                bound_controller[i] = true;
                controller_down[i] = recomp::get_input_digital(controller);
            }
        }

        const bool keyboard_pressed = keyboard_down && !state.keyboard_was_down;
        state.keyboard_was_down = keyboard_down;

        bool controller_pressed = false;
        if (bound_controller[0] && bound_controller[1]) {
            const bool both_down = controller_down[0] && controller_down[1];
            controller_pressed = both_down && !state.controller_was_down;
            state.controller_was_down = both_down;
            state.individual_was_down[0] = controller_down[0];
            state.individual_was_down[1] = controller_down[1];
        }
        else {
            for (size_t i = 0; i < recomp::bindings_per_input; i++) {
                if (bound_controller[i] && controller_down[i] && !state.individual_was_down[i]) {
                    controller_pressed = true;
                }
                state.individual_was_down[i] = bound_controller[i] && controller_down[i];
            }
            state.controller_was_down = false;
        }
        return keyboard_pressed || controller_pressed;
    }

    void append(std::vector<uint8_t>& out, const void* value, size_t size) {
        const auto* bytes = static_cast<const uint8_t*>(value);
        out.insert(out.end(), bytes, bytes + size);
    }

    template<typename T>
    bool read_value(const std::vector<uint8_t>& data, size_t& offset, T& out) {
        if (offset > data.size() || sizeof(T) > data.size() - offset) {
            return false;
        }
        std::memcpy(&out, data.data() + offset, sizeof(T));
        offset += sizeof(T);
        return true;
    }

    bool read_state_file(int slot, std::vector<uint8_t>& state, std::string& error) {
        std::ifstream file(slot_path(slot), std::ios::binary | std::ios::ate);
        if (!file) {
            error = "Save state slot " + std::to_string(slot) + " is empty";
            return false;
        }

        const std::streamoff length = file.tellg();
        if (length < 0 || static_cast<uint64_t>(length) > maximum_state_file_size) {
            error = "Save state slot " + std::to_string(slot) + " has an invalid size";
            return false;
        }
        std::vector<uint8_t> data(static_cast<size_t>(length));
        file.seekg(0);
        if (!data.empty() && !file.read(reinterpret_cast<char*>(data.data()), static_cast<std::streamsize>(data.size()))) {
            error = "Couldn't read save state slot " + std::to_string(slot);
            return false;
        }

        size_t offset = 0;
        std::array<char, file_magic.size()> magic{};
        uint32_t version = 0;
        uint32_t state_size = 0;
        if (!read_value(data, offset, magic) || magic != file_magic ||
            !read_value(data, offset, version) || version != file_version ||
            !read_value(data, offset, state_size) ||
            offset > data.size() || state_size != data.size() - offset) {
            error = "Save state slot " + std::to_string(slot) + " is damaged or from an unsupported version";
            return false;
        }

        state.assign(data.begin() + offset, data.end());
        if (!recomp::save_states::check_untrusted(state, error)) {
            error = "Save state slot " + std::to_string(slot) + " is invalid: " + error;
            return false;
        }
        return true;
    }

    void finish_request() {
        load_state.clear();
        ultramodern::save_states::set_safe_points_wanted(false);
        request = Request::None;
    }

    bool gave_up() {
        return clock::now() - requested_at >= give_up_after;
    }

    void write_state_file(int slot, std::vector<uint8_t> state) {
        std::vector<uint8_t> file_data;
        file_data.reserve(file_magic.size() + sizeof(file_version) + sizeof(uint32_t) + state.size());
        append(file_data, file_magic.data(), file_magic.size());
        append(file_data, &file_version, sizeof(file_version));
        const uint32_t state_size = static_cast<uint32_t>(state.size());
        append(file_data, &state_size, sizeof(state_size));
        append(file_data, state.data(), state.size());

        std::error_code error;
        const std::filesystem::path folder = state_folder();
        std::filesystem::create_directories(folder, error);
        if (error) {
            queue_notice("Couldn't create the save-state folder");
            return;
        }

        const std::filesystem::path path = slot_path(slot);
        std::filesystem::path temporary = path;
        temporary += ".new";
        {
            std::ofstream file(temporary, std::ios::binary | std::ios::trunc);
            if (!file || !file.write(reinterpret_cast<const char*>(file_data.data()), static_cast<std::streamsize>(file_data.size()))) {
                queue_notice("Couldn't write save state slot " + std::to_string(slot));
                return;
            }
        }
        std::filesystem::rename(temporary, path, error);
        if (error) {
            queue_notice("Couldn't replace save state slot " + std::to_string(slot));
            return;
        }
        queue_notice("Saved state to slot " + std::to_string(slot));
    }

    void start_request(Request new_request) {
        request_slot = current_slot.load();
        requested_at = clock::now();
        last_failure.clear();
        request = new_request;
        ultramodern::save_states::set_safe_points_wanted(true);
    }

    void request_save() {
        if (request.load() == Request::None) {
            start_request(Request::Save);
        }
    }

    void request_load() {
        if (request.load() != Request::None) {
            return;
        }
        std::vector<uint8_t> state;
        std::string error;
        if (!read_state_file(current_slot.load(), state, error)) {
            queue_notice(std::move(error));
            return;
        }
        load_state = std::move(state);
        start_request(Request::Load);
    }

    void on_safe_point(uint8_t* rdram) {
        const Request pending = request.load();
        if (pending == Request::None) {
            return;
        }
        if (!ultramodern::save_states::is_quiet()) {
            last_failure = "the game is busy";
        }
        else if (pending == Request::Save) {
            std::vector<uint8_t> state;
            std::string error;
            if (recomp::save_states::capture(rdram, state, error)) {
                writers_pending.fetch_add(1);
                try {
                    std::thread([slot = request_slot, state = std::move(state)]() mutable {
                        struct Completion {
                            ~Completion() {
                                writers_pending.fetch_sub(1);
                            }
                        } completion;
                        write_state_file(slot, std::move(state));
                    }).detach();
                }
                catch (const std::system_error&) {
                    writers_pending.fetch_sub(1);
                    queue_notice("Couldn't start writing save state slot " + std::to_string(request_slot));
                }
                finish_request();
                return;
            }
            last_failure = std::move(error);
        }
        else {
            std::string error;
            switch (recomp::save_states::restore(rdram, load_state, error)) {
            case recomp::save_states::LoadResult::Loaded:
                queue_notice("Loaded state from slot " + std::to_string(request_slot));
                finish_request();
                return;
            case recomp::save_states::LoadResult::NotNow:
                last_failure = std::move(error);
                break;
            case recomp::save_states::LoadResult::Invalid:
                queue_notice("Couldn't load slot " + std::to_string(request_slot) + ": " + error);
                finish_request();
                return;
            }
        }

        if (gave_up()) {
            queue_notice("Couldn't " + std::string(pending == Request::Save ? "save" : "load") +
                " slot " + std::to_string(request_slot) + ": " + last_failure);
            finish_request();
        }
    }
}

void zelda64::save_states::init() {
    ultramodern::save_states::set_safe_point_callback(on_safe_point);
}

void zelda64::save_states::set_enabled(bool value) {
    enabled = value;
}

void zelda64::save_states::poll() {
    show_pending_notices();
    const bool active = enabled.load() && ultramodern::is_game_started() && !recomp::game_input_disabled();
    const bool save_pressed = action_fires(actions[0]);
    const bool load_pressed = action_fires(actions[1]);
    const bool slot_pressed = action_fires(actions[2]);
    if (!active) {
        return;
    }
    if (slot_pressed) {
        current_slot = current_slot.load() % slot_count + 1;
        queue_notice("Save state slot " + std::to_string(current_slot.load()));
    }
    if (save_pressed) {
        request_save();
    }
    if (load_pressed) {
        request_load();
    }
}

void zelda64::save_states::wait_for_writes() {
    using namespace std::chrono_literals;
    while (writers_pending.load() != 0) {
        std::this_thread::sleep_for(10ms);
    }
}
