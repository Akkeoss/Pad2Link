// Transport subcommands of pad2link-cli (Windows only).
#pragma once

namespace pad2link::cli {

int cmd_dump_usb(int argc, char** argv);
int cmd_dump_ble(int argc, char** argv);
int cmd_pair_ble(int argc, char** argv);
int cmd_links_ble(int argc, char** argv);
int cmd_scan_ble(int argc, char** argv);
int cmd_gatt_ble(int argc, char** argv);
int cmd_mic_ble(int argc, char** argv);
int cmd_notify_ble(int argc, char** argv);
int cmd_headset_probe(int argc, char** argv);
int cmd_flash_read(int argc, char** argv);
int cmd_report_scan(int argc, char** argv);
int cmd_info(int argc, char** argv);
int cmd_watch_usb(int argc, char** argv);

}  // namespace pad2link::cli
