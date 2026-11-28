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
    while (!stopping_) {
        std::string error;
        const auto reply = ipc::request({{"command", "status"}}, error, 1000);
        StatusSnapshot s;
        if (reply && ipc::get(*reply, "ok") == "1") {
            s.daemon = true;
            s.link = ipc::get(*reply, "link").value_or("none");
            s.state = ipc::get(*reply, "state").value_or("");
            if (const auto battery = ipc::get(*reply, "battery")) {
                s.battery = std::atoi(battery->c_str());
            }
            s.charging = ipc::get(*reply, "charging") == "1";
            s.jack = ipc::get(*reply, "jack").value_or("");
            s.left_stick = stick(*reply, "stick_l");
            s.right_stick = stick(*reply, "stick_r");
        }
        {
            std::lock_guard lock(mutex_);
            status_ = s;
        }
        for (int i = 0; i < 10 && !stopping_; ++i) {
            std::this_thread::sleep_for(std::chrono::milliseconds(100));
        }
    }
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
