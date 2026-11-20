// UsbTransport: HID (interface 0) for input reports and rumble, WinUSB (interface 1) for
// commands. Commands are synchronous and serialised; input reports are read by a dedicated
// thread with overlapped I/O so that each report reaches the handler as soon as it arrives.
#include <windows.h>

#include <hidsdi.h>
#include <winusb.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cstdint>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include "pad2link/protocol/report.hpp"
#include "pad2link/protocol/rumble.hpp"
#include "pad2link/transport/setup.hpp"
#include "pad2link/usb_win/usb_transport.hpp"
#include "win_error.hpp"

namespace pad2link::usb_win {

namespace {

namespace proto = pad2link::protocol;

constexpr ULONG kBulkPacketSize = 64;
constexpr ULONG kContinuationTimeoutMs = 30;  // a response of exactly 64 bytes has no short packet
constexpr DWORD kHidWriteTimeoutMs = 100;
constexpr int kStaleResponsesToSkip = 4;

class UsbTransport final : public transport::Transport {
public:
    UsbTransport(UsbControllerPaths paths, HANDLE hid, USHORT input_length, USHORT output_length)
        : paths_(std::move(paths)),
          hid_(hid),
          input_length_(input_length),
          output_length_(output_length),
          stop_event_(CreateEventW(nullptr, TRUE, FALSE, nullptr)),
          write_event_(CreateEventW(nullptr, TRUE, FALSE, nullptr)) {}

    ~UsbTransport() override {
        stop();
        release_commands();
        CloseHandle(write_event_);
        CloseHandle(stop_event_);
        CloseHandle(hid_);
    }

    UsbTransport(const UsbTransport&) = delete;
    UsbTransport& operator=(const UsbTransport&) = delete;

    proto::Transport kind() const noexcept override { return proto::Transport::Usb; }

    bool acquire_commands() override {
        std::lock_guard lock(command_mutex_);
        if (winusb_ != nullptr) {
            return true;
        }
        if (paths_.winusb_path.empty()) {
            set_error("the WinUSB interface (MI_01) is not exposed by Windows");
            return false;
        }
        // WinUSB requires FILE_FLAG_OVERLAPPED even for synchronous calls. The interface is
        // exclusive: if Steam holds it, CreateFile fails with ERROR_ACCESS_DENIED.
        HANDLE file = CreateFileW(paths_.winusb_path.c_str(), GENERIC_READ | GENERIC_WRITE,
                                  FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING,
                                  FILE_ATTRIBUTE_NORMAL | FILE_FLAG_OVERLAPPED, nullptr);
        if (file == INVALID_HANDLE_VALUE) {
            const DWORD code = GetLastError();
            set_error(code == ERROR_ACCESS_DENIED
                          ? win_error("command interface busy, probably held by Steam", code)
                          : win_error("cannot open the command interface", code));
            return false;
        }
        WINUSB_INTERFACE_HANDLE handle = nullptr;
        if (!WinUsb_Initialize(file, &handle)) {
            set_error(win_error("WinUsb_Initialize failed", GetLastError()));
            CloseHandle(file);
            return false;
        }
        UCHAR pipe_in = 0;
        UCHAR pipe_out = 0;
        USB_INTERFACE_DESCRIPTOR descriptor{};
        if (WinUsb_QueryInterfaceSettings(handle, 0, &descriptor)) {
            for (UCHAR i = 0; i < descriptor.bNumEndpoints; ++i) {
                WINUSB_PIPE_INFORMATION pipe{};
                if (WinUsb_QueryPipe(handle, 0, i, &pipe) && pipe.PipeType == UsbdPipeTypeBulk) {
                    (USB_ENDPOINT_DIRECTION_IN(pipe.PipeId) ? pipe_in : pipe_out) = pipe.PipeId;
                }
            }
        }
        if (pipe_in == 0 || pipe_out == 0) {
            set_error("the command interface has no bulk IN/OUT endpoint pair");
            WinUsb_Free(handle);
            CloseHandle(file);
            return false;
        }
        WinUsb_FlushPipe(handle, pipe_in);  // drop responses left by a previous owner
        winusb_file_ = file;
        winusb_ = handle;
        pipe_in_ = pipe_in;
        pipe_out_ = pipe_out;
        return true;
    }

    void release_commands() override {
        std::lock_guard lock(command_mutex_);
        if (winusb_ != nullptr) {
            WinUsb_Free(winusb_);
            CloseHandle(winusb_file_);
            winusb_ = nullptr;
            winusb_file_ = INVALID_HANDLE_VALUE;
        }
    }

    bool has_commands() const noexcept override {
        std::lock_guard lock(command_mutex_);
        return winusb_ != nullptr;
    }

    std::optional<std::vector<std::uint8_t>> command(proto::ByteSpan request, unsigned timeout_ms) override {
        std::lock_guard lock(command_mutex_);
        if (winusb_ == nullptr) {
            set_error("no command access (call acquire_commands first)");
            return std::nullopt;
        }
        std::vector<UCHAR> buffer(request.begin(), request.end());
        ULONG written = 0;
        set_pipe_timeout(pipe_out_, timeout_ms);
        if (!WinUsb_WritePipe(winusb_, pipe_out_, buffer.data(), static_cast<ULONG>(buffer.size()), &written,
                              nullptr) ||
            written != buffer.size()) {
            set_error(win_error("command write failed", GetLastError()));
            return std::nullopt;
        }
        for (int attempt = 0; attempt <= kStaleResponsesToSkip; ++attempt) {
            auto response = read_response(timeout_ms);
            if (!response) {
                return std::nullopt;
            }
            if (transport::is_response_to(*response, request)) {
                return response;
            }
        }
        set_error("no matching response");
        return std::nullopt;
    }

    bool rumble(const proto::HdRumble& left, const proto::HdRumble& right) override {
        std::vector<std::uint8_t> report(std::max<std::size_t>(output_length_, proto::kRumbleReportSizeUsb), 0);
        std::lock_guard lock(hid_write_mutex_);
        const auto size = proto::build_pro_rumble_report(report, proto::Framing::WithReportId, rumble_sequence_, left,
                                                         right);
        rumble_sequence_ = static_cast<std::uint8_t>((rumble_sequence_ + 1) & 0x0F);
        if (size == 0) {
            return false;
        }
        report.resize(output_length_);  // HID writes must be exactly OutputReportByteLength
        return write_hid(report);
    }

    bool rumble_report(proto::ByteSpan usb_report) override {
        std::vector<std::uint8_t> report(usb_report.begin(), usb_report.end());
        report.resize(output_length_, 0);  // HID writes must be exactly OutputReportByteLength
        if (report.empty() || report[0] != proto::report_id::kRumbleOutput) {
            set_error("not a rumble output report");
            return false;
        }
        std::lock_guard lock(hid_write_mutex_);
        return write_hid(report);
    }

    bool switch_input_report(std::uint8_t report_id) override {
        return transport::select_input_report(*this, report_id);
    }

    bool start(transport::ReportHandler handler) override {
        if (reader_.joinable()) {
            return false;
        }
        handler_ = std::move(handler);
        ResetEvent(stop_event_);
        reader_ = std::thread([this] { read_loop(); });
        return true;
    }

    void stop() override {
        if (reader_.joinable()) {
            SetEvent(stop_event_);
            reader_.join();
        }
    }

    bool connected() const noexcept override { return connected_.load(); }

    std::string last_error() const override {
        std::lock_guard lock(error_mutex_);
        return error_;
    }

private:
    void set_error(std::string message) {
        std::lock_guard lock(error_mutex_);
        error_ = std::move(message);
    }

    void set_pipe_timeout(UCHAR pipe, ULONG milliseconds) {
        WinUsb_SetPipePolicy(winusb_, pipe, PIPE_TRANSFER_TIMEOUT, sizeof(milliseconds), &milliseconds);
    }

    // Reads 64-byte packets until a short one, like SDL. Caller holds command_mutex_.
    std::optional<std::vector<std::uint8_t>> read_response(unsigned timeout_ms) {
        std::vector<std::uint8_t> response;
        std::array<UCHAR, kBulkPacketSize> packet{};
        set_pipe_timeout(pipe_in_, timeout_ms);
        for (;;) {
            ULONG received = 0;
            if (!WinUsb_ReadPipe(winusb_, pipe_in_, packet.data(), kBulkPacketSize, &received, nullptr)) {
                const DWORD code = GetLastError();
                if (code == ERROR_SEM_TIMEOUT && !response.empty()) {
                    break;  // the previous packet was exactly 64 bytes and ended the response
                }
                set_error(win_error(code == ERROR_SEM_TIMEOUT ? "command timed out" : "command read failed", code));
                return std::nullopt;
            }
            response.insert(response.end(), packet.begin(), packet.begin() + received);
            if (received < kBulkPacketSize) {
                break;
            }
            set_pipe_timeout(pipe_in_, kContinuationTimeoutMs);
        }
        return response;
    }

    bool write_hid(std::vector<std::uint8_t>& report) {
        OVERLAPPED overlapped{};
        overlapped.hEvent = write_event_;
        ResetEvent(write_event_);
        DWORD written = 0;
        if (!WriteFile(hid_, report.data(), static_cast<DWORD>(report.size()), nullptr, &overlapped)) {
            const DWORD code = GetLastError();
            if (code != ERROR_IO_PENDING) {
                set_error(win_error("HID output report write failed", code));
                return false;
            }
            if (WaitForSingleObject(write_event_, kHidWriteTimeoutMs) != WAIT_OBJECT_0) {
                CancelIoEx(hid_, &overlapped);
                GetOverlappedResult(hid_, &overlapped, &written, TRUE);
                set_error("HID output report write timed out");
                return false;
            }
        }
        if (!GetOverlappedResult(hid_, &overlapped, &written, FALSE)) {
            set_error(win_error("HID output report write failed", GetLastError()));
            return false;
        }
        return true;
    }

    void read_loop() {
        SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_ABOVE_NORMAL);
        HANDLE read_event = CreateEventW(nullptr, TRUE, FALSE, nullptr);
        std::vector<std::uint8_t> buffer(input_length_);
        for (;;) {
            OVERLAPPED overlapped{};
            overlapped.hEvent = read_event;
            ResetEvent(read_event);
            if (!ReadFile(hid_, buffer.data(), input_length_, nullptr, &overlapped) &&
                GetLastError() != ERROR_IO_PENDING) {
                mark_disconnected(GetLastError());
                break;
            }
            const HANDLE waits[2] = {read_event, stop_event_};
            const DWORD woken = WaitForMultipleObjects(2, waits, FALSE, INFINITE);
            const auto received_at = transport::Clock::now();
            DWORD length = 0;
            if (woken != WAIT_OBJECT_0) {
                CancelIoEx(hid_, &overlapped);
                GetOverlappedResult(hid_, &overlapped, &length, TRUE);
                break;
            }
            if (!GetOverlappedResult(hid_, &overlapped, &length, FALSE)) {
                mark_disconnected(GetLastError());
                break;
            }
            if (length != 0 && handler_) {
                handler_(transport::InputReport{proto::ByteSpan(buffer.data(), length), received_at});
            }
        }
        CloseHandle(read_event);
    }

    void mark_disconnected(DWORD code) {
        connected_ = false;
        set_error(win_error("controller disconnected", code));
    }

    UsbControllerPaths paths_;
    HANDLE hid_;
    USHORT input_length_;
    USHORT output_length_;
    HANDLE stop_event_;
    HANDLE write_event_;

    mutable std::mutex command_mutex_;
    HANDLE winusb_file_ = INVALID_HANDLE_VALUE;
    WINUSB_INTERFACE_HANDLE winusb_ = nullptr;
    UCHAR pipe_in_ = 0;
    UCHAR pipe_out_ = 0;

    std::mutex hid_write_mutex_;
    std::uint8_t rumble_sequence_ = 0;

    std::thread reader_;
    transport::ReportHandler handler_;
    std::atomic<bool> connected_{true};

    mutable std::mutex error_mutex_;
    std::string error_;
};

}  // namespace

std::unique_ptr<transport::Transport> open_usb_transport(const UsbControllerPaths& paths, std::string& error) {
    // Shared read/write: Steam and the HID stack keep reading the same interface.
    HANDLE hid = CreateFileW(paths.hid_path.c_str(), GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE,
                             nullptr, OPEN_EXISTING, FILE_FLAG_OVERLAPPED, nullptr);
    if (hid == INVALID_HANDLE_VALUE) {
        error = win_error("cannot open the HID interface", GetLastError());
        return nullptr;
    }
    PHIDP_PREPARSED_DATA preparsed = nullptr;
    HIDP_CAPS caps{};
    if (!HidD_GetPreparsedData(hid, &preparsed) || HidP_GetCaps(preparsed, &caps) != HIDP_STATUS_SUCCESS) {
        error = win_error("cannot read the HID capabilities", GetLastError());
        if (preparsed != nullptr) {
            HidD_FreePreparsedData(preparsed);
        }
        CloseHandle(hid);
        return nullptr;
    }
    HidD_FreePreparsedData(preparsed);
    if (caps.InputReportByteLength == 0 || caps.OutputReportByteLength < proto::kRumbleReportMinSize) {
        error = "unexpected HID report sizes";
        CloseHandle(hid);
        return nullptr;
    }
    return std::make_unique<UsbTransport>(paths, hid, caps.InputReportByteLength, caps.OutputReportByteLength);
}

}  // namespace pad2link::usb_win
