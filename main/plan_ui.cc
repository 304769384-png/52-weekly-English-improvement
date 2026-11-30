#include "plan_ui.h"

#include "pod_font.h"
#include "radio_display_settings.h"
#include "radio_sleep_timer.h"
#include "bsp_battery.h"
#include "bsp_display.h"
#include "esp_log.h"
#include "lvgl.h"

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>

namespace {

constexpr uint32_t kBackground = 0x071017;
constexpr uint32_t kPanel = 0x0E1B26;
constexpr uint32_t kPanelSoft = 0x12242F;
constexpr uint32_t kGrid = 0x1D2F3D;
constexpr uint32_t kMuted = 0x5E7182;
constexpr uint32_t kText = 0xE9F1F8;
constexpr uint32_t kAmber = 0xF2B23E;
constexpr uint32_t kAmberSoft = 0x7F5A29;
constexpr uint32_t kGreen = 0x4ED39A;
constexpr uint32_t kRed = 0xFF5D62;

// Phase colors mirror the HTML plan: P1 green, P2 blue, P3 brown, P4 purple.
constexpr uint32_t kPhaseColor[4] = {0x3D7A5A, 0x2F6690, 0x8A5A2B, 0x6A4C93};

constexpr const char *kSectionNames[] = {
    "骨架", "变体 1", "变体 2", "变体 3",
    "例句 L1", "例句 L2", "例句 L3", "七天", "三查",
};
constexpr unsigned kSectionCount =
    static_cast<unsigned>(PlanSection::Count);

constexpr std::size_t kWifiVisibleRows = 6;
constexpr std::size_t kWifiMaxKeys = 34;

// 240x320 layout budget: header ends at y=56, context at 58..112,
// content at 116..292, divider 296, one-line hint 301..320.
constexpr int kContentTop = 116;
constexpr int kContentTopNoProgress = 104;
constexpr int kContentBottom = 292;

enum class Page {
    Plan,
    Settings,
    Config,
    WifiList,
    WifiKeyboard,
    WifiConnecting,
};

constexpr const char *kLowerKeys[] = {
    "a", "b", "c", "d", "e", "f", "g", "h", "i", "j", "k", "l",
    "m", "n", "o", "p", "q", "r", "s", "t", "u", "v", "w", "x",
    "y", "z", "ABC", "123", " ", "-", "_", ".", "<", "GO",
};

constexpr const char *kUpperKeys[] = {
    "A", "B", "C", "D", "E", "F", "G", "H", "I", "J", "K", "L",
    "M", "N", "O", "P", "Q", "R", "S", "T", "U", "V", "W", "X",
    "Y", "Z", "abc", "123", " ", "-", "_", ".", "<", "GO",
};

constexpr const char *kSymbolKeys[] = {
    "0", "1", "2", "3", "4", "5", "6", "7", "8", "9", "@", "-",
    "_", ".", "!", "?", ",", "'", ":", ";", "(", ")", "/", "&",
    "+", "=", "abc", "ABC", " ", "~", "*", "#", "<", "GO",
};

lv_obj_t *s_screen;
lv_font_t s_ui_font;
lv_obj_t *s_clock;
lv_obj_t *s_battery;
lv_obj_t *s_sleep_timer;
lv_obj_t *s_wifi_bars[3];
lv_obj_t *s_settings_rows[8];
lv_obj_t *s_settings_labels[8];
lv_obj_t *s_pair_dot;
lv_obj_t *s_wifi_state;
lv_obj_t *s_wifi_list_hint;
lv_obj_t *s_wifi_row_box[kWifiVisibleRows];
lv_obj_t *s_wifi_row_ssid[kWifiVisibleRows];
lv_obj_t *s_wifi_row_info[kWifiVisibleRows];
lv_obj_t *s_wifi_keyboard_network;
lv_obj_t *s_wifi_password_mask;
lv_obj_t *s_wifi_keyboard_status;
lv_obj_t *s_wifi_key_box[kWifiMaxKeys];
lv_obj_t *s_wifi_key_label[kWifiMaxKeys];

Page s_page = Page::Plan;
bool s_network_connected;
PlanSettingsPage s_settings_page = PlanSettingsPage::Menu;
std::size_t s_settings_selected;
std::size_t s_settings_row_count;
char s_network_detail[64] = "";
uint8_t s_animation;
uint32_t s_battery_ticks;
uint32_t s_last_sleep_seconds = UINT32_MAX;

// Current plan view state (owned by main, mirrored here for redraws).
std::size_t s_week_index;
PlanSection s_section = PlanSection::Skeleton;
int s_current_week = -1;   // -1 unknown, 0 not started, 53 finished
int s_weekday = -1;        // 0=Mon .. 6=Sun, -1 unknown

lv_obj_t *make_box(lv_obj_t *parent, int x, int y, int width, int height,
                   uint32_t color, int radius = 0) {
    lv_obj_t *object = lv_obj_create(parent);
    lv_obj_remove_style_all(object);
    lv_obj_set_pos(object, x, y);
    lv_obj_set_size(object, width, height);
    lv_obj_set_style_bg_color(object, lv_color_hex(color), 0);
    lv_obj_set_style_bg_opa(object, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(object, radius, 0);
    return object;
}

lv_obj_t *make_label(lv_obj_t *parent, const char *text, int x, int y, int width,
                     uint32_t color, const lv_font_t *font = &s_ui_font) {
    lv_obj_t *object = lv_label_create(parent);
    lv_label_set_text(object, text);
    lv_obj_set_pos(object, x, y);
    lv_obj_set_width(object, width);
    lv_obj_set_style_text_font(object, font, 0);
    lv_obj_set_style_text_color(object, lv_color_hex(color), 0);
    lv_obj_set_style_text_opa(object, LV_OPA_COVER, 0);
    lv_label_set_long_mode(object, LV_LABEL_LONG_DOT);
    return object;
}

lv_obj_t *make_wrapped(lv_obj_t *parent, const char *text, int x, int y,
                       int width, uint32_t color,
                       const lv_font_t *font = &s_ui_font) {
    lv_obj_t *object = make_label(parent, text, x, y, width, color, font);
    lv_label_set_long_mode(object, LV_LABEL_LONG_WRAP);
    lv_obj_set_style_text_align(object, LV_TEXT_ALIGN_LEFT, 0);
    return object;
}

void set_centered(lv_obj_t *object) {
    lv_obj_set_style_text_align(object, LV_TEXT_ALIGN_CENTER, 0);
}

const lv_font_t *ssid_font(const char *ssid) {
    if (!ssid) return &lv_font_montserrat_14;
    for (const unsigned char *p = reinterpret_cast<const unsigned char *>(ssid);
         *p; ++p) {
        if (*p >= 0x80) return &s_ui_font;
    }
    return &lv_font_montserrat_14;
}

void reset_transient_objects(Page page) {
    lv_obj_clean(s_screen);
    s_page = page;
    s_clock = nullptr;
    s_battery = nullptr;
    s_sleep_timer = nullptr;
    s_pair_dot = nullptr;
    s_wifi_state = nullptr;
    s_wifi_list_hint = nullptr;
    s_wifi_keyboard_network = nullptr;
    s_wifi_password_mask = nullptr;
    s_wifi_keyboard_status = nullptr;
    for (auto &bar : s_wifi_bars) bar = nullptr;
    for (auto &row : s_settings_rows) row = nullptr;
    for (auto &label : s_settings_labels) label = nullptr;
    for (auto &box : s_wifi_row_box) box = nullptr;
    for (auto &label : s_wifi_row_ssid) label = nullptr;
    for (auto &label : s_wifi_row_info) label = nullptr;
    for (auto &box : s_wifi_key_box) box = nullptr;
    for (auto &label : s_wifi_key_label) label = nullptr;
}

void apply_network() {
    for (int i = 0; i < 3; ++i) {
        if (s_wifi_bars[i]) {
            lv_obj_set_style_bg_color(
                s_wifi_bars[i],
                lv_color_hex(s_network_connected ? kGreen : kMuted), 0);
            lv_obj_set_style_opa(s_wifi_bars[i],
                                 s_network_connected ? LV_OPA_COVER : LV_OPA_30, 0);
        }
    }
}

void apply_sleep_timer() {
    if (!s_sleep_timer) return;
    const uint32_t seconds = radio_sleep_timer_remaining_seconds();
    if (seconds == s_last_sleep_seconds) return;
    s_last_sleep_seconds = seconds;
    if (!seconds) {
        lv_label_set_text(s_sleep_timer, "");
        return;
    }
    char text[24];
    std::snprintf(text, sizeof(text), "定时 %02u:%02u",
                  static_cast<unsigned>(seconds / 60U),
                  static_cast<unsigned>(seconds % 60U));
    lv_label_set_text(s_sleep_timer, text);
}

void apply_settings_selection() {
    for (std::size_t i = 0; i < s_settings_row_count; ++i) {
        if (!s_settings_rows[i] || !s_settings_labels[i]) continue;
        const bool active = i == s_settings_selected;
        lv_obj_set_style_bg_color(s_settings_rows[i],
                                  lv_color_hex(active ? kAmber : kPanel), 0);
        lv_obj_set_style_text_color(s_settings_labels[i],
                                    lv_color_hex(active ? kBackground : kText), 0);
    }
}

// ---------------------------------------------------------------------------
// Plan pages
// ---------------------------------------------------------------------------

void build_top(const char *section_name) {
    make_label(s_screen, "52 WEEKS", 12, 10, 92, kAmber, &lv_font_montserrat_14);
    s_clock = make_label(s_screen, "--:--", 100, 7, 73, kText,
                         &lv_font_montserrat_20);
    lv_obj_set_style_text_align(s_clock, LV_TEXT_ALIGN_RIGHT, 0);
    s_battery = make_label(s_screen, "--%", 195, 11, 39, kMuted,
                           &lv_font_montserrat_14);
    lv_obj_set_style_text_align(s_battery, LV_TEXT_ALIGN_RIGHT, 0);
    for (int i = 0; i < 3; ++i) {
        const int height = 3 + i * 3;
        s_wifi_bars[i] = make_box(s_screen, 178 + i * 5, 20 - height,
                                  3, height, kMuted, 1);
    }
    if (section_name) {
        char chip[24];
        std::snprintf(chip, sizeof(chip), "%s %u/%u", section_name,
                      static_cast<unsigned>(s_section) + 1, kSectionCount);
        lv_obj_t *label = make_label(s_screen, chip, 12, 34, 110, kMuted);
        (void)label;
    }
    s_sleep_timer = make_label(s_screen, "", 122, 34, 106, kAmber);
    lv_obj_set_style_text_align(s_sleep_timer, LV_TEXT_ALIGN_RIGHT, 0);
    make_box(s_screen, 12, 56, 216, 1, kGrid);
}

void build_context(const PlanWeek &week) {
    const uint32_t color = kPhaseColor[(week.phase - 1) & 3];
    lv_obj_t *badge = make_box(s_screen, 12, 60, 44, 22, color, 5);
    char wnum[8];
    std::snprintf(wnum, sizeof(wnum), "W%02u", week.n);
    lv_obj_t *label = make_label(badge, wnum, 0, 3, 44, kText,
                                 &lv_font_montserrat_14);
    set_centered(label);

    char title[80];
    std::snprintf(title, sizeof(title), "%s · %s", week.fn, week.en);
    make_label(s_screen, title, 62, 57, 166, kText);

    char sub[48];
    if (s_current_week == 0) {
        std::snprintf(sub, sizeof(sub), "%s · 未开始", PLAN_PHASE_NAMES[week.phase - 1]);
    } else if (s_current_week > 52) {
        std::snprintf(sub, sizeof(sub), "%s · 已完成", PLAN_PHASE_NAMES[week.phase - 1]);
    } else if (s_current_week > 0 &&
               static_cast<int>(week.n) == s_current_week) {
        std::snprintf(sub, sizeof(sub), "%s · 本周", PLAN_PHASE_NAMES[week.phase - 1]);
    } else if (s_current_week > 0) {
        std::snprintf(sub, sizeof(sub), "%s · 本周 W%02d",
                      PLAN_PHASE_NAMES[week.phase - 1], s_current_week);
    } else {
        std::snprintf(sub, sizeof(sub), "%s · 未对时", PLAN_PHASE_NAMES[week.phase - 1]);
    }
    lv_obj_t *sublabel = make_label(s_screen, sub, 62, 76, 166,
                                    s_current_week == static_cast<int>(week.n)
                                        ? kAmber : kMuted);
    (void)sublabel;
}

void build_progress(const PlanWeek &week) {
    if (s_current_week <= 0 || s_current_week > 52) return;
    const int day_index = (s_current_week - 1) * 7 +
                          (s_weekday >= 0 ? s_weekday : 0);
    const int total_days = 364;
    lv_obj_t *bar = lv_bar_create(s_screen);
    lv_obj_set_pos(bar, 12, 102);
    lv_obj_set_size(bar, 120, 6);
    lv_bar_set_range(bar, 0, total_days);
    lv_bar_set_value(bar, std::min(day_index, total_days), LV_ANIM_OFF);
    lv_obj_set_style_bg_color(bar, lv_color_hex(kGrid), LV_PART_MAIN);
    lv_obj_set_style_bg_color(bar, lv_color_hex(kAmber), LV_PART_INDICATOR);
    lv_obj_set_style_radius(bar, 4, LV_PART_MAIN);
    lv_obj_set_style_radius(bar, 4, LV_PART_INDICATOR);
    char text[32];
    std::snprintf(text, sizeof(text), "第 %d 天", day_index + 1);
    lv_obj_t *label = make_label(s_screen, text, 136, 96, 92, kMuted);
    (void)label;
    (void)week;
}

int content_top() {
    return (s_current_week > 0 && s_current_week <= 52) ? kContentTop
                                                        : kContentTopNoProgress;
}

void build_skeleton(const PlanWeek &week) {
    const int top = content_top();
    lv_obj_t *card = make_box(s_screen, 12, top, 216, 96, kPanel, 8);
    lv_obj_set_style_border_color(card, lv_color_hex(kAmber), 0);
    lv_obj_set_style_border_width(card, 3, 0);
    lv_obj_set_style_border_side(card, LV_BORDER_SIDE_LEFT, 0);
    make_wrapped(card, week.skel, 12, 10, 190, kText);

    make_label(s_screen, "场景", 12, top + 104, 216, kMuted);
    char line[120];
    std::snprintf(line, sizeof(line), "1 %s", week.scenes[0]);
    make_wrapped(s_screen, line, 12, top + 124, 216, kText);
    std::snprintf(line, sizeof(line), "2 %s", week.scenes[1]);
    make_wrapped(s_screen, line, 12, top + 146, 216, kText);
}

void build_variant(const PlanWeek &week, int index) {
    const PlanVar &variant = week.vars[index];
    const int top = content_top();
    lv_obj_t *card = make_box(s_screen, 12, top, 216, 132, kPanel, 8);
    lv_obj_set_style_border_color(card, lv_color_hex(kAmber), 0);
    lv_obj_set_style_border_width(card, 3, 0);
    lv_obj_set_style_border_side(card, LV_BORDER_SIDE_LEFT, 0);

    lv_obj_t *chip = make_box(card, 10, 10, 54, 20, kAmberSoft, 5);
    lv_obj_t *label = make_label(chip, variant.label, 0, 2, 54, kAmber);
    set_centered(label);
    make_wrapped(card, variant.text, 10, 40, 194, kText);

    char hint[96];
    std::snprintf(hint, sizeof(hint), "变体 %d / 3 · 骨架不变，只换内容", index + 1);
    make_label(s_screen, hint, 12, top + 140, 216, kMuted);
}

void build_example(const PlanWeek &week, int index) {
    const PlanExample &example = week.examples[index];
    static const uint32_t kLevelColor[3] = {kGreen, 0x2F6690, kAmber};
    const uint32_t color = kLevelColor[index & 3];

    const int top = content_top();
    lv_obj_t *cont = lv_obj_create(s_screen);
    lv_obj_remove_style_all(cont);
    lv_obj_set_pos(cont, 12, top);
    lv_obj_set_size(cont, 216, kContentBottom - top);
    lv_obj_set_scrollbar_mode(cont, LV_SCROLLBAR_MODE_OFF);
    lv_obj_set_style_pad_all(cont, 0, 0);

    lv_obj_t *chip = make_box(cont, 0, 0, 34, 20, color, 4);
    lv_obj_t *cl = make_label(chip, example.level, 0, 2, 34, kBackground,
                              &lv_font_montserrat_14);
    set_centered(cl);

    lv_obj_t *prompt = make_wrapped(cont, example.text, 0, 28, 216, kText);
    lv_obj_update_layout(cont);
    int y = 28 + lv_obj_get_height(prompt) + 4;

    if (example.answer) {
        // English answers reach ~130 characters; 14 px Latin text keeps the
        // longest one within the 176 px content area.
        make_wrapped(cont, example.answer, 0, y, 216, kAmber,
                     &lv_font_montserrat_14);
    } else {
        make_label(cont, "复盘周：把句子说完整，再对照原周。", 0, y, 216, kMuted);
    }
}

void build_days(const PlanWeek &week) {
    int y = content_top();
    for (int i = 0; i < 7; ++i) {
        const bool today = i == s_weekday && s_current_week > 0 &&
                           s_current_week <= 52 &&
                           static_cast<int>(week.n) == s_current_week;
        lv_obj_t *row = make_box(s_screen, 12, y, 216, 24,
                                 today ? kAmberSoft : kPanel, 5);
        make_label(row, PLAN_DAYS[i][0], 6, 2, 32,
                   today ? kAmber : kMuted);
        // One line per day: 7 rows * 25 px fits 116..291; longer tasks are
        // ellipsized rather than spilling into the next row.
        make_label(row, PLAN_DAYS[i][1], 40, 2, 172,
                   today ? kText : kMuted);
        y += 25;
    }
}

void build_check(const PlanWeek &week) {
    const int top = content_top();
    lv_obj_t *card = make_box(s_screen, 12, top, 216, 84, kPanel, 8);
    make_label(card, "本周只查", 12, 8, 192, kMuted);
    make_wrapped(card, week.check, 12, 32, 192, kAmber);
    make_label(card, "其余错误先放着，下周再收。", 12, 58, 192, kMuted);

    make_label(s_screen, "练习场景", 12, top + 100, 216, kMuted);
    char line[120];
    std::snprintf(line, sizeof(line), "1 %s", week.scenes[0]);
    make_wrapped(s_screen, line, 12, top + 120, 216, kText);
    std::snprintf(line, sizeof(line), "2 %s", week.scenes[1]);
    make_wrapped(s_screen, line, 12, top + 142, 216, kText);
}

void build_plan() {
    reset_transient_objects(Page::Plan);
    const PlanWeek &week = PLAN_WEEKS[s_week_index];
    const char *section_name = kSectionNames[static_cast<unsigned>(s_section)];
    build_top(section_name);
    build_context(week);
    build_progress(week);

    switch (s_section) {
        case PlanSection::Skeleton: build_skeleton(week); break;
        case PlanSection::Var1: build_variant(week, 0); break;
        case PlanSection::Var2: build_variant(week, 1); break;
        case PlanSection::Var3: build_variant(week, 2); break;
        case PlanSection::ExL1: build_example(week, 0); break;
        case PlanSection::ExL2: build_example(week, 1); break;
        case PlanSection::ExL3: build_example(week, 2); break;
        case PlanSection::Days: build_days(week); break;
        case PlanSection::Check: build_check(week); break;
        case PlanSection::Count: break;
    }

    make_box(s_screen, 12, 296, 216, 1, kGrid);
    lv_obj_t *hint = make_label(s_screen, "上下换周 确定翻页 长按设置",
                                12, 301, 216, kMuted);
    set_centered(hint);

    apply_network();
    apply_sleep_timer();
}

// ---------------------------------------------------------------------------
// Wi-Fi provisioning / management pages
// ---------------------------------------------------------------------------

void build_config(const char *ssid, const char *url) {
    reset_transient_objects(Page::Config);
    make_label(s_screen, "52 周句型计划", 12, 12, 216, kText, &s_ui_font);
    lv_obj_t *tag = make_label(s_screen, "首次配网", 12, 45, 216, kAmber);
    set_centered(tag);
    s_pair_dot = make_box(s_screen, 112, 77, 16, 16, kRed, LV_RADIUS_CIRCLE);

    lv_obj_t *panel = make_box(s_screen, 18, 111, 204, 132, kPanel, 10);
    lv_obj_set_style_border_color(panel, lv_color_hex(kGrid), 0);
    lv_obj_set_style_border_width(panel, 1, 0);
    lv_obj_t *hint = make_label(panel, "手机连接热点", 0, 14, 204, kMuted);
    set_centered(hint);
    lv_obj_t *ssid_label = make_label(panel, ssid && ssid[0] ? ssid : "Week52",
                                      8, 43, 188, kAmber);
    set_centered(ssid_label);
    hint = make_label(panel, "连接后会自动打开配网页面", 0, 77, 204, kText);
    set_centered(hint);
    lv_obj_t *address = make_label(panel, url && url[0] ? url : "192.168.4.1",
                                   0, 104, 204, kMuted, &lv_font_montserrat_14);
    set_centered(address);
    hint = make_label(s_screen, "请选择 2.4G 无线网络", 12, 259, 216, kText);
    set_centered(hint);
    hint = make_label(s_screen, "配网只为同步日期，可跳过", 12, 286, 216, kMuted);
    set_centered(hint);
}

void update_wifi_list(const WifiNetworkView *networks, std::size_t count,
                      std::size_t selected, bool scanning, bool can_cancel) {
    const char *state_text = scanning ? "正在寻找网络" :
                             count ? "上下选择  确定" :
                             can_cancel ? "等待网络  长按返回"
                                        : "等待网络  长按重试";
    lv_label_set_text(s_wifi_state, state_text);
    lv_obj_set_style_text_color(s_wifi_state,
                                lv_color_hex(scanning ? kAmber : kMuted), 0);
    if (s_wifi_list_hint) {
        lv_label_set_text(s_wifi_list_hint,
                          can_cancel ? "确定设置  长按返回" : "确定后设置网络");
    }

    const std::size_t first = count <= kWifiVisibleRows
                                  ? 0
                                  : std::min(selected > 2 ? selected - 2 : 0,
                                             count - kWifiVisibleRows);
    for (std::size_t row = 0; row < kWifiVisibleRows; ++row) {
        const std::size_t index = first + row;
        const bool present = index < count;
        const bool active = present && index == selected;
        lv_obj_set_style_bg_color(s_wifi_row_box[row],
                                  lv_color_hex(active ? kAmberSoft : kPanel), 0);
        if (!present) {
            lv_label_set_text(s_wifi_row_ssid[row], "");
            lv_label_set_text(s_wifi_row_info[row], "");
            continue;
        }

        const uint32_t color = active ? kText : kMuted;
        lv_label_set_text(s_wifi_row_ssid[row], networks[index].ssid);
        lv_obj_set_style_text_font(s_wifi_row_ssid[row],
                                   ssid_font(networks[index].ssid), 0);
        lv_obj_set_style_text_color(s_wifi_row_ssid[row], lv_color_hex(color), 0);
        char info[16];
        std::snprintf(info, sizeof(info), "%s %ddB",
                      networks[index].secure ? "*" : "OPEN",
                      static_cast<int>(networks[index].rssi));
        lv_label_set_text(s_wifi_row_info[row], info);
        lv_obj_set_style_text_color(s_wifi_row_info[row],
                                    lv_color_hex(active ? kAmber : kMuted), 0);
    }
}

void build_wifi_list(const WifiNetworkView *networks, std::size_t count,
                     std::size_t selected, bool scanning, const char *setup_ap_ssid,
                     bool can_cancel) {
    reset_transient_objects(Page::WifiList);
    make_label(s_screen, "选择无线网络", 12, 12, 216, kText, &s_ui_font);
    s_wifi_state = make_label(s_screen, "", 12, 42, 216, kMuted);
    set_centered(s_wifi_state);

    for (std::size_t row = 0; row < kWifiVisibleRows; ++row) {
        const int y = 68 + static_cast<int>(row) * 34;
        s_wifi_row_box[row] = make_box(s_screen, 12, y, 216, 29, kPanel, 5);
        s_wifi_row_ssid[row] = make_label(s_wifi_row_box[row], "", 9, 6, 154,
                                          kMuted, &lv_font_montserrat_14);
        s_wifi_row_info[row] = make_label(s_wifi_row_box[row], "", 158, 7, 50,
                                          kMuted, &lv_font_montserrat_14);
        lv_obj_set_style_text_align(s_wifi_row_info[row], LV_TEXT_ALIGN_RIGHT, 0);
    }

    make_box(s_screen, 12, 277, 216, 1, kGrid);
    s_wifi_list_hint = make_label(s_screen, "", 12, 282, 216, kText);
    set_centered(s_wifi_list_hint);
    char portal[64];
    std::snprintf(portal, sizeof(portal), "WEB: %s",
                  setup_ap_ssid && setup_ap_ssid[0] ? setup_ap_ssid : "Week52");
    lv_obj_t *hint = make_label(s_screen, portal, 12, 302, 216, kMuted,
                                &lv_font_montserrat_14);
    set_centered(hint);
    update_wifi_list(networks, count, selected, scanning, can_cancel);
}

void update_wifi_keyboard(const char *ssid, std::size_t password_length,
                          WifiKeyboardPage page, std::size_t selected,
                          const char *status) {
    lv_label_set_text(s_wifi_keyboard_network, ssid ? ssid : "WIFI");
    lv_obj_set_style_text_font(s_wifi_keyboard_network, ssid_font(ssid), 0);

    char password[48] = {};
    const std::size_t stars = std::min<std::size_t>(password_length, 38);
    std::memset(password, '*', stars);
    password[stars] = '\0';
    lv_label_set_text(s_wifi_password_mask, password_length ? password : "PASS");
    lv_obj_set_style_text_color(s_wifi_password_mask,
                                lv_color_hex(password_length ? kText : kMuted), 0);

    const std::size_t key_count = plan_ui_wifi_key_count(page);
    for (std::size_t i = 0; i < kWifiMaxKeys; ++i) {
        if (i >= key_count) {
            lv_obj_add_flag(s_wifi_key_box[i], LV_OBJ_FLAG_HIDDEN);
            continue;
        }
        lv_obj_remove_flag(s_wifi_key_box[i], LV_OBJ_FLAG_HIDDEN);
        const bool active = i == selected;
        lv_obj_set_style_bg_color(s_wifi_key_box[i],
                                  lv_color_hex(active ? kAmber : kPanelSoft), 0);
        lv_label_set_text(s_wifi_key_label[i], plan_ui_wifi_key(page, i));
        lv_obj_set_style_text_color(s_wifi_key_label[i],
                                    lv_color_hex(active ? kBackground : kText), 0);
    }

    lv_label_set_text(s_wifi_keyboard_status,
                      status && status[0] ? status : "上下选择  确定");
    lv_obj_set_style_text_color(s_wifi_keyboard_status,
                                lv_color_hex(status && status[0] ? kRed : kMuted), 0);
}

void build_wifi_keyboard(const char *ssid, std::size_t password_length,
                         WifiKeyboardPage page, std::size_t selected,
                         const char *status) {
    reset_transient_objects(Page::WifiKeyboard);
    make_label(s_screen, "网络设置", 12, 10, 216, kText, &s_ui_font);
    s_wifi_keyboard_network = make_label(s_screen, "", 12, 39, 216, kAmber,
                                          &lv_font_montserrat_14);
    set_centered(s_wifi_keyboard_network);

    lv_obj_t *password_box = make_box(s_screen, 18, 66, 204, 34, kPanel, 6);
    s_wifi_password_mask = make_label(password_box, "PASS", 8, 8, 188, kMuted,
                                      &lv_font_montserrat_14);
    set_centered(s_wifi_password_mask);

    for (std::size_t i = 0; i < kWifiMaxKeys; ++i) {
        constexpr int kColumns = 6;
        const int x = 15 + static_cast<int>(i % kColumns) * 35;
        const int y = 109 + static_cast<int>(i / kColumns) * 28;
        s_wifi_key_label[i] = make_label(s_screen, "", x, y, 31, kText,
                                         &lv_font_montserrat_14);
        s_wifi_key_box[i] = s_wifi_key_label[i];
        lv_obj_set_size(s_wifi_key_label[i], 31, 24);
        lv_obj_set_style_bg_color(s_wifi_key_label[i], lv_color_hex(kPanelSoft), 0);
        lv_obj_set_style_bg_opa(s_wifi_key_label[i], LV_OPA_COVER, 0);
        lv_obj_set_style_radius(s_wifi_key_label[i], 4, 0);
        lv_obj_set_style_pad_top(s_wifi_key_label[i], 4, 0);
        set_centered(s_wifi_key_label[i]);
    }

    make_box(s_screen, 12, 281, 216, 1, kGrid);
    s_wifi_keyboard_status = make_label(s_screen, "", 12, 287, 216, kMuted);
    set_centered(s_wifi_keyboard_status);
    lv_obj_t *hint = make_label(s_screen, "长按上下调节", 12, 304, 216, kMuted);
    set_centered(hint);
    update_wifi_keyboard(ssid, password_length, page, selected, status);
}

void build_wifi_connecting(const char *ssid, const char *detail) {
    reset_transient_objects(Page::WifiConnecting);
    make_label(s_screen, "正在连接无线网络", 12, 37, 216, kText, &s_ui_font);
    lv_obj_t *network = make_label(s_screen, ssid ? ssid : "WIFI", 12, 102, 216,
                                   kAmber, ssid_font(ssid));
    set_centered(network);
    s_pair_dot = make_box(s_screen, 108, 151, 24, 24, kAmber, LV_RADIUS_CIRCLE);
    lv_obj_t *message = make_label(s_screen, detail ? detail : "正在连接",
                                   12, 205, 216, kMuted);
    set_centered(message);
}

// ---------------------------------------------------------------------------
// Settings pages
// ---------------------------------------------------------------------------

void build_settings(PlanSettingsPage page, std::size_t selected) {
    reset_transient_objects(Page::Settings);
    s_settings_page = page;
    s_settings_selected = selected;
    s_settings_row_count = 0;

    static constexpr const char *kMenuItems[] = {
        "定时关机", "屏幕设置", "网络设置", "返回",
    };
    static constexpr const char *kSleepTimerItems[] = {
        "无定时", "15 分钟", "30 分钟", "60 分钟", "90 分钟", "返回",
    };
    char brightness_item[32];
    char timeout_item[48];
    std::snprintf(brightness_item, sizeof(brightness_item), "亮度 %u%%",
                  static_cast<unsigned>(radio_display_brightness()));
    const uint16_t timeout = radio_display_timeout_seconds();
    if (!timeout) {
        std::snprintf(timeout_item, sizeof(timeout_item), "自动熄屏 关闭");
    } else if (timeout < 60) {
        std::snprintf(timeout_item, sizeof(timeout_item), "自动熄屏 %u 秒",
                      static_cast<unsigned>(timeout));
    } else {
        std::snprintf(timeout_item, sizeof(timeout_item), "自动熄屏 %u 分钟",
                      static_cast<unsigned>(timeout / 60));
    }
    const char *display_items[] = {brightness_item, timeout_item, "返回"};
    static constexpr const char *kWifiMenuItems[] = {
        "连接新网络", "已存网络", "返回",
    };

    const char *const *items = nullptr;
    std::size_t item_count = 0;
    const char *title_text = "设置";
    const char *hint_text = "上下选择  确定进入";
    switch (page) {
        case PlanSettingsPage::Menu:
            items = kMenuItems;
            item_count = sizeof(kMenuItems) / sizeof(kMenuItems[0]);
            break;
        case PlanSettingsPage::SleepTimer:
            items = kSleepTimerItems;
            item_count = sizeof(kSleepTimerItems) / sizeof(kSleepTimerItems[0]);
            title_text = "定时关机";
            hint_text = "确定开始  长按返回";
            break;
        case PlanSettingsPage::Display:
            items = display_items;
            item_count = sizeof(display_items) / sizeof(display_items[0]);
            title_text = "屏幕设置";
            hint_text = "确定切换  长按返回";
            break;
        case PlanSettingsPage::WifiMenu:
            items = kWifiMenuItems;
            item_count = sizeof(kWifiMenuItems) / sizeof(kWifiMenuItems[0]);
            title_text = "网络设置";
            hint_text = "确定进入  长按返回";
            break;
        default:
            return;
    }

    const bool compact = item_count > 3;
    const int first_y = compact ? 55 : 70;
    const int row_height = compact ? 36 : 42;
    const int row_gap = compact ? 44 : 55;
    s_settings_row_count = item_count;
    if (s_settings_selected >= item_count) s_settings_selected = 0;

    lv_obj_t *title = make_label(s_screen, title_text, 12, 13, 216, kText,
                                 &s_ui_font);
    set_centered(title);
    for (std::size_t i = 0; i < item_count; ++i) {
        const int y = first_y + static_cast<int>(i) * row_gap;
        s_settings_rows[i] = make_box(s_screen, 24, y, 192, row_height, kPanel, 7);
        s_settings_labels[i] = make_label(s_settings_rows[i], items[i], 0,
                                          compact ? 9 : 12, 192, kText);
        set_centered(s_settings_labels[i]);
    }
    apply_settings_selection();
    lv_obj_t *hint = make_label(s_screen, hint_text, 12, 283, 216, kMuted);
    set_centered(hint);
}

void build_saved_wifi(const char *const *ssids, std::size_t count,
                      std::size_t selected) {
    reset_transient_objects(Page::Settings);
    s_settings_page = PlanSettingsPage::SavedWifi;
    const std::size_t total = count + 1;
    selected = std::min(selected, total - 1);

    lv_obj_t *title = make_label(s_screen, "已存网络", 12, 12, 216, kText,
                                 &s_ui_font);
    set_centered(title);
    lv_obj_t *state = make_label(s_screen,
                                 count ? "上下选择  确定设置" : "无保存网络",
                                 12, 40, 216, count ? kMuted : kAmber);
    set_centered(state);

    const std::size_t first = total <= kWifiVisibleRows
                                  ? 0
                                  : std::min(selected > 2 ? selected - 2 : 0,
                                             total - kWifiVisibleRows);
    for (std::size_t row = 0; row < kWifiVisibleRows; ++row) {
        const std::size_t index = first + row;
        if (index >= total) break;
        const bool active = index == selected;
        const int y = 67 + static_cast<int>(row) * 34;
        s_settings_rows[row] = make_box(s_screen, 18, y, 204, 29,
                                        active ? kAmberSoft : kPanel, 5);
        const char *text = index < count ? ssids[index] : "返回";
        s_settings_labels[row] = make_label(
            s_settings_rows[row], text, 8, 6, 188, active ? kText : kMuted,
            index < count ? ssid_font(text) : &s_ui_font);
        set_centered(s_settings_labels[row]);
    }
    lv_obj_t *hint = make_label(s_screen, "长按确定返回", 12, 286, 216, kMuted);
    set_centered(hint);
}

void build_wifi_action(const char *ssid, std::size_t selected) {
    reset_transient_objects(Page::Settings);
    s_settings_page = PlanSettingsPage::WifiAction;
    s_settings_selected = selected % 3;
    s_settings_row_count = 3;
    lv_obj_t *title = make_label(s_screen, "网络设置", 12, 13, 216, kText,
                                 &s_ui_font);
    set_centered(title);
    lv_obj_t *network = make_label(s_screen, ssid ? ssid : "WIFI", 12, 45, 216,
                                   kAmber, ssid_font(ssid));
    set_centered(network);
    static constexpr const char *kItems[] = {"设为首选", "删除网络", "返回"};
    for (std::size_t i = 0; i < 3; ++i) {
        const int y = 83 + static_cast<int>(i) * 55;
        s_settings_rows[i] = make_box(s_screen, 24, y, 192, 42, kPanel, 7);
        s_settings_labels[i] = make_label(s_settings_rows[i], kItems[i], 0, 12,
                                          192, kText);
        set_centered(s_settings_labels[i]);
    }
    apply_settings_selection();
    lv_obj_t *hint = make_label(s_screen, "长按确定返回", 12, 283, 216, kMuted);
    set_centered(hint);
}

void build_wifi_delete_confirm(const char *ssid, std::size_t selected) {
    reset_transient_objects(Page::Settings);
    s_settings_page = PlanSettingsPage::WifiDeleteConfirm;
    s_settings_selected = selected % 2;
    s_settings_row_count = 2;
    lv_obj_t *title = make_label(s_screen, "确认删除", 12, 18, 216, kText,
                                 &s_ui_font);
    set_centered(title);
    lv_obj_t *network = make_label(s_screen, ssid ? ssid : "WIFI", 12, 55, 216,
                                   kAmber, ssid_font(ssid));
    set_centered(network);
    lv_obj_t *warning = make_label(s_screen, "删除后无法自动连接", 12, 88, 216,
                                   kMuted);
    set_centered(warning);
    static constexpr const char *kItems[] = {"返回", "确认删除"};
    for (std::size_t i = 0; i < 2; ++i) {
        const int y = 132 + static_cast<int>(i) * 61;
        s_settings_rows[i] = make_box(s_screen, 24, y, 192, 45, kPanel, 7);
        s_settings_labels[i] = make_label(s_settings_rows[i], kItems[i], 0, 13,
                                          192, kText);
        set_centered(s_settings_labels[i]);
    }
    apply_settings_selection();
}

void timer_callback(lv_timer_t *) {
    s_animation += 17;
    if (s_page == Page::Config || s_page == Page::WifiConnecting) {
        if (s_pair_dot) {
            const uint8_t triangle = s_animation < 128 ? s_animation : 255 - s_animation;
            lv_obj_set_style_opa(s_pair_dot, 70 + triangle, 0);
        }
        return;
    }

    if (s_clock) {
        std::time_t now = std::time(nullptr);
        if (now > 1700000000) {
            std::tm local_time = {};
            localtime_r(&now, &local_time);
            char text[8];
            std::snprintf(text, sizeof(text), "%02d:%02d", local_time.tm_hour,
                          local_time.tm_min);
            lv_label_set_text(s_clock, text);
        }
    }
    apply_sleep_timer();

    if (++s_battery_ticks >= 300) {
        s_battery_ticks = 0;
        const int soc = bsp_battery_soc();
        if (s_battery && soc >= 0) {
            char text[12];
            std::snprintf(text, sizeof(text), "%d%%", std::clamp(soc, 0, 100));
            lv_label_set_text(s_battery, text);
            lv_obj_set_style_text_color(s_battery,
                                        lv_color_hex(soc <= 15 ? kRed : kMuted), 0);
        }
    }
}

}  // namespace

bool plan_ui_init() {
    if (!bsp_lvgl_lock(1000)) return false;
    // LVGL 9.6 exposes the fallback as a font field but no setter. pod_font is
    // generated as const, so keep a mutable copy and point its fallback at the
    // GB2312 font for arbitrary Chinese characters in plan content.
    std::memcpy(&s_ui_font, &pod_font, sizeof(s_ui_font));
    s_ui_font.fallback = &pod_font_cjk;
    s_screen = lv_obj_create(nullptr);
    lv_obj_remove_style_all(s_screen);
    lv_obj_set_style_bg_color(s_screen, lv_color_hex(kBackground), 0);
    lv_obj_set_style_bg_opa(s_screen, LV_OPA_COVER, 0);
    build_plan();
    lv_screen_load(s_screen);
    lv_timer_create(timer_callback, 50, nullptr);
    bsp_lvgl_unlock();
    return true;
}

void plan_ui_show(std::size_t week_index, PlanSection section,
                  int current_week, int weekday) {
    s_week_index = week_index;
    s_section = section;
    s_current_week = current_week;
    s_weekday = weekday;
    if (!s_screen || !bsp_lvgl_lock(500)) return;
    build_plan();
    bsp_lvgl_unlock();
}

void plan_ui_set_network(bool connected, const char *detail) {
    s_network_connected = connected;
    std::snprintf(s_network_detail, sizeof(s_network_detail), "%s",
                  detail ? detail : "");
    if (!s_screen || !bsp_lvgl_lock(250)) return;
    apply_network();
    bsp_lvgl_unlock();
}

void plan_ui_show_config(const char *ssid, const char *url) {
    if (!s_screen || !bsp_lvgl_lock(500)) return;
    build_config(ssid, url);
    bsp_lvgl_unlock();
}

void plan_ui_show_wifi_list(const WifiNetworkView *networks, std::size_t count,
                            std::size_t selected, bool scanning,
                            const char *setup_ap_ssid, bool can_cancel) {
    if (!s_screen || !bsp_lvgl_lock(500)) return;
    if (s_page == Page::WifiList) {
        update_wifi_list(networks, count, selected, scanning, can_cancel);
    } else {
        build_wifi_list(networks, count, selected, scanning, setup_ap_ssid,
                        can_cancel);
    }
    bsp_lvgl_unlock();
}

void plan_ui_show_wifi_keyboard(const char *ssid, std::size_t password_length,
                                WifiKeyboardPage page, std::size_t selected,
                                const char *status) {
    if (!s_screen || !bsp_lvgl_lock(500)) return;
    if (s_page == Page::WifiKeyboard) {
        update_wifi_keyboard(ssid, password_length, page, selected, status);
    } else {
        build_wifi_keyboard(ssid, password_length, page, selected, status);
    }
    bsp_lvgl_unlock();
}

void plan_ui_show_wifi_connecting(const char *ssid, const char *detail) {
    if (!s_screen || !bsp_lvgl_lock(500)) return;
    build_wifi_connecting(ssid, detail);
    bsp_lvgl_unlock();
}

const char *plan_ui_wifi_key(WifiKeyboardPage page, std::size_t index) {
    const char *const *keys =
        page == WifiKeyboardPage::Lower ? kLowerKeys :
        page == WifiKeyboardPage::Upper ? kUpperKeys : kSymbolKeys;
    return index < kWifiMaxKeys ? keys[index] : "";
}

std::size_t plan_ui_wifi_key_count(WifiKeyboardPage) {
    return kWifiMaxKeys;
}

void plan_ui_show_settings(PlanSettingsPage page, std::size_t selected) {
    if (!s_screen || !bsp_lvgl_lock(500)) return;
    if (s_page == Page::Settings && s_settings_page == page &&
        s_settings_row_count > 0) {
        s_settings_selected = selected % s_settings_row_count;
        apply_settings_selection();
    } else {
        build_settings(page, selected);
    }
    bsp_lvgl_unlock();
}

void plan_ui_show_saved_wifi(const char *const *ssids, std::size_t count,
                             std::size_t selected) {
    if (!s_screen || !bsp_lvgl_lock(500)) return;
    build_saved_wifi(ssids, count, selected);
    bsp_lvgl_unlock();
}

void plan_ui_show_wifi_action(const char *ssid, std::size_t selected) {
    if (!s_screen || !bsp_lvgl_lock(500)) return;
    build_wifi_action(ssid, selected);
    bsp_lvgl_unlock();
}

void plan_ui_show_wifi_delete_confirm(const char *ssid, std::size_t selected) {
    if (!s_screen || !bsp_lvgl_lock(500)) return;
    build_wifi_delete_confirm(ssid, selected);
    bsp_lvgl_unlock();
}
