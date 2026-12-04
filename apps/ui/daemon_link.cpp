#include "daemon_link.hpp"

#include <cstdio>
#include <cstdlib>

namespace pad2link::ui {

namespace {

using Clock = std::chrono::steady_clock;

// "x neutral,max,min,y neutral,max,min" (see the daemon's status).
std::optional<protocol::StickCalibration> stick(const ipc::Message& m, const char* key) {
    const auto text = ipc::get(m, key);
    if (!text) {
        return std::nullopt;
    }
    unsigned long v[6] = {};
    const char* p = text->c_str();
    for (int i = 0; i < 6; ++i) {
        char* end = nullptr;
        v[i] = std::strtoul(p, &end, 10);
        if (end == p || (i < 5 && *end != ',')) {
            return std::nullopt;
        }
        p = end + 1;
    }
    const auto u16 = [](unsigned long x) { return static_cast<std::uint16_t>(x); };
    protocol::StickCalibration c;
    c.x = {u16(v[0]), u16(v[1]), u16(v[2])};
    c.y = {u16(v[3]), u16(v[4]), u16(v[5])};
    return c.x.valid() && c.y.valid() ? std::optional(c) : std::nullopt;
}

// "x,y,z".
std::optional<std::array<float, 3>> triple(const ipc::Message& m, const char* key) {
    const auto text = ipc::get(m, key);
    if (!text) {
        return std::nullopt;
    }
    std::array<float, 3> v{};
    const char* p = text->c_str();
    for (std::size_t i = 0; i < 3; ++i) {
        char* end = nullptr;
        v[i] = std::strtof(p, &end);
        if (end == p || (i < 2 && *end != ',')) {
            return std::nullopt;
        }
        p = end + 1;
    }
    return v;
}

std::uint16_t raw_axis(const ipc::Message& m, const char* key) {
    const auto value = ipc::get(m, key);
    return value ? static_cast<std::uint16_t>(std::strtoul(value->c_str(), nullptr, 10)) : std::uint16_t{2048};
}

}  // namespace

DaemonLink::~DaemonLink() { stop(); }

void DaemonLink::start() {
    watcher_.start([this](const ipc::Message& event) {
        if (ipc::get(event, "event") != "input") {
            return;
        }
        InputSnapshot s;
        s.fresh = true;
        s.link = ipc::get(event, "link").value_or("");
        s.buttons = static_cast<std::uint32_t>(std::strtoul(ipc::get(event, "buttons").value_or("0").c_str(), nullptr, 16));
        s.lx = raw_axis(event, "lx");
        s.ly = raw_axis(event, "ly");
        s.rx = raw_axis(event, "rx");
        s.ry = raw_axis(event, "ry");
        s.hz = std::strtof(ipc::get(event, "hz").value_or("0").c_str(), nullptr);
        s.jitter_ms = std::strtof(ipc::get(event, "jitter_ms").value_or("0").c_str(), nullptr);
        s.gyro = triple(event, "gyro");
        s.accel = triple(event, "accel");
        std::lock_guard lock(mutex_);
        input_ = s;
        input_time_ = Clock::now();
    });
    status_thread_ = std::thread([this] { poll_status(); });
}

void DaemonLink::stop() {
    stopping_ = true;
    watcher_.stop();
    if (status_thread_.joinable()) {
        status_thread_.join();
    }
}

void DaemonLink::poll_status() {
    for (int tick = 0; !stopping_; ++tick) {
        send_pending();
        if (tick % 10 == 0) {  // once a second
            refresh();
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
    }
}

void DaemonLink::send_pending() {
    std::vector<ipc::Message> pending;
    {
        std::lock_guard lock(mutex_);
        pending.swap(pending_);
    }
    if (pending.empty()) {
        return;
    }
    bool changes = false;
    for (const auto& request : pending) {
        std::string error;
        (void)ipc::request(request, error, 1000);
        changes = changes || ipc::get(request, "command") != "motion";
    }
    if (changes) {
        refresh();  // what the daemon really has now
    }
}

void DaemonLink::refresh() {
    {
        std::string error;
        const auto reply = ipc::request({{"command", "status"}}, error, 1000);
        StatusSnapshot s;
        if (reply && ipc::get(*reply, "ok") == "1") {
            s.daemon = true;
            s.link = ipc::get(*reply, "link").value_or("none");
            s.host = ipc::get(*reply, "host").value_or("");
            s.pairing = ipc::get(*reply, "pairing").value_or("idle");
            s.fast_link = ipc::get(*reply, "fast_link").value_or("");
            s.fast_link_result = ipc::get(*reply, "fast_link_result").value_or("");
            s.update = ipc::get(*reply, "update").value_or("none");
            s.update_version = ipc::get(*reply, "update_version").value_or("");
            s.update_notes = ipc::get(*reply, "update_notes").value_or("");
            s.update_page = ipc::get(*reply, "update_page").value_or("");
            s.update_error = ipc::get(*reply, "update_error").value_or("");
            s.update_size = std::strtoull(ipc::get(*reply, "update_size").value_or("0").c_str(), nullptr, 10);
            s.update_progress = std::atoi(ipc::get(*reply, "update_progress").value_or("0").c_str());
            s.update_dismissed = ipc::get(*reply, "update_dismissed") == "1";
            s.state = ipc::get(*reply, "state").value_or("");
            if (const auto battery = ipc::get(*reply, "battery")) {
                s.battery = std::atoi(battery->c_str());
            }
            s.charging = ipc::get(*reply, "charging") == "1";
            s.jack = ipc::get(*reply, "jack").value_or("");
            s.audio_switched = ipc::get(*reply, "audio_switched") == "1";
            s.left_stick = stick(*reply, "stick_l");
            s.right_stick = stick(*reply, "stick_r");
            s.left_stick_source = ipc::get(*reply, "stick_l_source").value_or("");
            s.right_stick_source = ipc::get(*reply, "stick_r_source").value_or("");
            s.address = ipc::get(*reply, "address").value_or("");
            s.firmware = ipc::get(*reply, "firmware").value_or("");
            s.dsp = ipc::get(*reply, "dsp").value_or("");
            s.bt_patch = ipc::get(*reply, "bt_patch").value_or("");
            s.serial = ipc::get(*reply, "serial").value_or("");
            if (const auto type = ipc::get(*reply, "controller_type")) {
                s.controller_type = std::atoi(type->c_str());
            }
        }
        std::lock_guard lock(mutex_);
        status_ = s;
    }
    bool diagnostic = false;
    {
        std::lock_guard lock(mutex_);
        diagnostic = Clock::now() - diagnostic_wanted_ < std::chrono::milliseconds(1500);
    }
    if (diagnostic) {
        std::string error;
        auto reply = ipc::request({{"command", "diagnostic"}}, error, 1000);
        std::lock_guard lock(mutex_);
        diagnostic_ = reply && ipc::get(*reply, "ok") == "1" ? std::move(reply) : std::nullopt;
    }
    std::string error;
    const auto reply = ipc::request({{"command", "settings"}}, error, 1000);
    SettingsSnapshot s;
    if (reply && ipc::get(*reply, "ok") == "1") {
        s.known = true;
        s.auto_audio_switch = ipc::get(*reply, "auto_audio_switch") == "1";
        s.keep_headset_ready = ipc::get(*reply, "keep_headset_ready") == "1";
        s.start_with_windows = ipc::get(*reply, "start_with_windows") == "1";
        s.language = ipc::get(*reply, "language").value_or("auto");
        s.theme = ipc::get(*reply, "theme").value_or("auto");
        s.player = std::atoi(ipc::get(*reply, "player").value_or("1").c_str());
        s.auto_off = std::atoi(ipc::get(*reply, "auto_off").value_or("15").c_str());
        s.auto_update = ipc::get(*reply, "auto_update") == "1";
        s.check_updates = ipc::get(*reply, "check_updates").value_or("1") == "1";
    }
    std::lock_guard lock(mutex_);
    if (pending_.empty()) {  // a change waiting to be sent stays as shown
        settings_ = s;
    }
}

SettingsSnapshot DaemonLink::settings() const {
    std::lock_guard lock(mutex_);
    return settings_;
}

void DaemonLink::set_setting(const std::string& name, bool on) {
    std::lock_guard lock(mutex_);
    if (name == "auto_audio_switch") {
        settings_.auto_audio_switch = on;
    } else if (name == "keep_headset_ready") {
        settings_.keep_headset_ready = on;
    } else if (name == "start_with_windows") {
        settings_.start_with_windows = on;
    } else if (name == "auto_update") {
        settings_.auto_update = on;
    } else if (name == "check_updates") {
        settings_.check_updates = on;
    }
    pending_.push_back({{"command", "set"}, {"name", name}, {"value", on ? "1" : "0"}});
}

void DaemonLink::set_setting(const std::string& name, const std::string& value) {
    std::lock_guard lock(mutex_);
    if (name == "language") {
        settings_.language = value;
    } else if (name == "theme") {
        settings_.theme = value;
    } else if (name == "player") {
        settings_.player = std::atoi(value.c_str());
    } else if (name == "auto_off") {
        settings_.auto_off = std::atoi(value.c_str());
    }
    pending_.push_back({{"command", "set"}, {"name", name}, {"value", value}});
}

void DaemonLink::send(const std::string& command) {
    std::lock_guard lock(mutex_);
    pending_.push_back({{"command", command}});
}

void DaemonLink::want_motion() {
    std::lock_guard lock(mutex_);
    const auto now = Clock::now();
    if (now - motion_asked_ >= std::chrono::seconds(1)) {
        motion_asked_ = now;
        pending_.push_back({{"command", "motion"}});
    }
}

void DaemonLink::want_diagnostic() {
    std::lock_guard lock(mutex_);
    diagnostic_wanted_ = Clock::now();
}

std::optional<ipc::Message> DaemonLink::diagnostic() const {
    std::lock_guard lock(mutex_);
    return diagnostic_;
}

InputSnapshot DaemonLink::input() const {
    std::lock_guard lock(mutex_);
    InputSnapshot s = input_;
    s.fresh = s.fresh && Clock::now() - input_time_ < std::chrono::seconds(1);
    return s;
}

StatusSnapshot DaemonLink::status() const {
    std::lock_guard lock(mutex_);
    return status_;
}

}  // namespace pad2link::ui
