#include "pad2link/ipc/message.hpp"

namespace pad2link::ipc {

namespace {

std::string escape(std::string_view value) {
    std::string out;
    out.reserve(value.size());
    for (const char c : value) {
        switch (c) {
            case '\\':
                out += "\\\\";
                break;
            case '\n':
                out += "\\n";
                break;
            case '\r':
                out += "\\r";
                break;
            default:
                out += c;
        }
    }
    return out;
}

std::string unescape(std::string_view value) {
    std::string out;
    out.reserve(value.size());
    for (std::size_t i = 0; i < value.size(); ++i) {
        if (value[i] == '\\' && i + 1 < value.size()) {
            const char next = value[++i];
            out += next == 'n' ? '\n' : next == 'r' ? '\r' : next;
        } else {
            out += value[i];
        }
    }
    return out;
}

}  // namespace

std::string pipe_name(unsigned long session_id) { return "\\\\.\\pipe\\Pad2Link." + std::to_string(session_id); }

std::string encode(const Message& message) {
    std::string out;
    for (const auto& [key, value] : message) {
        out += key;
        out += '=';
        out += escape(value);
        out += '\n';
    }
    out += '\n';
    return out;
}

std::optional<std::string> get(const Message& message, std::string_view key) {
    for (const auto& [k, v] : message) {
        if (k == key) {
            return v;
        }
    }
    return std::nullopt;
}

void Decoder::feed(std::string_view bytes) { buffer_.append(bytes); }

std::optional<Message> Decoder::next() {
    const auto end = buffer_.find("\n\n");
    if (end == std::string::npos) {
        return std::nullopt;
    }
    Message message;
    std::size_t start = 0;
    while (start < end + 1) {
        const auto line_end = buffer_.find('\n', start);
        const std::string_view line(buffer_.data() + start, line_end - start);
        if (const auto equal = line.find('='); equal != std::string_view::npos) {
            message.emplace_back(std::string(line.substr(0, equal)), unescape(line.substr(equal + 1)));
        }
        start = line_end + 1;
    }
    buffer_.erase(0, end + 2);
    return message;
}

}  // namespace pad2link::ipc
