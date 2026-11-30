#pragma once

#include "plan_data.h"

#include <cstddef>
#include <cstdint>

struct WifiNetworkView {
    char ssid[33];
    int8_t rssi;
    bool secure;
};

enum class WifiKeyboardPage {
    Lower,
    Upper,
    Symbols,
};

// Content blocks of a week, cycled with the OK button. One block per page so
// nothing ever needs scrolling (the device has no touch screen).
enum class PlanSection {
    Skeleton = 0,  // 骨架（主视图）
    Var1, Var2, Var3,   // 三个变体
    ExL1, ExL2, ExL3,   // 例句 L1/L2/L3
    Days,          // 七天节奏
    Check,         // 三查定额
    Count,
};

enum class PlanSettingsPage {
    Menu,
    SleepTimer,
    Display,
    WifiMenu,
    SavedWifi,
    WifiAction,
    WifiDeleteConfirm,
};

bool plan_ui_init();

// Renders one section of one week. week_index is 0-based; current_week is the
// 1-based week computed from the real date, or -1 when the clock has never
// been synced; weekday is 0=Monday .. 6=Sunday, or -1 when unknown.
void plan_ui_show(std::size_t week_index, PlanSection section,
                  int current_week, int weekday);

void plan_ui_set_network(bool connected, const char *detail);

// Wi-Fi provisioning / management pages (unchanged from the radio project).
void plan_ui_show_config(const char *ssid, const char *url);
void plan_ui_show_wifi_list(const WifiNetworkView *networks, std::size_t count,
                            std::size_t selected, bool scanning,
                            const char *setup_ap_ssid, bool can_cancel = false);
void plan_ui_show_wifi_keyboard(const char *ssid, std::size_t password_length,
                                WifiKeyboardPage page, std::size_t selected,
                                const char *status = nullptr);
void plan_ui_show_wifi_connecting(const char *ssid, const char *detail);
const char *plan_ui_wifi_key(WifiKeyboardPage page, std::size_t index);
std::size_t plan_ui_wifi_key_count(WifiKeyboardPage page);
void plan_ui_show_settings(PlanSettingsPage page, std::size_t selected);
void plan_ui_show_saved_wifi(const char *const *ssids, std::size_t count,
                             std::size_t selected);
void plan_ui_show_wifi_action(const char *ssid, std::size_t selected);
void plan_ui_show_wifi_delete_confirm(const char *ssid, std::size_t selected);
