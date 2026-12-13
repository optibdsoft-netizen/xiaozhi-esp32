#pragma once
// OPTI robot screen extras (firmware v5), drawn on top of the OPTI face:
//  - a small status line: Wi-Fi and battery %
//  - while listening: moving sound bars under the face
//  - money in an answer ("বিক্রি ১২৫০০ টাকা"): a big number card; 2-4 amounts: a small grid
//  - "নতুন অর্ডার": a green order screen (the arms wave, done by the face)
//  - a "হ্যাঁ / না" question: a hint strip at the bottom
//  - battery under 15 %: a red "charge me" screen once in 30 minutes
//  - asleep: the backlight goes very low
// Bangla words are pictures (opti_labels.h): the robot font cannot join Bangla letters.
#include <lvgl.h>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <functional>
#include "board.h"
#include "application.h"
#include "backlight.h"
#include "assets/lang_config.h"
#include <esp_timer.h>
#include <wifi_manager.h>
#include "opti_labels.h"

namespace opti_screen {

enum Kind { kNone = 0, kMoney = 1, kOrder = 2, kAsk = 3 };

struct Item {
    const lv_image_dsc_t* label;   // may be null
    long long amount;
};

inline lv_obj_t* g_bar = nullptr;       // status line (top right)
inline lv_obj_t* g_wave[6] = {};        // listening bars
inline lv_obj_t* g_card = nullptr;      // full screen card
inline lv_obj_t* g_hint = nullptr;      // "say yes or no" strip
inline int g_cardLeft = 0;              // seconds the card stays after the voice ends
inline int g_cardAge = 0;               // seconds the card has been on screen (hard limit, whatever the state)
inline int g_hintLeft = 0;
inline bool g_listening = false, g_speaking = false;
inline bool g_dimmed = false;
inline uint8_t g_bright = 0;
inline int g_tick = 0;
inline int64_t g_lowWarnedAt = -100000;
inline std::function<bool()> g_asleep;

constexpr uint32_t ORANGE = 0xFF8A1E, YELLOW = 0xFFB52E, MUTED = 0xC9B9A6, PANEL = 0x1D1712, GREEN = 0x7BD88F, RED = 0xFF6B5B;

inline bool Has(const char* a, const char* b) { return a && b && strstr(a, b) != nullptr; }

inline lv_obj_t* Box(lv_obj_t* parent, int w, int h, int x, int y, uint32_t bg, int radius) {
    lv_obj_t* o = lv_obj_create(parent);
    lv_obj_remove_style_all(o);
    lv_obj_remove_flag(o, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_remove_flag(o, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_size(o, w, h);
    lv_obj_set_pos(o, x, y);
    lv_obj_set_style_bg_color(o, lv_color_hex(bg), 0);
    lv_obj_set_style_bg_opa(o, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(o, radius, 0);
    return o;
}

inline lv_obj_t* Pic(lv_obj_t* parent, const lv_image_dsc_t* img, uint32_t color, int x, int y) {
    lv_obj_t* i = lv_image_create(parent);
    lv_image_set_src(i, img);
    lv_obj_set_style_image_recolor(i, lv_color_hex(color), 0);
    lv_obj_set_style_image_recolor_opa(i, LV_OPA_COVER, 0);
    lv_obj_set_pos(i, x, y);
    return i;
}

inline lv_obj_t* Text(lv_obj_t* parent, const char* s, const lv_font_t* f, uint32_t color, int x, int y) {
    lv_obj_t* l = lv_label_create(parent);
    lv_obj_set_style_text_font(l, f, 0);
    lv_obj_set_style_text_color(l, lv_color_hex(color), 0);
    lv_label_set_text(l, s);
    lv_obj_set_pos(l, x, y);
    return l;
}

// 1234567 -> "12,34,567" (the way people here read money)
inline std::string Money(long long v) {
    bool neg = v < 0;
    if (neg) v = -v;
    std::string d = std::to_string(v), out;
    int n = (int)d.size();
    for (int i = 0; i < n; i++) {
        out += d[i];
        int left = n - 1 - i;
        if (left > 0 && (left == 3 || (left > 3 && (left - 3) % 2 == 0))) out += ',';
    }
    return (neg ? "-" : "") + out;
}

// one digit at p (ASCII or Bangla ০-৯); returns its value and byte length, or -1
inline int Digit(const unsigned char* p, int* len) {
    if (*p >= '0' && *p <= '9') { *len = 1; return *p - '0'; }
    if (p[0] == 0xE0 && p[1] == 0xA7 && p[2] >= 0xA6 && p[2] <= 0xAF) { *len = 3; return p[2] - 0xA6; }
    return -1;
}

// the word before an amount says what it is
inline const lv_image_dsc_t* LabelFor(const std::string& before) {
    struct K { const char* w; const lv_image_dsc_t* img; };
    const K keys[] = {
        {"লোকসান", &opti_lbl_loss}, {"লাভ", &opti_lbl_profit}, {"অ্যাড", &opti_lbl_ads}, {"বিজ্ঞাপন", &opti_lbl_ads},
        {"বিক্রি", &opti_lbl_sales}, {"বাকি", &opti_lbl_due}, {"পাওনা", &opti_lbl_due}, {"দেনা", &opti_lbl_due},
        {"খরচ", &opti_lbl_expense}, {"ক্যাশ", &opti_lbl_cash}, {"একাউন্ট", &opti_lbl_cash}, {"ব্যাংক", &opti_lbl_cash},
        {"অর্ডার", &opti_lbl_orders},
    };
    size_t best = std::string::npos;
    const lv_image_dsc_t* img = nullptr;
    for (const auto& k : keys) {
        size_t p = before.rfind(k.w);
        if (p != std::string::npos && (best == std::string::npos || p > best)) { best = p; img = k.img; }
    }
    // "অ্যাডে খরচ": the ad word wins over the cost word that follows it
    if (img == &opti_lbl_expense) {
        size_t a = before.rfind("অ্যাড");
        if (a != std::string::npos && best - a < 20) img = &opti_lbl_ads;
    }
    return img;
}

// amounts in one spoken sentence: "১২৫০০ টাকা" or "৳12500"
inline int FindMoney(const char* s, Item* out, int max) {
    const std::string text(s);
    const std::string taka = "টাকা", sign = "৳";
    int n = 0;
    size_t from = 0, lastEnd = 0;
    while (n < max) {
        size_t pt = text.find(taka, from), ps = text.find(sign, from);
        if (pt == std::string::npos && ps == std::string::npos) break;
        bool useSign = ps != std::string::npos && (pt == std::string::npos || ps < pt);
        long long v = 0;
        size_t numStart = 0, numEnd = 0;
        bool ok = false;
        if (useSign) {
            size_t i = ps + sign.size();
            while (i < text.size() && text[i] == ' ') i++;
            numStart = i;
            while (i < text.size()) {
                int len = 0, d = Digit((const unsigned char*)text.c_str() + i, &len);
                if (d >= 0) { v = v * 10 + d; i += len; ok = true; }
                else if (text[i] == ',' && ok) { i++; }
                else break;
            }
            numEnd = i;
            from = i;
        } else {
            // walk back from "টাকা" over spaces, then over the digits
            size_t i = pt;
            while (i > 0 && text[i - 1] == ' ') i--;
            size_t end = i;
            while (i > 0) {
                if (text[i - 1] >= '0' && text[i - 1] <= '9') { i--; continue; }
                if (text[i - 1] == ',' || text[i - 1] == '.') { i--; continue; }
                if (i >= 3 && (unsigned char)text[i - 3] == 0xE0 && (unsigned char)text[i - 2] == 0xA7
                    && (unsigned char)text[i - 1] >= 0xA6 && (unsigned char)text[i - 1] <= 0xAF) { i -= 3; continue; }
                break;
            }
            numStart = i;
            numEnd = end;
            size_t j = i;
            bool dot = false;
            while (j < end) {
                int len = 0, d = Digit((const unsigned char*)text.c_str() + j, &len);
                if (d >= 0) { if (!dot) { v = v * 10 + d; ok = true; } j += len; }
                else { if (text[j] == '.') dot = true; j++; }
            }
            from = pt + taka.size();
        }
        if (ok) {
            size_t a = lastEnd < numStart ? lastEnd : 0;
            out[n].label = LabelFor(text.substr(a, numStart - a));
            out[n].amount = v;
            n++;
            lastEnd = numEnd;
        }
    }
    return n;
}

inline void HideCard() {
    if (g_card) { lv_obj_clean(g_card); lv_obj_add_flag(g_card, LV_OBJ_FLAG_HIDDEN); }
    g_cardLeft = 0;
    g_cardAge = 0;
}

inline void MiniEyes(lv_obj_t* parent, uint32_t c) {
    for (int i = 0; i < 2; i++) {
        lv_obj_t* e = Box(parent, 30, 30, 14 + i * 40, 30, 0, LV_RADIUS_CIRCLE);
        lv_obj_set_style_bg_opa(e, LV_OPA_TRANSP, 0);
        lv_obj_set_style_border_width(e, 6, 0);
        lv_obj_set_style_border_color(e, lv_color_hex(c), 0);
    }
    lv_obj_t* m = Box(parent, 26, 7, 33, 72, c, LV_RADIUS_CIRCLE);
    (void)m;
}

inline void ShowMoney(Item* it, int n) {
    if (!g_card || n <= 0) return;
    lv_obj_clean(g_card);
    lv_obj_set_style_bg_color(g_card, lv_color_hex(0x000000), 0);
    if (n == 1) {
        MiniEyes(g_card, ORANGE);
        if (it[0].label) Pic(g_card, it[0].label, MUTED, 104, 34);
        Pic(g_card, &opti_lbl_taka, 0xFFFFFF, 102, 82);
        std::string s = Money(it[0].amount);
        const lv_font_t* f = s.size() > 9 ? &lv_font_montserrat_28 : &lv_font_montserrat_48;
        Text(g_card, s.c_str(), f, 0xFFFFFF, 140, s.size() > 9 ? 98 : 88);
    } else {
        int cells = n > 4 ? 4 : n;
        for (int k = 0; k < cells; k++) {
            int x = 12 + (k % 2) * 152, y = 30 + (k / 2) * 98;
            lv_obj_t* b = Box(g_card, 144, 90, x, y, PANEL, 12);
            if (it[k].label) Pic(b, it[k].label, MUTED, 8, 4);
            Pic(b, &opti_lbl_takasm, 0xFFFFFF, 8, 44);
            std::string s = Money(it[k].amount);
            Text(b, s.c_str(), s.size() > 8 ? &lv_font_montserrat_20 : &lv_font_montserrat_28, 0xFFFFFF, 32, s.size() > 8 ? 52 : 46);
        }
    }
    lv_obj_remove_flag(g_card, LV_OBJ_FLAG_HIDDEN);
    lv_obj_move_foreground(g_card);
    if (g_bar) lv_obj_move_foreground(g_bar);
    g_cardLeft = 10;
    g_cardAge = 0;
}

inline void ShowOrder(long long amount) {
    if (!g_card) return;
    lv_obj_clean(g_card);
    lv_obj_set_style_bg_color(g_card, lv_color_hex(0x0D1F14), 0);
    lv_obj_t* l = Text(g_card, LV_SYMBOL_BELL, &lv_font_montserrat_28, GREEN, 0, 0);
    lv_obj_align(l, LV_ALIGN_TOP_MID, 0, 34);
    lv_obj_t* p = Pic(g_card, &opti_lbl_neworder, GREEN, 0, 0);
    lv_obj_align(p, LV_ALIGN_TOP_MID, 0, 74);
    if (amount > 0) {
        std::string s = Money(amount);
        lv_obj_t* row = lv_obj_create(g_card);
        lv_obj_remove_style_all(row);
        lv_obj_set_size(row, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
        lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
        lv_obj_set_flex_align(row, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
        lv_obj_set_style_pad_column(row, 6, 0);
        Pic(row, &opti_lbl_taka, 0xFFFFFF, 0, 0);
        Text(row, s.c_str(), &lv_font_montserrat_48, 0xFFFFFF, 0, 0);
        lv_obj_align(row, LV_ALIGN_TOP_MID, 0, 132);
    }
    lv_obj_remove_flag(g_card, LV_OBJ_FLAG_HIDDEN);
    lv_obj_move_foreground(g_card);
    if (g_bar) lv_obj_move_foreground(g_bar);
    g_cardLeft = 12;
    g_cardAge = 0;
}

inline void ShowLowBattery(int level) {
    if (!g_card) return;
    lv_obj_clean(g_card);
    lv_obj_set_style_bg_color(g_card, lv_color_hex(0x1A0A08), 0);
    lv_obj_t* i = Text(g_card, LV_SYMBOL_BATTERY_1, &lv_font_montserrat_48, RED, 0, 0);
    lv_obj_align(i, LV_ALIGN_TOP_MID, 0, 26);
    lv_obj_t* p = Pic(g_card, &opti_lbl_lowbat, RED, 0, 0);
    lv_obj_align(p, LV_ALIGN_TOP_MID, -24, 96);
    char buf[8];
    snprintf(buf, sizeof(buf), "%d%%", level);
    lv_obj_t* t = Text(g_card, buf, &lv_font_montserrat_28, RED, 0, 0);
    lv_obj_align_to(t, p, LV_ALIGN_OUT_RIGHT_MID, 10, 2);
    lv_obj_t* q = Pic(g_card, &opti_lbl_plug, MUTED, 0, 0);
    lv_obj_align(q, LV_ALIGN_TOP_MID, 0, 158);
    lv_obj_remove_flag(g_card, LV_OBJ_FLAG_HIDDEN);
    lv_obj_move_foreground(g_card);
    if (g_bar) lv_obj_move_foreground(g_bar);
    g_cardLeft = 10;
    g_cardAge = 0;
}

inline void ShowAsk() {
    if (!g_hint) return;
    lv_obj_remove_flag(g_hint, LV_OBJ_FLAG_HIDDEN);
    lv_obj_move_foreground(g_hint);
    g_hintLeft = 15;
}

// an answer sentence the robot is about to say (call with the display locked)
inline Kind OnSentence(const char* s) {
    if (!s || !*s) return kNone;
    if (Has(s, "নতুন অর্ডার") || Has(s, "নতুন অর্ডার")) {
        Item it[4];
        int n = FindMoney(s, it, 4);
        long long sum = 0;
        for (int i = 0; i < n; i++) sum += it[i].amount;
        ShowOrder(n == 1 ? it[0].amount : sum);
        return kOrder;
    }
    if (Has(s, "হ্যাঁ") && (Has(s, " না") || Has(s, "না?")) && (Has(s, "?") || Has(s, "বলুন"))) {
        ShowAsk();
        return kAsk;
    }
    Item it[4];
    int n = FindMoney(s, it, 4);
    if (n > 0) {
        ShowMoney(it, n);
        return kMoney;
    }
    return kNone;
}

inline void OnStatus(bool listening, bool speaking) {
    g_listening = listening;
    g_speaking = speaking;
    for (auto* w : g_wave) {
        if (!w) continue;
        if (listening && !speaking) lv_obj_remove_flag(w, LV_OBJ_FLAG_HIDDEN);
        else lv_obj_add_flag(w, LV_OBJ_FLAG_HIDDEN);
    }
}

inline void UpdateBar() {
    if (!g_bar) return;
    std::string s;
    auto& wifi = WifiManager::GetInstance();
    if (wifi.IsConnected()) s += LV_SYMBOL_WIFI "  ";
    int level = 0;
    bool charging = false, discharging = false;
    if (Board::GetInstance().GetBatteryLevel(level, charging, discharging) && level > 0) {
        // smooth the reading: the ADC jumps a few % between samples
        static int s_avg = -1;
        if (s_avg < 0 || abs(level - s_avg) > 25) s_avg = level;
        else s_avg = (s_avg * 4 + level + 2) / 5;
        level = s_avg;
        if (charging) s += LV_SYMBOL_CHARGE " ";
        const char* icon = level > 80 ? LV_SYMBOL_BATTERY_FULL : level > 55 ? LV_SYMBOL_BATTERY_3 : level > 30 ? LV_SYMBOL_BATTERY_2 : level > 12 ? LV_SYMBOL_BATTERY_1 : LV_SYMBOL_BATTERY_EMPTY;
        char b[24];
        snprintf(b, sizeof(b), "%s %d%%", icon, level);
        s += b;
        lv_obj_set_style_text_color(g_bar, lv_color_hex(level < 15 ? RED : MUTED), 0);
        // a low battery: say so once in 30 minutes, only while nothing else is going on
        int64_t now = esp_timer_get_time() / 1000000;
        if (level < 15 && !charging && !g_listening && !g_speaking && now - g_lowWarnedAt > 1800) {
            g_lowWarnedAt = now;
            ShowLowBattery(level);
            Application::GetInstance().PlaySound(Lang::Sounds::OGG_VIBRATION);
        }
    }
    lv_label_set_text(g_bar, s.c_str());
}

inline void TickCb(lv_timer_t*) {
    g_tick++;
    // listening bars move
    if (g_listening && !g_speaking) {
        for (int i = 0; i < 6; i++) {
            if (!g_wave[i]) continue;
            int h = 6 + rand() % 22;
            lv_obj_set_height(g_wave[i], h);
            lv_obj_set_y(g_wave[i], 228 - h);
        }
    }
    if (g_tick % 5 != 0) return;   // the rest once a second
    if (g_card && !lv_obj_has_flag(g_card, LV_OBJ_FLAG_HIDDEN)) {
        // hard limit: never more than 20 s, even if the "speaking" state never ends
        if (++g_cardAge >= 20) HideCard();
        else if (g_cardLeft > 0 && !g_speaking && --g_cardLeft == 0) HideCard();
    }
    if (g_hintLeft > 0 && --g_hintLeft == 0 && g_hint) lv_obj_add_flag(g_hint, LV_OBJ_FLAG_HIDDEN);
    // asleep: very low backlight; awake again: back to the saved level
    auto bl = Board::GetInstance().GetBacklight();
    bool asleep = g_asleep ? g_asleep() : false;
    if (bl) {
        if (asleep && !g_dimmed) {
            g_bright = bl->brightness();
            bl->SetBrightness(6);
            g_dimmed = true;
        } else if (!asleep && g_dimmed) {
            bl->SetBrightness(g_bright > 10 ? g_bright : 75);
            g_dimmed = false;
        }
    }
    if (g_tick % 50 == 5) UpdateBar();   // every 10 s
}

// call once from SetupUI (display locked), after the face is made
inline void Init(std::function<bool()> asleep) {
    OptiLabelsInit();
    g_asleep = asleep;
    lv_obj_t* top = lv_layer_top();
    g_card = Box(top, 320, 240, 0, 0, 0x000000, 0);
    lv_obj_add_flag(g_card, LV_OBJ_FLAG_HIDDEN);
    for (int i = 0; i < 6; i++) {
        g_wave[i] = Box(top, 6, 12, 160 - 3 * 10 + i * 10, 216, YELLOW, 3);
        lv_obj_add_flag(g_wave[i], LV_OBJ_FLAG_HIDDEN);
    }
    g_hint = Box(top, 250, 40, 35, 192, PANEL, 12);
    lv_obj_t* hp = Pic(g_hint, &opti_lbl_sayyes, 0xFFFFFF, 0, 0);
    lv_obj_align(hp, LV_ALIGN_CENTER, 0, 0);
    lv_obj_add_flag(g_hint, LV_OBJ_FLAG_HIDDEN);
    g_bar = Text(top, "", &lv_font_montserrat_14, MUTED, 0, 0);
    lv_obj_align(g_bar, LV_ALIGN_TOP_RIGHT, -8, 4);
    lv_timer_create(TickCb, 200, nullptr);
}

}  // namespace opti_screen
