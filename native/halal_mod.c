/*
 * Halal Mod (v0.4.0-test) - Safe Non-Destructive In-Game Overlay Plugin
 * ============================================================================
 * - Loads inside Vodka-RDNA via `mods\` or `LARP_MODS_DIR`.
 * - Renders a sleek, classic GTA-style TOP-LEFT IN-GAME OVERLAY MENU right
 *   inside the game window (borderless layered topmost window pinned to the
 *   game's client top-left corner).
 * - ONLY appears while the game is running & focused — never pops up a
 *   separate desktop window before launch or when the game is closed/minimized.
 * - Zero D3D12/swapchain hooking (safe with FSR4, XeSS FG, RT, F10, WorldSmith).
 * - Zero memory patches & strictly read-only with respect to game files/saves.
 *
 * Default Controls (no conflict with Vodka-RDNA F5/F6/F8/F10 or WorldSmith F8):
 *   F9 (menu_vk)        : Toggle top-left in-game overlay menu OPEN / CLOSED
 *   Up / Down           : Navigate rows (or mouse click/hover)
 *   Left / Right / Enter: Toggle ON/OFF or cycle option / open submenu
 *   Backspace           : Back to parent submenu / close menu
 *   Shift+F9            : Quick-toggle master Halal Mod ON / OFF
 *   Ctrl+F9             : Emergency pause for current session
 *   F11 (skip_vk)       : Skip active warning banner
 *   F12 (dismiss_vk)    : Dismiss active warning banner
 */

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <windowsx.h>
#include <ctype.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define HALAL_MOD_VERSION "0.7.0"
#define MAX_RULES 128
#define MAX_KEYWORDS 64
#define MAX_DISABLED 256
#define MAX_FIELD 128
#define MAX_PATH_BUF 512
#define FULL_PATH_BUF (MAX_PATH_BUF + MAX_FIELD + 64)

#define WARN_DECISION_NONE    0
#define WARN_DECISION_SKIP    1
#define WARN_DECISION_DISMISS 2

#define WARN_BTN_SKIP    101
#define WARN_BTN_DISMISS 102
#define WARN_TIMER_ID    1

#define WM_HALAL_SHOW_WARN (WM_APP + 1)
#define WM_HALAL_HIDE_WARN (WM_APP + 2)
#define WM_HALAL_OVL_SYNC  (WM_APP + 3)

/* Overlay Menu IDs */
enum {
    MENU_MAIN = 0,
    MENU_MISSIONS,
    MENU_WARNINGS,
    MENU_MODESTY,
    MENU_MISSION_RULES,
    MENU_OUTFIT_RULES,
    MENU_SAFETY
};

#define OVL_WIDTH        344
#define OVL_HEADER_H      66
#define OVL_SUBHDR_H      26
#define OVL_ROW_H         28
#define OVL_MAX_VISIBLE   12
#define OVL_FOOTER_H      48
#define OVL_MARGIN_X      20
/* Offset down below VODKA-RDNA's top-left FPS box */
#define OVL_MARGIN_Y     130

#define WM_HALAL_KEY_CMD   (WM_APP + 4)
#define WM_HALAL_SYNC_HOOK (WM_APP + 5)

enum {
    KCMD_UP = 1,
    KCMD_DOWN,
    KCMD_LEFT,
    KCMD_RIGHT,
    KCMD_ENTER,
    KCMD_BACK
};

typedef struct {
    char id[MAX_FIELD];
    char category[MAX_FIELD];
    char match_type[32];
    char pattern[MAX_FIELD];
    char action[32];
} MissionRule;

typedef struct {
    char name[MAX_FIELD];
    char category[MAX_FIELD];
    char match_type[32];
    char value[MAX_FIELD];
    float radius_m;
    char action[32];
} LocationRule;

typedef struct {
    char name[MAX_FIELD];
    char keyword[MAX_FIELD];
} OutfitKeyword;

typedef struct {
    int enabled;
    int dry_run;
    int log_verbose;
    int read_only_saves;
    int allow_mission_auto_pass;
    int require_verified_natives;
    int max_shield_duration_ms;
    int modesty_enabled;
    int cover_females;
    int cover_males;
    int apply_to_player;
    int respect_dry_run;
    int scan_interval_ms;
    int menu_vk;
    int open_menu_on_hotkey;
    float scan_radius_m;
    char mission_action[32];
    char modesty_action[32];
    char default_cover_preset[MAX_FIELD];
    char log_file[MAX_FIELD];
    char expected_build[MAX_FIELD];
    char expected_blake3[MAX_FIELD];
    int filter_nudity_and_adult;
    int filter_strip_clubs;
    int filter_alcohol_scenes;
    int filter_gambling_scenes;
    int filter_drugs_scenes;
    int filter_profanity_subtitles;
    int filter_music_haram;
    int filter_violence_crimes;
    int warn_enabled;
    int warn_before_cutscenes;
    int warn_before_checkpoints;
    int warn_show_banner;
    int warn_auto_dismiss_s;
    int warn_skip_vk;
    int warn_dismiss_vk;
    int warn_fade_during;
    char warn_default_on_timeout[16];
} HalalConfig;

typedef struct {
    volatile LONG active;
    volatile LONG last_decision;
    DWORD started_tick;
    int timeout_s;
    char kind[32];
    char label[MAX_FIELD];
    char rule_id[MAX_FIELD];
    char category[MAX_FIELD];
} WarningState;

typedef struct {
    char label[96];
    char value[64];
    int is_toggle;
    int toggle_on;
    int is_submenu;
    int action_id;
    int locked;
    char hint[128];
} MenuRow;

typedef struct {
    LONG initialized;
    volatile LONG enabled;
    volatile LONG paused;
    volatile LONG stop_requested;
    volatile LONG mission_hits;
    volatile LONG outfit_hits;
    volatile LONG location_hits;
    volatile LONG warnings_shown;
    volatile LONG warnings_skipped;
    volatile LONG warnings_dismissed;
    /* Overlay state */
    volatile LONG ovl_visible;
    volatile LONG ovl_menu;
    volatile LONG ovl_sel;
    volatile LONG ovl_scroll;
    int ovl_hover;
    int ovl_row_count;
    char ovl_toast[96];
    DWORD ovl_toast_until;
    HWND host_hwnd;
    HWND ovl_hwnd;
    HWND banner_hwnd;
    HHOOK kb_hook;
    HHOOK mouse_hook;
    HANDLE worker_thread;
    HANDLE ui_thread;
    HANDLE stop_event;
    HANDLE ui_ready_event;
    HMODULE self_module;
    CRITICAL_SECTION log_lock;
    CRITICAL_SECTION state_lock;
    char mod_dir[MAX_PATH_BUF];
    char ini_path[FULL_PATH_BUF];
    char log_path[FULL_PATH_BUF];
    FILETIME last_ini_mtime;
    int have_ini_mtime;
    HalalConfig cfg;
    WarningState warn;
    MissionRule mission_rules[MAX_RULES];
    int mission_rule_count;
    LocationRule location_rules[MAX_RULES];
    int location_rule_count;
    OutfitKeyword outfit_keywords[MAX_KEYWORDS];
    int outfit_keyword_count;
    char disabled_rules[MAX_DISABLED][MAX_FIELD];
    int disabled_rule_count;
    int has_worldsmith;
    int has_vise;
    int has_vicehook;
    /* GDI resources (UI thread only) */
    HFONT f_title;
    HFONT f_sub;
    HFONT f_row;
    HFONT f_row_bold;
    HFONT f_small;
    HBRUSH br_bg;
    HBRUSH br_header;
    HBRUSH br_subhdr;
    HBRUSH br_sel;
    HBRUSH br_accent;
    HBRUSH br_warn_bg;
    HBRUSH br_warn_accent;
    HBRUSH br_pill_on;
    HBRUSH br_pill_off;
} HalalState;

static HalalState g_state;

/* Option lists */
static const char *MISSION_ACTIONS[] = { "log_only", "fade_and_mute", "skip_cutscene", "notify_prompt" };
static const char *TIMEOUT_ACTS[]    = { "dismiss", "skip" };
static const int MENU_VKS[]          = { 0x24, 0x21, 0x23, 0x72, 0xDD };
static const int SKIP_VKS[]          = { 0x7A, 0x76, 0x21, 0x24, 0xDB };
static const int DISMISS_VKS[]       = { 0x7B, 0x73, 0x22, 0x23, 0xDD };
static const int TIMEOUT_VALS[]      = { 5, 8, 12, 15, 20, 30 };
static const float RADIUS_VALS[]     = { 15.0f, 30.0f, 45.0f, 60.0f, 90.0f, 120.0f };
static const int INTERVAL_VALS[]     = { 250, 500, 1000, 2000 };
static const int SHIELD_VALS[]       = { 10000, 20000, 30000, 60000 };

/* ---------------- Utility Helpers ---------------- */

static char *trim(char *s) {
    while (*s && isspace((unsigned char)*s)) s++;
    size_t len = strlen(s);
    while (len > 0 && isspace((unsigned char)s[len - 1])) s[--len] = '\0';
    return s;
}

static void copy_str(char *dst, size_t dst_sz, const char *src) {
    if (!dst || dst_sz == 0) return;
    snprintf(dst, dst_sz, "%s", src ? src : "");
}

static int str_contains_ci(const char *haystack, const char *needle) {
    if (!haystack || !needle || !needle[0]) return 0;
    size_t nlen = strlen(needle);
    for (const char *p = haystack; *p; p++) {
        size_t i = 0;
        while (i < nlen && p[i] &&
               tolower((unsigned char)p[i]) == tolower((unsigned char)needle[i])) {
            i++;
        }
        if (i == nlen) return 1;
    }
    return 0;
}

static int str_starts_ci(const char *str, const char *prefix) {
    if (!str || !prefix || !prefix[0]) return 0;
    while (*prefix) {
        if (!*str) return 0;
        if (tolower((unsigned char)*str) != tolower((unsigned char)*prefix)) return 0;
        str++; prefix++;
    }
    return 1;
}

static int str_eq_ci(const char *a, const char *b) {
    if (!a || !b) return 0;
    while (*a && *b) {
        if (tolower((unsigned char)*a) != tolower((unsigned char)*b)) return 0;
        a++; b++;
    }
    return *a == *b;
}

static const char *vk_short_name(int vk) {
    switch (vk) {
    case 0x72: return "F3";
    case 0x73: return "F4";
    case 0x76: return "F7";
    case 0x78: return "F9";
    case 0x7A: return "F11";
    case 0x7B: return "F12";
    case 0x21: return "PgUp";
    case 0x22: return "PgDn";
    case 0x23: return "End";
    case 0x24: return "Home";
    case 0x2D: return "Insert";
    case 0xDB: return "[";
    case 0xDD: return "]";
    default:   return "Key";
    }
}

static int cycle_str(char *buf, size_t sz, const char **opts, int n, int dir) {
    int idx = 0;
    for (int i = 0; i < n; i++) {
        if (str_eq_ci(buf, opts[i])) { idx = i; break; }
    }
    idx = (idx + dir + n) % n;
    copy_str(buf, sz, opts[idx]);
    return idx;
}

static int cycle_int(int cur, const int *opts, int n, int dir) {
    int idx = 0;
    for (int i = 0; i < n; i++) {
        if (cur == opts[i]) { idx = i; break; }
    }
    idx = (idx + dir + n) % n;
    return opts[idx];
}

static float cycle_float(float cur, const float *opts, int n, int dir) {
    int idx = 0;
    for (int i = 0; i < n; i++) {
        if (cur >= opts[i] - 0.5f && cur <= opts[i] + 0.5f) { idx = i; break; }
    }
    idx = (idx + dir + n) % n;
    return opts[idx];
}

static void set_toast(const char *msg) {
    copy_str(g_state.ovl_toast, sizeof(g_state.ovl_toast), msg);
    g_state.ovl_toast_until = GetTickCount() + 2200;
}

static void log_line(const char *level, const char *fmt, ...) {
    if (InterlockedCompareExchange(&g_state.initialized, 2, 2) != 2) return;
    EnterCriticalSection(&g_state.log_lock);
    FILE *fp = fopen(g_state.log_path, "a");
    if (fp) {
        SYSTEMTIME st;
        GetLocalTime(&st);
        fprintf(fp, "[%04u-%02u-%02u %02u:%02u:%02u.%03u] [%s] ",
                st.wYear, st.wMonth, st.wDay,
                st.wHour, st.wMinute, st.wSecond, st.wMilliseconds,
                level ? level : "INFO");
        va_list ap;
        va_start(ap, fmt);
        vfprintf(fp, fmt, ap);
        va_end(ap);
        fputc('\n', fp);
        fclose(fp);
    }
    LeaveCriticalSection(&g_state.log_lock);
}

static void set_default_config(HalalConfig *c) {
    memset(c, 0, sizeof(*c));
    c->enabled = 1;
    c->dry_run = 1;
    c->log_verbose = 1;
    c->read_only_saves = 1;
    c->allow_mission_auto_pass = 0;
    c->require_verified_natives = 1;
    c->max_shield_duration_ms = 30000;
    c->modesty_enabled = 1;
    c->cover_females = 1;
    c->cover_males = 1;
    c->apply_to_player = 0;
    c->respect_dry_run = 0;
    c->scan_interval_ms = 400;
    c->menu_vk = VK_HOME;
    c->open_menu_on_hotkey = 1;
    c->scan_radius_m = 60.0f;
    copy_str(c->mission_action, sizeof(c->mission_action), "log_only");
    copy_str(c->modesty_action, sizeof(c->modesty_action), "dress_modest");
    copy_str(c->default_cover_preset, sizeof(c->default_cover_preset), "casual_jacket_and_pants");
    copy_str(c->log_file, sizeof(c->log_file), "halal_mod.log");
    copy_str(c->expected_build, sizeof(c->expected_build), "Series X 1.0.2.1");
    copy_str(c->expected_blake3, sizeof(c->expected_blake3),
             "b99f876b74d4a77f03af5f878223b27bd647b5c35a79d5decd9f716504239e93");
    c->filter_nudity_and_adult = 1;
    c->filter_strip_clubs = 1;
    c->filter_alcohol_scenes = 1;
    c->filter_gambling_scenes = 1;
    c->filter_drugs_scenes = 0;
    c->filter_profanity_subtitles = 0;
    c->filter_music_haram = 0;
    c->filter_violence_crimes = 0;
    c->warn_enabled = 1;
    c->warn_before_cutscenes = 1;
    c->warn_before_checkpoints = 1;
    c->warn_show_banner = 1;
    c->warn_auto_dismiss_s = 12;
    c->warn_skip_vk = VK_F11;
    c->warn_dismiss_vk = VK_F12;
    c->warn_fade_during = 0;
    copy_str(c->warn_default_on_timeout, sizeof(c->warn_default_on_timeout), "dismiss");
}

static int parse_int_or_hex(const char *s, int fallback) {
    if (!s || !*s) return fallback;
    char *end = NULL;
    long v = strtol(s, &end, 0);
    return (end != s) ? (int)v : fallback;
}

static int category_enabled(const HalalConfig *c, const char *cat) {
    if (str_eq_ci(cat, "nudity_and_adult")) return c->filter_nudity_and_adult;
    if (str_eq_ci(cat, "strip_clubs")) return c->filter_strip_clubs;
    if (str_eq_ci(cat, "alcohol_scenes")) return c->filter_alcohol_scenes;
    if (str_eq_ci(cat, "gambling_scenes")) return c->filter_gambling_scenes;
    if (str_eq_ci(cat, "drugs_scenes")) return c->filter_drugs_scenes;
    if (str_eq_ci(cat, "profanity_subtitles")) return c->filter_profanity_subtitles;
    if (str_eq_ci(cat, "music_haram")) return c->filter_music_haram;
    if (str_eq_ci(cat, "violence_crimes")) return c->filter_violence_crimes;
    return 1;
}

static int find_disabled_index(const char *key) {
    for (int i = 0; i < g_state.disabled_rule_count; i++) {
        if (str_eq_ci(g_state.disabled_rules[i], key)) return i;
    }
    return -1;
}

static int is_rule_disabled(const char *prefix, const char *id) {
    char key[MAX_FIELD];
    snprintf(key, sizeof(key), "%s_%s", prefix, id);
    return find_disabled_index(key) >= 0;
}

static void toggle_disabled_rule(const char *prefix, const char *id) {
    char key[MAX_FIELD];
    snprintf(key, sizeof(key), "%s_%s", prefix, id);
    int idx = find_disabled_index(key);
    if (idx >= 0) {
        for (int i = idx; i < g_state.disabled_rule_count - 1; i++) {
            copy_str(g_state.disabled_rules[i], MAX_FIELD, g_state.disabled_rules[i + 1]);
        }
        g_state.disabled_rule_count--;
    } else if (g_state.disabled_rule_count < MAX_DISABLED) {
        copy_str(g_state.disabled_rules[g_state.disabled_rule_count++], MAX_FIELD, key);
    }
}

static int read_file_mtime(const char *path, FILETIME *out) {
    WIN32_FILE_ATTRIBUTE_DATA data;
    if (!GetFileAttributesExA(path, GetFileExInfoStandard, &data)) return 0;
    *out = data.ftLastWriteTime;
    return 1;
}

/* ---------------- INI Load & Atomic Save ---------------- */

static void load_main_ini(const char *path, HalalConfig *c) {
    g_state.disabled_rule_count = 0;
    FILE *fp = fopen(path, "r");
    if (!fp) return;
    char line[512], section[64] = "";
    while (fgets(line, sizeof(line), fp)) {
        char *p = trim(line);
        if (!*p || *p == ';' || *p == '#') continue;
        if (*p == '[') {
            char *end = strchr(p, ']');
            if (end) { *end = '\0'; copy_str(section, sizeof(section), trim(p + 1)); }
            continue;
        }
        char *eq = strchr(p, '=');
        if (!eq) continue;
        *eq = '\0';
        char *key = trim(p), *val = trim(eq + 1);
        if (str_eq_ci(section, "general")) {
            if (str_eq_ci(key, "enabled")) c->enabled = parse_int_or_hex(val, 1);
            else if (str_eq_ci(key, "dry_run")) c->dry_run = parse_int_or_hex(val, 1);
            else if (str_eq_ci(key, "log_verbose")) c->log_verbose = parse_int_or_hex(val, 1);
            else if (str_eq_ci(key, "log_file") && val[0] &&
                     !strchr(val, '\\') && !strchr(val, '/') && !strstr(val, ".."))
                copy_str(c->log_file, sizeof(c->log_file), val);
            else if (str_eq_ci(key, "expected_build")) copy_str(c->expected_build, sizeof(c->expected_build), val);
            else if (str_eq_ci(key, "expected_blake3")) copy_str(c->expected_blake3, sizeof(c->expected_blake3), val);
        } else if (str_eq_ci(section, "safety")) {
            if (str_eq_ci(key, "require_verified_natives")) c->require_verified_natives = parse_int_or_hex(val, 1);
            else if (str_eq_ci(key, "max_shield_duration_ms")) c->max_shield_duration_ms = parse_int_or_hex(val, 30000);
            else if (str_eq_ci(key, "allow_mission_auto_pass")) c->allow_mission_auto_pass = parse_int_or_hex(val, 0);
        } else if (str_eq_ci(section, "mission_filter")) {
            if (str_eq_ci(key, "filter_nudity_and_adult")) c->filter_nudity_and_adult = parse_int_or_hex(val, 1);
            else if (str_eq_ci(key, "filter_strip_clubs")) c->filter_strip_clubs = parse_int_or_hex(val, 1);
            else if (str_eq_ci(key, "filter_alcohol_scenes")) c->filter_alcohol_scenes = parse_int_or_hex(val, 1);
            else if (str_eq_ci(key, "filter_gambling_scenes")) c->filter_gambling_scenes = parse_int_or_hex(val, 1);
            else if (str_eq_ci(key, "filter_drugs_scenes")) c->filter_drugs_scenes = parse_int_or_hex(val, 0);
            else if (str_eq_ci(key, "filter_profanity_subtitles")) c->filter_profanity_subtitles = parse_int_or_hex(val, 0);
            else if (str_eq_ci(key, "filter_music_haram")) c->filter_music_haram = parse_int_or_hex(val, 0);
            else if (str_eq_ci(key, "filter_violence_crimes")) c->filter_violence_crimes = parse_int_or_hex(val, 0);
            else if (str_eq_ci(key, "action")) copy_str(c->mission_action, sizeof(c->mission_action), val);
        } else if (str_eq_ci(section, "warnings")) {
            if (str_eq_ci(key, "enabled")) c->warn_enabled = parse_int_or_hex(val, 1);
            else if (str_eq_ci(key, "warn_before_cutscenes")) c->warn_before_cutscenes = parse_int_or_hex(val, 1);
            else if (str_eq_ci(key, "warn_before_checkpoints")) c->warn_before_checkpoints = parse_int_or_hex(val, 1);
            else if (str_eq_ci(key, "show_banner")) c->warn_show_banner = parse_int_or_hex(val, 1);
            else if (str_eq_ci(key, "auto_dismiss_s")) {
                int t = parse_int_or_hex(val, 12);
                c->warn_auto_dismiss_s = (t < 3) ? 3 : (t > 60 ? 60 : t);
            } else if (str_eq_ci(key, "skip_vk")) c->warn_skip_vk = parse_int_or_hex(val, VK_F11);
            else if (str_eq_ci(key, "dismiss_vk")) c->warn_dismiss_vk = parse_int_or_hex(val, VK_F12);
            else if (str_eq_ci(key, "fade_during_warning")) c->warn_fade_during = parse_int_or_hex(val, 0);
            else if (str_eq_ci(key, "default_on_timeout")) copy_str(c->warn_default_on_timeout, sizeof(c->warn_default_on_timeout), val);
        } else if (str_eq_ci(section, "modesty_cover")) {
            if (str_eq_ci(key, "enabled")) c->modesty_enabled = parse_int_or_hex(val, 1);
            else if (str_eq_ci(key, "cover_females")) c->cover_females = parse_int_or_hex(val, 1);
            else if (str_eq_ci(key, "cover_males")) c->cover_males = parse_int_or_hex(val, 1);
            else if (str_eq_ci(key, "scan_radius_m")) c->scan_radius_m = (float)atof(val);
            else if (str_eq_ci(key, "scan_interval_ms")) c->scan_interval_ms = parse_int_or_hex(val, 500);
            else if (str_eq_ci(key, "action")) copy_str(c->modesty_action, sizeof(c->modesty_action), val);
            else if (str_eq_ci(key, "default_cover_preset")) copy_str(c->default_cover_preset, sizeof(c->default_cover_preset), val);
            else if (str_eq_ci(key, "apply_to_player")) c->apply_to_player = parse_int_or_hex(val, 1);
            else if (str_eq_ci(key, "respect_dry_run")) c->respect_dry_run = parse_int_or_hex(val, 1);
        } else if (str_eq_ci(section, "hotkeys")) {
            if (str_eq_ci(key, "menu_vk")) c->menu_vk = parse_int_or_hex(val, VK_HOME);
            else if (str_eq_ci(key, "open_menu_on_hotkey")) c->open_menu_on_hotkey = parse_int_or_hex(val, 1);
        } else if (str_eq_ci(section, "disabled_rules")) {
            if (parse_int_or_hex(val, 0) != 0 && g_state.disabled_rule_count < MAX_DISABLED)
                copy_str(g_state.disabled_rules[g_state.disabled_rule_count++], MAX_FIELD, key);
        }
    }
    fclose(fp);
}

static int save_main_ini_locked(void) {
    char tmp_path[FULL_PATH_BUF + 8];
    snprintf(tmp_path, sizeof(tmp_path), "%s.tmp", g_state.ini_path);
    FILE *fp = fopen(tmp_path, "w");
    if (!fp) return 0;
    const HalalConfig *c = &g_state.cfg;
    fprintf(fp,
        "; Halal Mod v%s - Auto-saved by in-game overlay\n"
        "[general]\n"
        "enabled = %d\ndry_run = %d\nlog_file = %s\nlog_verbose = %d\n"
        "expected_build = %s\nexpected_blake3 = %s\n\n"
        "[safety]\n"
        "read_only_saves = 1\nallow_mission_auto_pass = 0\n"
        "require_verified_natives = %d\nmax_shield_duration_ms = %d\n\n"
        "[mission_filter]\n"
        "filter_nudity_and_adult = %d\nfilter_strip_clubs = %d\n"
        "filter_alcohol_scenes = %d\nfilter_gambling_scenes = %d\n"
        "filter_drugs_scenes = %d\nfilter_profanity_subtitles = %d\n"
        "filter_music_haram = %d\nfilter_violence_crimes = %d\naction = %s\n\n"
        "[warnings]\n"
        "enabled = %d\nwarn_before_cutscenes = %d\nwarn_before_checkpoints = %d\n"
        "show_banner = %d\nauto_dismiss_s = %d\nskip_vk = 0x%X\ndismiss_vk = 0x%X\n"
        "default_on_timeout = %s\nfade_during_warning = %d\n\n"
        "[modesty_cover]\n"
        "enabled = %d\ncover_females = %d\ncover_males = %d\nscan_radius_m = %.1f\nscan_interval_ms = %d\n"
        "action = %s\ndefault_cover_preset = %s\napply_to_player = %d\nrespect_dry_run = %d\n\n"
        "[hotkeys]\n"
        "menu_vk = 0x%X\ntoggle_vk = 0x%X\nopen_menu_on_hotkey = %d\n\n"
        "[disabled_rules]\n",
        HALAL_MOD_VERSION,
        c->enabled ? 1 : 0, c->dry_run ? 1 : 0, c->log_file, c->log_verbose ? 1 : 0,
        c->expected_build, c->expected_blake3,
        c->require_verified_natives ? 1 : 0, c->max_shield_duration_ms,
        c->filter_nudity_and_adult ? 1 : 0, c->filter_strip_clubs ? 1 : 0,
        c->filter_alcohol_scenes ? 1 : 0, c->filter_gambling_scenes ? 1 : 0,
        c->filter_drugs_scenes ? 1 : 0, c->filter_profanity_subtitles ? 1 : 0,
        c->filter_music_haram ? 1 : 0, c->filter_violence_crimes ? 1 : 0, c->mission_action,
        c->warn_enabled ? 1 : 0, c->warn_before_cutscenes ? 1 : 0, c->warn_before_checkpoints ? 1 : 0,
        c->warn_show_banner ? 1 : 0, c->warn_auto_dismiss_s, c->warn_skip_vk, c->warn_dismiss_vk,
        c->warn_default_on_timeout, c->warn_fade_during ? 1 : 0,
        c->modesty_enabled ? 1 : 0, c->cover_females ? 1 : 0, c->cover_males ? 1 : 0,
        c->scan_radius_m, c->scan_interval_ms, c->modesty_action,
        c->default_cover_preset, c->apply_to_player ? 1 : 0, c->respect_dry_run ? 1 : 0,
        c->menu_vk, c->menu_vk, c->open_menu_on_hotkey ? 1 : 0);
    for (int i = 0; i < g_state.disabled_rule_count; i++) {
        fprintf(fp, "%s = 1\n", g_state.disabled_rules[i]);
    }
    fclose(fp);
    int ok = MoveFileExA(tmp_path, g_state.ini_path, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) ? 1 : 0;
    if (ok) g_state.have_ini_mtime = read_file_mtime(g_state.ini_path, &g_state.last_ini_mtime);

    /* Live bridge to VISE Luau (scripts\halal_mod_cfg.luau) when installed next to mods\ */
    char cfg_lua_tmp[FULL_PATH_BUF + 16];
    char cfg_lua_dst[FULL_PATH_BUF];
    snprintf(cfg_lua_dst, sizeof(cfg_lua_dst), "%s\\..\\scripts\\halal_mod_cfg.luau", g_state.mod_dir);
    snprintf(cfg_lua_tmp, sizeof(cfg_lua_tmp), "%s.tmp", cfg_lua_dst);
    FILE *lf = fopen(cfg_lua_tmp, "w");
    if (lf) {
        fprintf(lf,
            "-- Auto-generated live config bridge from halal_mod.dll (v%s)\n"
            "local cfg = {\n"
            "    rev = %lu,\n"
            "    enabled = %s,\n"
            "    dry_run = %s,\n"
            "    log_verbose = %s,\n"
            "    mission_action = \"%s\",\n"
            "    filter_nudity_and_adult = %s,\n"
            "    filter_strip_clubs = %s,\n"
            "    filter_alcohol_scenes = %s,\n"
            "    filter_gambling_scenes = %s,\n"
            "    filter_music_haram = %s,\n"
            "    warn_enabled = %s,\n"
            "    warn_before_cutscenes = %s,\n"
            "    warn_before_checkpoints = %s,\n"
            "    warn_auto_dismiss_s = %d,\n"
            "    warn_fade_during = %s,\n"
            "    modesty_enabled = %s,\n"
            "    cover_females = %s,\n"
            "    cover_males = %s,\n"
            "    modesty_action = \"dress_modest\",\n"
            "    apply_to_player = %s,\n"
            "    scan_radius_m = %.1f,\n"
            "    scan_interval_ms = %d,\n"
            "    last_warning_decision = %ld,\n"
            "}\n"
            "if type(vise) == \"table\" and vise.events and vise.events.emit then\n"
            "    vise.events.emit(\"halal_mod:config\", cfg)\n"
            "end\n"
            "return cfg\n",
            HALAL_MOD_VERSION,
            (unsigned long)GetTickCount(),
            (g_state.enabled && !g_state.paused) ? "true" : "false",
            c->dry_run ? "true" : "false",
            c->log_verbose ? "true" : "false",
            c->mission_action,
            c->filter_nudity_and_adult ? "true" : "false",
            c->filter_strip_clubs ? "true" : "false",
            c->filter_alcohol_scenes ? "true" : "false",
            c->filter_gambling_scenes ? "true" : "false",
            c->filter_music_haram ? "true" : "false",
            c->warn_enabled ? "true" : "false",
            c->warn_before_cutscenes ? "true" : "false",
            c->warn_before_checkpoints ? "true" : "false",
            c->warn_auto_dismiss_s,
            c->warn_fade_during ? "true" : "false",
            c->modesty_enabled ? "true" : "false",
            c->cover_females ? "true" : "false",
            c->cover_males ? "true" : "false",
            c->apply_to_player ? "true" : "false",
            c->scan_radius_m,
            c->scan_interval_ms,
            (long)g_state.warn.last_decision);
        fclose(lf);
        MoveFileExA(cfg_lua_tmp, cfg_lua_dst, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH);
    }
    return ok;
}

static int split_pipe(char *str, char **parts, int max_parts) {
    int count = 0;
    char *p = str;
    while (p && count < max_parts) {
        char *bar = strchr(p, '|');
        if (bar) *bar = '\0';
        parts[count++] = trim(p);
        p = bar ? (bar + 1) : NULL;
    }
    return count;
}

static void load_mission_rules(const char *path) {
    g_state.mission_rule_count = 0;
    FILE *fp = fopen(path, "r");
    if (!fp) return;
    char line[512], section[64] = "";
    while (fgets(line, sizeof(line), fp) && g_state.mission_rule_count < MAX_RULES) {
        char *p = trim(line);
        if (!*p || *p == ';' || *p == '#') continue;
        if (*p == '[') { char *e = strchr(p, ']'); if (e) { *e = '\0'; copy_str(section, sizeof(section), trim(p + 1)); } continue; }
        if (!str_eq_ci(section, "rules")) continue;
        char *eq = strchr(p, '='); if (!eq) continue; *eq = '\0';
        char *id = trim(p), *parts[6] = {0};
        if (split_pipe(eq + 1, parts, 6) < 4) continue;
        MissionRule *r = &g_state.mission_rules[g_state.mission_rule_count++];
        copy_str(r->id, sizeof(r->id), id);
        copy_str(r->category, sizeof(r->category), parts[0]);
        copy_str(r->match_type, sizeof(r->match_type), parts[1]);
        copy_str(r->pattern, sizeof(r->pattern), parts[2]);
        copy_str(r->action, sizeof(r->action), parts[3]);
    }
    fclose(fp);
}

static void load_location_rules(const char *path) {
    g_state.location_rule_count = 0;
    FILE *fp = fopen(path, "r");
    if (!fp) return;
    char line[512], section[64] = "";
    while (fgets(line, sizeof(line), fp) && g_state.location_rule_count < MAX_RULES) {
        char *p = trim(line);
        if (!*p || *p == ';' || *p == '#') continue;
        if (*p == '[') { char *e = strchr(p, ']'); if (e) { *e = '\0'; copy_str(section, sizeof(section), trim(p + 1)); } continue; }
        if (!str_eq_ci(section, "locations")) continue;
        char *eq = strchr(p, '='); if (!eq) continue; *eq = '\0';
        char *name = trim(p), *parts[6] = {0};
        if (split_pipe(eq + 1, parts, 6) < 5) continue;
        LocationRule *r = &g_state.location_rules[g_state.location_rule_count++];
        copy_str(r->name, sizeof(r->name), name);
        copy_str(r->category, sizeof(r->category), parts[0]);
        copy_str(r->match_type, sizeof(r->match_type), parts[1]);
        copy_str(r->value, sizeof(r->value), parts[2]);
        r->radius_m = (float)atof(parts[3]);
        copy_str(r->action, sizeof(r->action), parts[4]);
    }
    fclose(fp);
}

static void load_outfit_keywords(const char *path) {
    g_state.outfit_keyword_count = 0;
    FILE *fp = fopen(path, "r");
    if (!fp) return;
    char line[512], section[64] = "";
    while (fgets(line, sizeof(line), fp) && g_state.outfit_keyword_count < MAX_KEYWORDS) {
        char *p = trim(line);
        if (!*p || *p == ';' || *p == '#') continue;
        if (*p == '[') { char *e = strchr(p, ']'); if (e) { *e = '\0'; copy_str(section, sizeof(section), trim(p + 1)); } continue; }
        if (!str_eq_ci(section, "keywords")) continue;
        char *eq = strchr(p, '='); if (!eq) continue; *eq = '\0';
        OutfitKeyword *kw = &g_state.outfit_keywords[g_state.outfit_keyword_count++];
        copy_str(kw->name, sizeof(kw->name), trim(p));
        copy_str(kw->keyword, sizeof(kw->keyword), trim(eq + 1));
    }
    fclose(fp);
}

static void resolve_mod_dir(HMODULE mod) {
    wchar_t wpath[MAX_PATH_BUF] = {0};
    DWORD n = GetModuleFileNameW(mod, wpath, MAX_PATH_BUF);
    if (n == 0 || n >= MAX_PATH_BUF) { copy_str(g_state.mod_dir, sizeof(g_state.mod_dir), "."); return; }
    char path[MAX_PATH_BUF] = {0};
    WideCharToMultiByte(CP_UTF8, 0, wpath, -1, path, MAX_PATH_BUF, NULL, NULL);
    char *slash = strrchr(path, '\\');
    if (!slash) slash = strrchr(path, '/');
    if (slash) *slash = '\0';
    copy_str(g_state.mod_dir, sizeof(g_state.mod_dir), path);
}

static void detect_sibling_runtimes(void) {
    g_state.has_worldsmith = (GetModuleHandleW(L"worldsmith.dll") != NULL);
    g_state.has_vicehook   = (GetModuleHandleW(L"vicehook.dll") != NULL);
    g_state.has_vise       = (GetModuleHandleW(L"vise-luau.asi") != NULL) ||
                             (GetModuleHandleW(L"vise.dll") != NULL);
}

static void log_status_summary(const char *reason) {
    log_line("INFO",
             "STATUS (%s) | enabled=%ld paused=%ld dry_run=%d | ovl_vis=%ld menu=%ld sel=%ld | warn(en=%d cut=%d cp=%d shown=%ld skip=%ld dis=%ld) | rules(m=%d l=%d o=%d off=%d) | hits(m=%ld o=%ld)",
             reason ? reason : "manual",
             g_state.enabled, g_state.paused, g_state.cfg.dry_run,
             g_state.ovl_visible, g_state.ovl_menu, g_state.ovl_sel,
             g_state.cfg.warn_enabled, g_state.cfg.warn_before_cutscenes,
             g_state.cfg.warn_before_checkpoints,
             g_state.warnings_shown, g_state.warnings_skipped, g_state.warnings_dismissed,
             g_state.mission_rule_count, g_state.location_rule_count,
             g_state.outfit_keyword_count, g_state.disabled_rule_count,
             g_state.mission_hits, g_state.outfit_hits);
}

static void reload_all_files(void) {
    char p[FULL_PATH_BUF];
    EnterCriticalSection(&g_state.state_lock);
    set_default_config(&g_state.cfg);
    snprintf(g_state.ini_path, sizeof(g_state.ini_path), "%s\\halal_mod.ini", g_state.mod_dir);
    load_main_ini(g_state.ini_path, &g_state.cfg);
    g_state.have_ini_mtime = read_file_mtime(g_state.ini_path, &g_state.last_ini_mtime);
    snprintf(g_state.log_path, sizeof(g_state.log_path), "%s\\%s", g_state.mod_dir, g_state.cfg.log_file);
    snprintf(p, sizeof(p), "%s\\rules\\missions.ini", g_state.mod_dir); load_mission_rules(p);
    snprintf(p, sizeof(p), "%s\\rules\\locations.ini", g_state.mod_dir); load_location_rules(p);
    snprintf(p, sizeof(p), "%s\\rules\\outfits.ini", g_state.mod_dir); load_outfit_keywords(p);
    InterlockedExchange(&g_state.enabled, g_state.cfg.enabled ? 1 : 0);
    LeaveCriticalSection(&g_state.state_lock);
}

/* ---------------- Host Game Window Finder (Top-Left Anchoring) ---------------- */

typedef struct { DWORD pid; HWND best; long best_area; } FindHostCtx;

static BOOL CALLBACK enum_host_wnd(HWND hwnd, LPARAM lp) {
    FindHostCtx *ctx = (FindHostCtx *)lp;
    DWORD pid = 0;
    GetWindowThreadProcessId(hwnd, &pid);
    if (pid != ctx->pid) return TRUE;
    if (!IsWindowVisible(hwnd) || IsIconic(hwnd)) return TRUE;
    if (hwnd == g_state.ovl_hwnd || hwnd == g_state.banner_hwnd) return TRUE;
    char cls[64] = {0};
    GetClassNameA(hwnd, cls, sizeof(cls));
    if (strcmp(cls, "HalalModOverlayClass") == 0 ||
        strcmp(cls, "HalalModWarnBannerClass") == 0) return TRUE;
    RECT rc;
    if (!GetClientRect(hwnd, &rc)) return TRUE;
    long w = rc.right - rc.left, h = rc.bottom - rc.top;
    if (w < 320 || h < 200) return TRUE;
    long area = w * h;
    if (area > ctx->best_area) { ctx->best_area = area; ctx->best = hwnd; }
    return TRUE;
}

static HWND find_game_window(void) {
    FindHostCtx ctx = { GetCurrentProcessId(), NULL, 0 };
    EnumWindows(enum_host_wnd, (LPARAM)&ctx);
    return ctx.best;
}

static int is_game_focused(HWND host) {
    if (!host || !IsWindow(host) || IsIconic(host)) return 0;
    HWND fg = GetForegroundWindow();
    if (!fg) return 0;
    if (fg == host || fg == g_state.ovl_hwnd || fg == g_state.banner_hwnd) return 1;
    DWORD fg_pid = 0;
    GetWindowThreadProcessId(fg, &fg_pid);
    return fg_pid == GetCurrentProcessId();
}

/* ---------------- Overlay Menu Data Model ---------------- */

static void add_row(MenuRow *rows, int *n, int max_n, const char *label,
                    const char *val, int is_toggle, int on, int is_sub,
                    int action_id, int locked, const char *hint) {
    if (*n >= max_n) return;
    MenuRow *r = &rows[(*n)++];
    ZeroMemory(r, sizeof(*r));
    copy_str(r->label, sizeof(r->label), label);
    copy_str(r->value, sizeof(r->value), val ? val : "");
    r->is_toggle = is_toggle;
    r->toggle_on = on;
    r->is_submenu = is_sub;
    r->action_id = action_id;
    r->locked = locked;
    copy_str(r->hint, sizeof(r->hint), hint ? hint : "");
}

static const char *menu_title_str(int m) {
    switch (m) {
    case MENU_MAIN:          return "MAIN MENU";
    case MENU_MISSIONS:      return "MISSIONS & CONTENT";
    case MENU_WARNINGS:      return "WARNINGS & SHORTCUTS";
    case MENU_MODESTY:       return "MODESTY & COVER";
    case MENU_MISSION_RULES: return "MISSION RULES";
    case MENU_OUTFIT_RULES:  return "OUTFIT KEYWORDS";
    case MENU_SAFETY:        return "SAFETY & LOGGING";
    default:                 return "HALAL MOD";
    }
}

static int build_menu_rows(MenuRow *rows, int max_n) {
    int n = 0;
    const HalalConfig *c = &g_state.cfg;
    char tmp[64];

    switch (g_state.ovl_menu) {
    case MENU_MAIN:
        add_row(rows, &n, max_n, "Halal Mod", "", 1, g_state.enabled && !g_state.paused, 0, 1, 0, "Master ON/OFF switch (Shift+MenuKey)");
        add_row(rows, &n, max_n, "Dry-Run (Log Only)", "", 1, c->dry_run, 0, 2, 0, "Log matches without altering scenes/outfits");
        add_row(rows, &n, max_n, "Missions & Content", "", 0, 0, 1, 10, 0, "Toggle all 8 haram categories & action");
        add_row(rows, &n, max_n, "Warnings & Shortcuts", "", 0, 0, 1, 11, 0, "Pre-cutscene/checkpoint warning settings");
        add_row(rows, &n, max_n, "Modesty & Cover", "", 0, 0, 1, 12, 0, "Female bikini/minimal-clothing cover options");
        snprintf(tmp, sizeof(tmp), "%d", g_state.mission_rule_count);
        add_row(rows, &n, max_n, "Individual Mission Rules", tmp, 0, 0, 1, 13, 0, "Toggle individual mission/checkpoint rules");
        snprintf(tmp, sizeof(tmp), "%d", g_state.outfit_keyword_count);
        add_row(rows, &n, max_n, "Individual Outfit Keywords", tmp, 0, 0, 1, 14, 0, "Toggle individual swimwear/bikini keywords");
        add_row(rows, &n, max_n, "Safety & Logging", "", 0, 0, 1, 15, 0, "Hotkeys, verified-native guard & shield cap");
        add_row(rows, &n, max_n, "Preview Warning Banner", "TEST", 0, 0, 0, 20, 0, "Pop sample cutscene warning to test Skip/Dismiss");
        add_row(rows, &n, max_n, "Save Settings Now", "INI", 0, 0, 0, 21, 0, "Write halal_mod.ini (never touches saves)");
        add_row(rows, &n, max_n, "Reset Safe Defaults", "", 0, 0, 0, 22, 0, "Restore dry-run safe defaults");
        add_row(rows, &n, max_n, "Close Overlay Menu", vk_short_name(c->menu_vk), 0, 0, 0, 99, 0, "Hide overlay & restore game input");
        break;

    case MENU_MISSIONS:
        add_row(rows, &n, max_n, "Action", c->mission_action, 0, 0, 0, 100, 0, "Left/Right to cycle cutscene action");
        add_row(rows, &n, max_n, "Nudity & Adult", "", 1, c->filter_nudity_and_adult, 0, 101, 0, "Filter explicit adult & nudity scenes");
        add_row(rows, &n, max_n, "Strip Clubs", "", 1, c->filter_strip_clubs, 0, 102, 0, "Filter strip club / dancer venues");
        add_row(rows, &n, max_n, "Alcohol & Bars", "", 1, c->filter_alcohol_scenes, 0, 103, 0, "Filter drinking & bar minigames");
        add_row(rows, &n, max_n, "Gambling & Casinos", "", 1, c->filter_gambling_scenes, 0, 104, 0, "Filter casino, poker, roulette & slots");
        add_row(rows, &n, max_n, "Drugs & Substances", "", 1, c->filter_drugs_scenes, 0, 105, 0, "Filter drug-related sequences");
        add_row(rows, &n, max_n, "Profanity Subtitles", "", 1, c->filter_profanity_subtitles, 0, 106, 0, "Filter strong language subtitles");
        add_row(rows, &n, max_n, "Music / Radio", "", 1, c->filter_music_haram, 0, 107, 0, "Filter music/radio tracks");
        add_row(rows, &n, max_n, "Violence / Crime", "", 1, c->filter_violence_crimes, 0, 108, 0, "Filter violent/crime sequences");
        add_row(rows, &n, max_n, "< Back", "", 0, 0, 0, 98, 0, "Return to Main Menu");
        break;

    case MENU_WARNINGS:
        add_row(rows, &n, max_n, "Warnings Enabled", "", 1, c->warn_enabled, 0, 200, 0, "Show warnings before haram scenes");
        add_row(rows, &n, max_n, "Before Cutscenes", "", 1, c->warn_before_cutscenes, 0, 201, 0, "Warn before flagged cutscenes");
        add_row(rows, &n, max_n, "Before Checkpoints", "", 1, c->warn_before_checkpoints, 0, 202, 0, "Warn before flagged mission checkpoints");
        add_row(rows, &n, max_n, "Show Warning Banner", "", 1, c->warn_show_banner, 0, 203, 0, "Display top-center warning banner");
        add_row(rows, &n, max_n, "Fade During Warning", "", 1, c->warn_fade_during, 0, 204, 0, "Fade black during live VISE warnings");
        add_row(rows, &n, max_n, "Skip Shortcut", vk_short_name(c->warn_skip_vk), 0, 0, 0, 205, 0, "Left/Right to change Skip key");
        add_row(rows, &n, max_n, "Dismiss Shortcut", vk_short_name(c->warn_dismiss_vk), 0, 0, 0, 206, 0, "Left/Right to change Dismiss key");
        snprintf(tmp, sizeof(tmp), "%ds", c->warn_auto_dismiss_s);
        add_row(rows, &n, max_n, "Auto-Dismiss", tmp, 0, 0, 0, 207, 0, "Seconds before warning auto-resolves");
        add_row(rows, &n, max_n, "On Timeout", c->warn_default_on_timeout, 0, 0, 0, 208, 0, "Default action when countdown ends");
        add_row(rows, &n, max_n, "Preview Warning Banner", "TEST", 0, 0, 0, 20, 0, "Test banner & Skip/Dismiss shortcuts");
        add_row(rows, &n, max_n, "< Back", "", 0, 0, 0, 98, 0, "Return to Main Menu");
        break;

    case MENU_MODESTY:
        add_row(rows, &n, max_n, "Modest Clothes (All)", "", 1, c->modesty_enabled, 0, 300, 0, "Auto-dress underdressed NPCs modestly");
        add_row(rows, &n, max_n, "Modest Female NPCs", "", 1, c->cover_females, 0, 301, 0, "Hoodie/sweatshirt + long pants for women");
        add_row(rows, &n, max_n, "Modest Male NPCs", "", 1, c->cover_males, 0, 302, 0, "Hoodie/sweatshirt + long pants for men");
        snprintf(tmp, sizeof(tmp), "%.0fm", c->scan_radius_m);
        add_row(rows, &n, max_n, "Scan Radius", tmp, 0, 0, 0, 305, 0, "Distance around player to cover NPCs");
        snprintf(tmp, sizeof(tmp), "%dms", c->scan_interval_ms);
        add_row(rows, &n, max_n, "Scan Interval", tmp, 0, 0, 0, 306, 0, "Milliseconds between NPC checks");
        add_row(rows, &n, max_n, "< Back", "", 0, 0, 0, 98, 0, "Return to Main Menu");
        break;

    case MENU_MISSION_RULES:
        for (int i = 0; i < g_state.mission_rule_count && n < max_n - 1; i++) {
            const MissionRule *r = &g_state.mission_rules[i];
            add_row(rows, &n, max_n, r->id, "", 1, !is_rule_disabled("mission", r->id), 0, 1000 + i, 0, r->category);
        }
        add_row(rows, &n, max_n, "< Back", "", 0, 0, 0, 98, 0, "Return to Main Menu");
        break;

    case MENU_OUTFIT_RULES:
        for (int i = 0; i < g_state.outfit_keyword_count && n < max_n - 1; i++) {
            const OutfitKeyword *kw = &g_state.outfit_keywords[i];
            add_row(rows, &n, max_n, kw->name, "", 1, !is_rule_disabled("outfit", kw->name), 0, 2000 + i, 0, kw->keyword);
        }
        add_row(rows, &n, max_n, "< Back", "", 0, 0, 0, 98, 0, "Return to Main Menu");
        break;

    case MENU_SAFETY:
        add_row(rows, &n, max_n, "Verbose Logging", "", 1, c->log_verbose, 0, 400, 0, "Write detailed matches to halal_mod.log");
        add_row(rows, &n, max_n, "Verified Natives Only", "", 1, c->require_verified_natives, 0, 401, 0, "Fail closed if native hash is nil");
        add_row(rows, &n, max_n, "Menu Hotkey", vk_short_name(c->menu_vk), 0, 0, 0, 402, 0, "Left/Right to change overlay toggle key");
        snprintf(tmp, sizeof(tmp), "%ds", c->max_shield_duration_ms / 1000);
        add_row(rows, &n, max_n, "Max Shield Time", tmp, 0, 0, 0, 403, 0, "Auto-restore fade cap (anti soft-lock)");
        add_row(rows, &n, max_n, "Saves Read-Only", "LOCKED", 1, 1, 0, 404, 1, "Always enforced to protect your progress");
        add_row(rows, &n, max_n, "< Back", "", 0, 0, 0, 98, 0, "Return to Main Menu");
        break;
    }
    return n;
}

static void show_overlay_internal(int visible);
static void trigger_preview_warning_internal(void);

static void clamp_overlay_scroll(int count) {
    if (count <= 0) { g_state.ovl_sel = 0; g_state.ovl_scroll = 0; return; }
    if (g_state.ovl_sel < 0) g_state.ovl_sel = count - 1;
    if (g_state.ovl_sel >= count) g_state.ovl_sel = 0;
    if (g_state.ovl_sel < g_state.ovl_scroll) g_state.ovl_scroll = g_state.ovl_sel;
    if (g_state.ovl_sel >= g_state.ovl_scroll + OVL_MAX_VISIBLE)
        g_state.ovl_scroll = g_state.ovl_sel - OVL_MAX_VISIBLE + 1;
    if (g_state.ovl_scroll < 0) g_state.ovl_scroll = 0;
    g_state.ovl_row_count = count;
}

static void activate_overlay_row(int dir) {
    EnterCriticalSection(&g_state.state_lock);
    MenuRow rows[MAX_RULES + 8];
    int count = build_menu_rows(rows, MAX_RULES + 8);
    clamp_overlay_scroll(count);
    if (count <= 0) { LeaveCriticalSection(&g_state.state_lock); return; }
    int act = rows[g_state.ovl_sel].action_id;
    int dirty = 0;
    int open_preview = 0;
    int close_ovl = 0;
    HalalConfig *c = &g_state.cfg;

    switch (act) {
    case 1: {
        LONG next = (g_state.enabled && !g_state.paused) ? 0 : 1;
        InterlockedExchange(&g_state.enabled, next);
        InterlockedExchange(&g_state.paused, 0);
        c->enabled = (int)next;
        dirty = 1;
        set_toast(next ? "Halal Mod: ENABLED" : "Halal Mod: DISABLED");
        break;
    }
    case 2: c->dry_run = !c->dry_run; dirty = 1; break;
    case 10: g_state.ovl_menu = MENU_MISSIONS; g_state.ovl_sel = 0; g_state.ovl_scroll = 0; break;
    case 11: g_state.ovl_menu = MENU_WARNINGS; g_state.ovl_sel = 0; g_state.ovl_scroll = 0; break;
    case 12: g_state.ovl_menu = MENU_MODESTY; g_state.ovl_sel = 0; g_state.ovl_scroll = 0; break;
    case 13: g_state.ovl_menu = MENU_MISSION_RULES; g_state.ovl_sel = 0; g_state.ovl_scroll = 0; break;
    case 14: g_state.ovl_menu = MENU_OUTFIT_RULES; g_state.ovl_sel = 0; g_state.ovl_scroll = 0; break;
    case 15: g_state.ovl_menu = MENU_SAFETY; g_state.ovl_sel = 0; g_state.ovl_scroll = 0; break;
    case 20: open_preview = 1; break;
    case 21: dirty = 1; set_toast("Saved halal_mod.ini"); break;
    case 22:
        set_default_config(c);
        g_state.disabled_rule_count = 0;
        InterlockedExchange(&g_state.enabled, 1);
        InterlockedExchange(&g_state.paused, 0);
        dirty = 1;
        set_toast("Safe defaults restored");
        break;
    case 98: g_state.ovl_menu = MENU_MAIN; g_state.ovl_sel = 0; g_state.ovl_scroll = 0; break;
    case 99: close_ovl = 1; break;

    case 100: cycle_str(c->mission_action, sizeof(c->mission_action), MISSION_ACTIONS, 4, dir); dirty = 1; break;
    case 101: c->filter_nudity_and_adult = !c->filter_nudity_and_adult; dirty = 1; break;
    case 102: c->filter_strip_clubs = !c->filter_strip_clubs; dirty = 1; break;
    case 103: c->filter_alcohol_scenes = !c->filter_alcohol_scenes; dirty = 1; break;
    case 104: c->filter_gambling_scenes = !c->filter_gambling_scenes; dirty = 1; break;
    case 105: c->filter_drugs_scenes = !c->filter_drugs_scenes; dirty = 1; break;
    case 106: c->filter_profanity_subtitles = !c->filter_profanity_subtitles; dirty = 1; break;
    case 107: c->filter_music_haram = !c->filter_music_haram; dirty = 1; break;
    case 108: c->filter_violence_crimes = !c->filter_violence_crimes; dirty = 1; break;

    case 200: c->warn_enabled = !c->warn_enabled; dirty = 1; break;
    case 201: c->warn_before_cutscenes = !c->warn_before_cutscenes; dirty = 1; break;
    case 202: c->warn_before_checkpoints = !c->warn_before_checkpoints; dirty = 1; break;
    case 203: c->warn_show_banner = !c->warn_show_banner; dirty = 1; break;
    case 204: c->warn_fade_during = !c->warn_fade_during; dirty = 1; break;
    case 205: c->warn_skip_vk = cycle_int(c->warn_skip_vk, SKIP_VKS, 5, dir); dirty = 1; break;
    case 206: c->warn_dismiss_vk = cycle_int(c->warn_dismiss_vk, DISMISS_VKS, 5, dir); dirty = 1; break;
    case 207: c->warn_auto_dismiss_s = cycle_int(c->warn_auto_dismiss_s, TIMEOUT_VALS, 6, dir); dirty = 1; break;
    case 208: cycle_str(c->warn_default_on_timeout, sizeof(c->warn_default_on_timeout), TIMEOUT_ACTS, 2, dir); dirty = 1; break;

    case 300: c->modesty_enabled = !c->modesty_enabled; dirty = 1; break;
    case 301: c->cover_females = !c->cover_females; dirty = 1; break;
    case 302: c->cover_males = !c->cover_males; dirty = 1; break;
    case 305: c->scan_radius_m = cycle_float(c->scan_radius_m, RADIUS_VALS, 6, dir); dirty = 1; break;
    case 306: c->scan_interval_ms = cycle_int(c->scan_interval_ms, INTERVAL_VALS, 4, dir); dirty = 1; break;

    case 400: c->log_verbose = !c->log_verbose; dirty = 1; break;
    case 401: c->require_verified_natives = !c->require_verified_natives; dirty = 1; break;
    case 402: c->menu_vk = cycle_int(c->menu_vk, MENU_VKS, 5, dir); dirty = 1; break;
    case 403: c->max_shield_duration_ms = cycle_int(c->max_shield_duration_ms, SHIELD_VALS, 4, dir); dirty = 1; break;
    case 404: set_toast("Saves are always read-only"); break;

    default:
        if (act >= 1000 && act < 1000 + g_state.mission_rule_count) {
            toggle_disabled_rule("mission", g_state.mission_rules[act - 1000].id);
            dirty = 1;
        } else if (act >= 2000 && act < 2000 + g_state.outfit_keyword_count) {
            toggle_disabled_rule("outfit", g_state.outfit_keywords[act - 2000].name);
            dirty = 1;
        }
        break;
    }

    if (dirty) {
        save_main_ini_locked();
        if (!g_state.ovl_toast[0] || GetTickCount() > g_state.ovl_toast_until) {
            set_toast("Saved");
        }
    }
    LeaveCriticalSection(&g_state.state_lock);

    if (open_preview) trigger_preview_warning_internal();
    if (close_ovl) show_overlay_internal(0);
    else if (g_state.ovl_hwnd) PostMessageA(g_state.ovl_hwnd, WM_HALAL_OVL_SYNC, 0, 0);
}

/* ---------------- Low-Level Input Blocker (Active ONLY While Overlay Open) ---------------- */

static int is_blocked_gameplay_vk(DWORD vk) {
    switch (vk) {
    /* Overlay navigation (routed to overlay via WM_HALAL_KEY_CMD) */
    case VK_UP: case VK_DOWN: case VK_LEFT: case VK_RIGHT:
    case VK_RETURN: case VK_BACK: case VK_ESCAPE:
    /* Common GTA VI gameplay / movement / action keys blocked while menu is open */
    case 'W': case 'A': case 'S': case 'D':
    case 'Q': case 'E': case 'F': case 'R': case 'X': case 'C': case 'V':
    case 'M': case 'G': case 'H': case 'I': case 'J': case 'K': case 'L':
    case VK_SPACE: case VK_TAB: case VK_CAPITAL:
    case '1': case '2': case '3': case '4': case '5':
    case '6': case '7': case '8': case '9': case '0':
        return 1;
    default:
        return 0;
    }
}

static LRESULT CALLBACK ll_kb_proc(int code, WPARAM wp, LPARAM lp) {
    if (code == HC_ACTION && g_state.ovl_visible) {
        KBDLLHOOKSTRUCT *kb = (KBDLLHOOKSTRUCT *)lp;
        HWND host = g_state.host_hwnd;
        /* Ignore injected events and let everything pass when game isn't focused */
        if (!(kb->flags & LLKHF_INJECTED) && is_game_focused(host)) {
            int is_down = (wp == WM_KEYDOWN || wp == WM_SYSKEYDOWN);
            DWORD vk = kb->vkCode;
            /* Always allow Menu toggle key, Skip/Dismiss warning keys, and Alt-Tab */
            if (vk == (DWORD)g_state.cfg.menu_vk ||
                vk == (DWORD)g_state.cfg.warn_skip_vk ||
                vk == (DWORD)g_state.cfg.warn_dismiss_vk ||
                (vk == VK_TAB && (GetAsyncKeyState(VK_MENU) & 0x8000))) {
                return CallNextHookEx(g_state.kb_hook, code, wp, lp);
            }
            if (is_blocked_gameplay_vk(vk)) {
                if (is_down && g_state.ovl_hwnd) {
                    int cmd = 0;
                    if (vk == VK_UP) cmd = KCMD_UP;
                    else if (vk == VK_DOWN) cmd = KCMD_DOWN;
                    else if (vk == VK_LEFT) cmd = KCMD_LEFT;
                    else if (vk == VK_RIGHT) cmd = KCMD_RIGHT;
                    else if (vk == VK_RETURN) cmd = KCMD_ENTER;
                    else if (vk == VK_BACK || vk == VK_ESCAPE) cmd = KCMD_BACK;
                    if (cmd) PostMessageA(g_state.ovl_hwnd, WM_HALAL_KEY_CMD, (WPARAM)cmd, 0);
                }
                /* Swallow key so it NEVER reaches GTA VI while menu is open! */
                return 1;
            }
        }
    }
    return CallNextHookEx(g_state.kb_hook, code, wp, lp);
}

static LRESULT CALLBACK ll_mouse_proc(int code, WPARAM wp, LPARAM lp) {
    if (code == HC_ACTION && g_state.ovl_visible && g_state.ovl_hwnd) {
        MSLLHOOKSTRUCT *ms = (MSLLHOOKSTRUCT *)lp;
        if (!(ms->flags & LLMHF_INJECTED) && is_game_focused(g_state.host_hwnd)) {
            /* Swallow clicks & wheel outside our overlay/banner so game doesn't shoot/punch/zoom */
            if (wp == WM_LBUTTONDOWN || wp == WM_LBUTTONUP ||
                wp == WM_RBUTTONDOWN || wp == WM_RBUTTONUP ||
                wp == WM_MBUTTONDOWN || wp == WM_MBUTTONUP ||
                wp == WM_MOUSEWHEEL) {
                RECT r_ovl = {0}, r_bn = {0};
                int in_ovl = 0, in_bn = 0;
                if (GetWindowRect(g_state.ovl_hwnd, &r_ovl)) {
                    in_ovl = PtInRect(&r_ovl, ms->pt);
                }
                if (g_state.warn.active && g_state.banner_hwnd &&
                    IsWindowVisible(g_state.banner_hwnd) &&
                    GetWindowRect(g_state.banner_hwnd, &r_bn)) {
                    in_bn = PtInRect(&r_bn, ms->pt);
                }
                if (!in_ovl && !in_bn) {
                    return 1;
                }
            }
        }
    }
    return CallNextHookEx(g_state.mouse_hook, code, wp, lp);
}

static void sync_input_hooks_on_ui_thread(void) {
    int want = (g_state.ovl_visible && g_state.host_hwnd && is_game_focused(g_state.host_hwnd)) ? 1 : 0;
    if (want) {
        if (!g_state.kb_hook)
            g_state.kb_hook = SetWindowsHookExW(WH_KEYBOARD_LL, ll_kb_proc, g_state.self_module, 0);
        if (!g_state.mouse_hook)
            g_state.mouse_hook = SetWindowsHookExW(WH_MOUSE_LL, ll_mouse_proc, g_state.self_module, 0);
    } else {
        if (g_state.kb_hook) { UnhookWindowsHookEx(g_state.kb_hook); g_state.kb_hook = NULL; }
        if (g_state.mouse_hook) { UnhookWindowsHookEx(g_state.mouse_hook); g_state.mouse_hook = NULL; }
    }
}

/* ---------------- Overlay & Banner Shared UI Thread ---------------- */

static void resolve_warning_internal(int decision, const char *source);

static LRESULT CALLBACK overlay_wnd_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
    case WM_HALAL_SYNC_HOOK:
        sync_input_hooks_on_ui_thread();
        return 0;

    case WM_HALAL_KEY_CMD: {
        int cmd = (int)wp;
        if (!g_state.ovl_visible) return 0;
        if (cmd == KCMD_UP) {
            InterlockedDecrement(&g_state.ovl_sel);
            PostMessageA(hwnd, WM_HALAL_OVL_SYNC, 0, 0);
        } else if (cmd == KCMD_DOWN) {
            InterlockedIncrement(&g_state.ovl_sel);
            PostMessageA(hwnd, WM_HALAL_OVL_SYNC, 0, 0);
        } else if (cmd == KCMD_LEFT) {
            activate_overlay_row(-1);
        } else if (cmd == KCMD_RIGHT || cmd == KCMD_ENTER) {
            activate_overlay_row(1);
        } else if (cmd == KCMD_BACK) {
            if (g_state.ovl_menu != MENU_MAIN) {
                g_state.ovl_menu = MENU_MAIN;
                g_state.ovl_sel = 0;
                g_state.ovl_scroll = 0;
                PostMessageA(hwnd, WM_HALAL_OVL_SYNC, 0, 0);
            } else {
                show_overlay_internal(0);
            }
        }
        return 0;
    }

    case WM_HALAL_OVL_SYNC: {
        sync_input_hooks_on_ui_thread();
        if (!g_state.ovl_visible) {
            ShowWindow(hwnd, SW_HIDE);
            return 0;
        }
        EnterCriticalSection(&g_state.state_lock);
        MenuRow rows[MAX_RULES + 8];
        int count = build_menu_rows(rows, MAX_RULES + 8);
        clamp_overlay_scroll(count);
        int vis = (count < OVL_MAX_VISIBLE) ? count : OVL_MAX_VISIBLE;
        int win_h = OVL_HEADER_H + OVL_SUBHDR_H + (vis * OVL_ROW_H) + OVL_FOOTER_H;
        LeaveCriticalSection(&g_state.state_lock);

        int x = OVL_MARGIN_X, y = OVL_MARGIN_Y;
        HWND host = find_game_window();
        if (host) {
            POINT pt = { 0, 0 };
            if (ClientToScreen(host, &pt)) { x = pt.x + OVL_MARGIN_X; y = pt.y + OVL_MARGIN_Y; }
        }
        SetWindowPos(hwnd, HWND_TOPMOST, x, y, OVL_WIDTH, win_h,
                     SWP_NOACTIVATE | SWP_SHOWWINDOW);
        InvalidateRect(hwnd, NULL, FALSE);
        return 0;
    }

    case WM_MOUSEMOVE: {
        int my = GET_Y_LPARAM(lp);
        int y0 = OVL_HEADER_H + OVL_SUBHDR_H;
        if (my >= y0) {
            int row = (my - y0) / OVL_ROW_H + g_state.ovl_scroll;
            if (row >= 0 && row < g_state.ovl_row_count && row != g_state.ovl_sel) {
                g_state.ovl_sel = row;
                InvalidateRect(hwnd, NULL, FALSE);
            }
        }
        return 0;
    }

    case WM_LBUTTONDOWN: {
        int my = GET_Y_LPARAM(lp);
        int y0 = OVL_HEADER_H + OVL_SUBHDR_H;
        if (my >= y0) {
            int row = (my - y0) / OVL_ROW_H + g_state.ovl_scroll;
            if (row >= 0 && row < g_state.ovl_row_count) {
                g_state.ovl_sel = row;
                activate_overlay_row(1);
            }
        }
        return 0;
    }

    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC hdc = BeginPaint(hwnd, &ps);

        EnterCriticalSection(&g_state.state_lock);
        MenuRow rows[MAX_RULES + 8];
        int count = build_menu_rows(rows, MAX_RULES + 8);
        clamp_overlay_scroll(count);
        int vis = (count < OVL_MAX_VISIBLE) ? count : OVL_MAX_VISIBLE;
        int total_h = OVL_HEADER_H + OVL_SUBHDR_H + (vis * OVL_ROW_H) + OVL_FOOTER_H;
        int cur_menu = (int)g_state.ovl_menu;
        int cur_sel = (int)g_state.ovl_sel;
        int cur_scroll = (int)g_state.ovl_scroll;
        int dry = g_state.cfg.dry_run;
        char hk[16];
        copy_str(hk, sizeof(hk), vk_short_name(g_state.cfg.menu_vk));
        char toast[96] = "";
        if (g_state.ovl_toast[0] && GetTickCount() < g_state.ovl_toast_until) {
            copy_str(toast, sizeof(toast), g_state.ovl_toast);
        }
        LeaveCriticalSection(&g_state.state_lock);

        HDC mem = CreateCompatibleDC(hdc);
        HBITMAP bmp = CreateCompatibleBitmap(hdc, OVL_WIDTH, total_h);
        HBITMAP old_bmp = (HBITMAP)SelectObject(mem, bmp);

        /* Base dark body */
        RECT rc_all = { 0, 0, OVL_WIDTH, total_h };
        FillRect(mem, &rc_all, g_state.br_bg);

        /* Emerald header */
        RECT rc_hdr = { 0, 0, OVL_WIDTH, OVL_HEADER_H };
        FillRect(mem, &rc_hdr, g_state.br_header);
        RECT rc_bar = { 0, 0, 5, OVL_HEADER_H };
        FillRect(mem, &rc_bar, g_state.br_accent);

        SetBkMode(mem, TRANSPARENT);
        SelectObject(mem, g_state.f_title);
        SetTextColor(mem, RGB(255, 255, 255));
        TextOutA(mem, 16, 12, "HALAL MOD", 9);

        SelectObject(mem, g_state.f_small);
        SetTextColor(mem, RGB(180, 232, 208));
        char ver[64];
        snprintf(ver, sizeof(ver), "v%s  •  %s", HALAL_MOD_VERSION, dry ? "DRY-RUN" : "LIVE");
        TextOutA(mem, 17, 42, ver, (int)strlen(ver));

        /* Subheader breadcrumb */
        RECT rc_sub = { 0, OVL_HEADER_H, OVL_WIDTH, OVL_HEADER_H + OVL_SUBHDR_H };
        FillRect(mem, &rc_sub, g_state.br_subhdr);
        SelectObject(mem, g_state.f_sub);
        SetTextColor(mem, RGB(195, 222, 210));
        const char *mtitle = menu_title_str(cur_menu);
        TextOutA(mem, 14, OVL_HEADER_H + 5, mtitle, (int)strlen(mtitle));
        char counter[32];
        snprintf(counter, sizeof(counter), "%d / %d", count > 0 ? cur_sel + 1 : 0, count);
        SIZE sz = {0};
        GetTextExtentPoint32A(mem, counter, (int)strlen(counter), &sz);
        TextOutA(mem, OVL_WIDTH - sz.cx - 12, OVL_HEADER_H + 5, counter, (int)strlen(counter));

        /* Rows */
        int y = OVL_HEADER_H + OVL_SUBHDR_H;
        for (int i = 0; i < vis; i++) {
            int idx = cur_scroll + i;
            const MenuRow *r = &rows[idx];
            int sel = (idx == cur_sel);
            RECT rc_row = { 0, y, OVL_WIDTH, y + OVL_ROW_H };
            if (sel) {
                FillRect(mem, &rc_row, g_state.br_sel);
                RECT rc_l = { 0, y, 4, y + OVL_ROW_H };
                FillRect(mem, &rc_l, g_state.br_accent);
            }
            SelectObject(mem, sel ? g_state.f_row_bold : g_state.f_row);
            SetTextColor(mem, sel ? RGB(255, 255, 255) : RGB(222, 228, 232));
            TextOutA(mem, 14, y + 6, r->label, (int)strlen(r->label));

            if (r->is_toggle) {
                const char *txt = r->locked ? "LOCKED" : (r->toggle_on ? "ON" : "OFF");
                RECT pill = { OVL_WIDTH - 64, y + 5, OVL_WIDTH - 12, y + OVL_ROW_H - 5 };
                FillRect(mem, &pill, r->toggle_on ? g_state.br_pill_on : g_state.br_pill_off);
                SelectObject(mem, g_state.f_small);
                SetTextColor(mem, RGB(255, 255, 255));
                DrawTextA(mem, txt, -1, &pill, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
            } else if (r->is_submenu) {
                char rhs[80];
                if (r->value[0]) snprintf(rhs, sizeof(rhs), "%s  >", r->value);
                else copy_str(rhs, sizeof(rhs), ">");
                SelectObject(mem, g_state.f_small);
                SetTextColor(mem, sel ? RGB(150, 235, 195) : RGB(155, 175, 185));
                GetTextExtentPoint32A(mem, rhs, (int)strlen(rhs), &sz);
                TextOutA(mem, OVL_WIDTH - sz.cx - 12, y + 7, rhs, (int)strlen(rhs));
            } else if (r->value[0]) {
                char rhs[96];
                snprintf(rhs, sizeof(rhs), "< %s >", r->value);
                SelectObject(mem, g_state.f_small);
                SetTextColor(mem, sel ? RGB(255, 220, 125) : RGB(180, 200, 210));
                GetTextExtentPoint32A(mem, rhs, (int)strlen(rhs), &sz);
                TextOutA(mem, OVL_WIDTH - sz.cx - 12, y + 7, rhs, (int)strlen(rhs));
            }
            y += OVL_ROW_H;
        }

        /* Footer: hint + controls */
        RECT rc_ft = { 0, y, OVL_WIDTH, total_h };
        FillRect(mem, &rc_ft, g_state.br_subhdr);
        RECT rc_sep = { 0, y, OVL_WIDTH, y + 1 };
        FillRect(mem, &rc_sep, g_state.br_accent);

        SelectObject(mem, g_state.f_small);
        const char *hint = toast[0] ? toast : (count > 0 ? rows[cur_sel].hint : "");
        SetTextColor(mem, toast[0] ? RGB(130, 235, 178) : RGB(210, 220, 226));
        TextOutA(mem, 12, y + 7, hint, (int)strlen(hint));

        char ctrl[128];
        snprintf(ctrl, sizeof(ctrl), "Up/Dn:Move  Lt/Rt/Ent:Change  Bksp:Back  %s:Close", hk);
        SetTextColor(mem, RGB(145, 160, 170));
        TextOutA(mem, 12, y + 26, ctrl, (int)strlen(ctrl));

        /* Crisp outer border */
        FrameRect(mem, &rc_all, g_state.br_accent);

        BitBlt(hdc, 0, 0, OVL_WIDTH, total_h, mem, 0, 0, SRCCOPY);
        SelectObject(mem, old_bmp);
        DeleteObject(bmp);
        DeleteDC(mem);
        EndPaint(hwnd, &ps);
        return 0;
    }
    }
    return DefWindowProcA(hwnd, msg, wp, lp);
}

static LRESULT CALLBACK banner_wnd_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
    case WM_CREATE: {
        char btn_skip[64], btn_dis[64];
        snprintf(btn_skip, sizeof(btn_skip), "Skip [%s]", vk_short_name(g_state.cfg.warn_skip_vk));
        snprintf(btn_dis, sizeof(btn_dis), "Dismiss [%s]", vk_short_name(g_state.cfg.warn_dismiss_vk));
        HWND b1 = CreateWindowExA(0, "BUTTON", btn_skip, WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
                                  312, 62, 114, 28, hwnd, (HMENU)(INT_PTR)WARN_BTN_SKIP,
                                  g_state.self_module, NULL);
        HWND b2 = CreateWindowExA(0, "BUTTON", btn_dis, WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
                                  434, 62, 118, 28, hwnd, (HMENU)(INT_PTR)WARN_BTN_DISMISS,
                                  g_state.self_module, NULL);
        if (g_state.f_small) {
            SendMessageA(b1, WM_SETFONT, (WPARAM)g_state.f_small, TRUE);
            SendMessageA(b2, WM_SETFONT, (WPARAM)g_state.f_small, TRUE);
        }
        return 0;
    }
    case WM_HALAL_SHOW_WARN: {
        char btn_skip[64], btn_dis[64];
        snprintf(btn_skip, sizeof(btn_skip), "Skip [%s]", vk_short_name(g_state.cfg.warn_skip_vk));
        snprintf(btn_dis, sizeof(btn_dis), "Dismiss [%s]", vk_short_name(g_state.cfg.warn_dismiss_vk));
        SetDlgItemTextA(hwnd, WARN_BTN_SKIP, btn_skip);
        SetDlgItemTextA(hwnd, WARN_BTN_DISMISS, btn_dis);
        /* Anchor top-center relative to game window */
        HWND host = find_game_window();
        int x = (GetSystemMetrics(SM_CXSCREEN) - 568) / 2;
        int y = 26;
        if (host) {
            RECT rc; POINT pt = { 0, 0 };
            if (GetClientRect(host, &rc) && ClientToScreen(host, &pt)) {
                x = pt.x + ((rc.right - rc.left) - 568) / 2;
                y = pt.y + 20;
            }
        }
        SetTimer(hwnd, WARN_TIMER_ID, 250, NULL);
        SetWindowPos(hwnd, HWND_TOPMOST, x, y, 568, 102, SWP_NOACTIVATE | SWP_SHOWWINDOW);
        InvalidateRect(hwnd, NULL, TRUE);
        return 0;
    }
    case WM_HALAL_HIDE_WARN:
        KillTimer(hwnd, WARN_TIMER_ID);
        ShowWindow(hwnd, SW_HIDE);
        return 0;
    case WM_TIMER:
        if (wp == WARN_TIMER_ID) {
            if (!g_state.warn.active) { KillTimer(hwnd, WARN_TIMER_ID); ShowWindow(hwnd, SW_HIDE); return 0; }
            DWORD elapsed_ms = GetTickCount() - g_state.warn.started_tick;
            if ((int)(elapsed_ms / 1000) >= g_state.warn.timeout_s) {
                int def_dec = str_eq_ci(g_state.cfg.warn_default_on_timeout, "skip")
                              ? WARN_DECISION_SKIP : WARN_DECISION_DISMISS;
                resolve_warning_internal(def_dec, "timeout");
                return 0;
            }
            InvalidateRect(hwnd, NULL, FALSE);
        }
        return 0;
    case WM_COMMAND:
        if (LOWORD(wp) == WARN_BTN_SKIP) resolve_warning_internal(WARN_DECISION_SKIP, "button");
        else if (LOWORD(wp) == WARN_BTN_DISMISS) resolve_warning_internal(WARN_DECISION_DISMISS, "button");
        return 0;
    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC hdc = BeginPaint(hwnd, &ps);
        RECT rc = { 0, 0, 568, 102 };
        FillRect(hdc, &rc, g_state.br_warn_bg);
        RECT bar = { 0, 0, 8, 102 };
        FillRect(hdc, &bar, g_state.br_warn_accent);
        FrameRect(hdc, &rc, g_state.br_warn_accent);
        SetBkMode(hdc, TRANSPARENT);
        char heading[128], detail[320], foot[192];
        DWORD elapsed_s = (GetTickCount() - g_state.warn.started_tick) / 1000;
        int remain_s = g_state.warn.timeout_s - (int)elapsed_s;
        if (remain_s < 0) remain_s = 0;
        EnterCriticalSection(&g_state.state_lock);
        const char *k = str_eq_ci(g_state.warn.kind, "checkpoint") ? "CHECKPOINT WARNING" : "CUTSCENE WARNING";
        snprintf(heading, sizeof(heading), "HALAL MOD  •  %s", k);
        snprintf(detail, sizeof(detail), "Category: %s  |  Scene: %s",
                 g_state.warn.category[0] ? g_state.warn.category : "haram_content",
                 g_state.warn.label[0] ? g_state.warn.label : "upcoming_scene");
        snprintf(foot, sizeof(foot), "Auto-%s in %ds  •  Shortcuts: %s=Skip, %s=Dismiss",
                 str_eq_ci(g_state.cfg.warn_default_on_timeout, "skip") ? "skip" : "dismiss",
                 remain_s, vk_short_name(g_state.cfg.warn_skip_vk), vk_short_name(g_state.cfg.warn_dismiss_vk));
        LeaveCriticalSection(&g_state.state_lock);
        SelectObject(hdc, g_state.f_row_bold);
        SetTextColor(hdc, RGB(248, 204, 102));
        TextOutA(hdc, 22, 12, heading, (int)strlen(heading));
        SelectObject(hdc, g_state.f_row);
        SetTextColor(hdc, RGB(240, 244, 248));
        TextOutA(hdc, 22, 37, detail, (int)strlen(detail));
        SelectObject(hdc, g_state.f_small);
        SetTextColor(hdc, RGB(175, 190, 202));
        TextOutA(hdc, 22, 68, foot, (int)strlen(foot));
        EndPaint(hwnd, &ps);
        return 0;
    }
    case WM_DESTROY:
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcA(hwnd, msg, wp, lp);
}

static DWORD WINAPI ui_thread_proc(LPVOID param) {
    (void)param;
    g_state.f_title    = CreateFontA(-19, 0, 0, 0, FW_BOLD,     0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, "Segoe UI");
    g_state.f_sub      = CreateFontA(-11, 0, 0, 0, FW_BOLD,     0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, "Segoe UI");
    g_state.f_row      = CreateFontA(-13, 0, 0, 0, FW_NORMAL,   0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, "Segoe UI");
    g_state.f_row_bold = CreateFontA(-13, 0, 0, 0, FW_SEMIBOLD, 0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, "Segoe UI");
    g_state.f_small    = CreateFontA(-11, 0, 0, 0, FW_SEMIBOLD, 0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, "Segoe UI");

    g_state.br_bg          = CreateSolidBrush(RGB(14, 18, 22));
    g_state.br_header      = CreateSolidBrush(RGB(16, 76, 54));
    g_state.br_subhdr      = CreateSolidBrush(RGB(22, 29, 35));
    g_state.br_sel         = CreateSolidBrush(RGB(32, 62, 52));
    g_state.br_accent      = CreateSolidBrush(RGB(42, 185, 128));
    g_state.br_warn_bg     = CreateSolidBrush(RGB(22, 28, 34));
    g_state.br_warn_accent = CreateSolidBrush(RGB(230, 162, 48));
    g_state.br_pill_on     = CreateSolidBrush(RGB(32, 148, 96));
    g_state.br_pill_off    = CreateSolidBrush(RGB(78, 86, 94));

    WNDCLASSEXA wc1;
    ZeroMemory(&wc1, sizeof(wc1));
    wc1.cbSize = sizeof(wc1);
    wc1.lpfnWndProc = overlay_wnd_proc;
    wc1.hInstance = g_state.self_module;
    wc1.hCursor = LoadCursor(NULL, IDC_ARROW);
    wc1.lpszClassName = "HalalModOverlayClass";
    RegisterClassExA(&wc1);

    WNDCLASSEXA wc2;
    ZeroMemory(&wc2, sizeof(wc2));
    wc2.cbSize = sizeof(wc2);
    wc2.lpfnWndProc = banner_wnd_proc;
    wc2.hInstance = g_state.self_module;
    wc2.hCursor = LoadCursor(NULL, IDC_ARROW);
    wc2.lpszClassName = "HalalModWarnBannerClass";
    RegisterClassExA(&wc2);

    g_state.ovl_hwnd = CreateWindowExA(
        WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE | WS_EX_LAYERED,
        "HalalModOverlayClass", "Halal Mod Overlay",
        WS_POPUP, OVL_MARGIN_X, OVL_MARGIN_Y, OVL_WIDTH, 420,
        NULL, NULL, g_state.self_module, NULL);
    if (g_state.ovl_hwnd) SetLayeredWindowAttributes(g_state.ovl_hwnd, 0, 236, LWA_ALPHA);

    g_state.banner_hwnd = CreateWindowExA(
        WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE | WS_EX_LAYERED,
        "HalalModWarnBannerClass", "Halal Mod Warning",
        WS_POPUP, 300, 26, 568, 102,
        NULL, NULL, g_state.self_module, NULL);
    if (g_state.banner_hwnd) SetLayeredWindowAttributes(g_state.banner_hwnd, 0, 240, LWA_ALPHA);

    if (g_state.ui_ready_event) SetEvent(g_state.ui_ready_event);

    MSG msg;
    while (GetMessageA(&msg, NULL, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessageA(&msg);
    }

    if (g_state.kb_hook) { UnhookWindowsHookEx(g_state.kb_hook); g_state.kb_hook = NULL; }
    if (g_state.mouse_hook) { UnhookWindowsHookEx(g_state.mouse_hook); g_state.mouse_hook = NULL; }
    DeleteObject(g_state.f_title); DeleteObject(g_state.f_sub);
    DeleteObject(g_state.f_row);   DeleteObject(g_state.f_row_bold); DeleteObject(g_state.f_small);
    DeleteObject(g_state.br_bg);   DeleteObject(g_state.br_header);  DeleteObject(g_state.br_subhdr);
    DeleteObject(g_state.br_sel);  DeleteObject(g_state.br_accent);
    DeleteObject(g_state.br_warn_bg); DeleteObject(g_state.br_warn_accent);
    DeleteObject(g_state.br_pill_on); DeleteObject(g_state.br_pill_off);
    g_state.ovl_hwnd = NULL;
    g_state.banner_hwnd = NULL;
    return 0;
}

static void ensure_ui_thread(void) {
    if (g_state.ui_thread) return;
    g_state.ui_ready_event = CreateEventW(NULL, TRUE, FALSE, NULL);
    g_state.ui_thread = CreateThread(NULL, 0, ui_thread_proc, NULL, 0, NULL);
    if (g_state.ui_ready_event) WaitForSingleObject(g_state.ui_ready_event, 1500);
}

static void show_overlay_internal(int visible) {
    InterlockedExchange(&g_state.ovl_visible, visible ? 1 : 0);
    if (visible) {
        ensure_ui_thread();
        if (g_state.ovl_hwnd) PostMessageA(g_state.ovl_hwnd, WM_HALAL_OVL_SYNC, 0, 0);
        log_line("INFO", "In-game top-left overlay OPENED (menu=%ld).", g_state.ovl_menu);
    } else {
        if (g_state.ovl_hwnd) PostMessageA(g_state.ovl_hwnd, WM_HALAL_OVL_SYNC, 0, 0);
        log_line("INFO", "In-game top-left overlay CLOSED.");
    }
}

static void resolve_warning_internal(int decision, const char *source) {
    if (InterlockedCompareExchange(&g_state.warn.active, 0, 1) != 1) return;
    InterlockedExchange(&g_state.warn.last_decision, decision);
    if (decision == WARN_DECISION_SKIP) InterlockedIncrement(&g_state.warnings_skipped);
    else InterlockedIncrement(&g_state.warnings_dismissed);
    if (g_state.banner_hwnd) PostMessageA(g_state.banner_hwnd, WM_HALAL_HIDE_WARN, 0, 0);
    log_line("WARN", "WARNING RESOLVED decision=%s source=%s kind='%s' label='%s'",
             decision == WARN_DECISION_SKIP ? "SKIP" : "DISMISS",
             source ? source : "api", g_state.warn.kind, g_state.warn.label);
    EnterCriticalSection(&g_state.state_lock);
    save_main_ini_locked();
    LeaveCriticalSection(&g_state.state_lock);
}

static void trigger_preview_warning_internal(void) {
    EnterCriticalSection(&g_state.state_lock);
    copy_str(g_state.warn.kind, sizeof(g_state.warn.kind), "cutscene");
    copy_str(g_state.warn.label, sizeof(g_state.warn.label), "cs_strip_club_preview");
    copy_str(g_state.warn.rule_id, sizeof(g_state.warn.rule_id), "strip_club_keyword");
    copy_str(g_state.warn.category, sizeof(g_state.warn.category), "strip_clubs");
    g_state.warn.timeout_s = g_state.cfg.warn_auto_dismiss_s;
    g_state.warn.started_tick = GetTickCount();
    InterlockedExchange(&g_state.warn.last_decision, WARN_DECISION_NONE);
    InterlockedExchange(&g_state.warn.active, 1);
    InterlockedIncrement(&g_state.warnings_shown);
    LeaveCriticalSection(&g_state.state_lock);
    ensure_ui_thread();
    if (g_state.banner_hwnd) PostMessageA(g_state.banner_hwnd, WM_HALAL_SHOW_WARN, 0, 0);
}

static void ensure_initialized(HMODULE mod) {
    LONG prev = InterlockedCompareExchange(&g_state.initialized, 1, 0);
    if (prev == 2) return;
    if (prev == 1) {
        while (InterlockedCompareExchange(&g_state.initialized, 2, 2) != 2) Sleep(1);
        return;
    }
    g_state.self_module = mod;
    InitializeCriticalSection(&g_state.log_lock);
    InitializeCriticalSection(&g_state.state_lock);
    resolve_mod_dir(mod);
    reload_all_files();
    detect_sibling_runtimes();
    InterlockedExchange(&g_state.initialized, 2);

    char host_path[MAX_PATH_BUF] = {0};
    GetModuleFileNameA(NULL, host_path, sizeof(host_path));
    log_line("INFO", "============================================================");
    log_line("INFO", "Halal Mod %s loaded (IN-GAME TOP-LEFT OVERLAY BUILD)", HALAL_MOD_VERSION);
    log_line("INFO", "Host process : %s", host_path);
    log_line("INFO", "Mod directory: %s", g_state.mod_dir);
    log_line("INFO", "Controls     : %s=Overlay (Top-Left) | Shift+%s=Toggle | F11=Skip | F12=Dismiss",
             vk_short_name(g_state.cfg.menu_vk), vk_short_name(g_state.cfg.menu_vk));
    log_status_summary("startup");
}

/* ---------------- Hotkey, Focus-Tracking & Hot-Reload Thread ---------------- */

static int key_edge(int vk, int *prev) {
    int down = (GetAsyncKeyState(vk) & 0x8000) != 0;
    int fired = down && !(*prev);
    *prev = down;
    return fired;
}

static DWORD WINAPI worker_proc(LPVOID param) {
    (void)param;
    ensure_initialized(g_state.self_module);

    int prev_menu = 0, prev_skip = 0, prev_dis = 0;
    int ticks = 0;
    int was_hidden_unfocused = 0;
    POINT last_pt = { -99999, -99999 };
    int had_toast = 0;

    while (WaitForSingleObject(g_state.stop_event, 60) == WAIT_TIMEOUT) {
        if (InterlockedCompareExchange(&g_state.stop_requested, 0, 0) != 0) break;

        /* Auto hot-reload if user edited halal_mod.ini externally */
        if (++ticks >= 8) {
            ticks = 0;
            FILETIME ft;
            if (read_file_mtime(g_state.ini_path, &ft) &&
                (!g_state.have_ini_mtime || CompareFileTime(&ft, &g_state.last_ini_mtime) != 0)) {
                reload_all_files();
                if (g_state.ovl_visible && g_state.ovl_hwnd)
                    PostMessageA(g_state.ovl_hwnd, WM_HALAL_OVL_SYNC, 0, 0);
            }
        }

        HWND host = find_game_window();
        g_state.host_hwnd = host;
        int focused = is_game_focused(host);

        /* Hide overlay & release input blocker immediately whenever game isn't focused */
        if (g_state.ovl_visible && host && !focused) {
            if (!was_hidden_unfocused && g_state.ovl_hwnd) {
                ShowWindow(g_state.ovl_hwnd, SW_HIDE);
                PostMessageA(g_state.ovl_hwnd, WM_HALAL_SYNC_HOOK, 0, 0);
            }
            was_hidden_unfocused = 1;
        } else if (g_state.ovl_visible && host && focused && g_state.ovl_hwnd) {
            POINT pt = { 0, 0 };
            ClientToScreen(host, &pt);
            int toast_now = (g_state.ovl_toast[0] && GetTickCount() < g_state.ovl_toast_until) ? 1 : 0;
            if (was_hidden_unfocused || pt.x != last_pt.x || pt.y != last_pt.y || (had_toast && !toast_now)) {
                last_pt = pt;
                was_hidden_unfocused = 0;
                PostMessageA(g_state.ovl_hwnd, WM_HALAL_OVL_SYNC, 0, 0);
            }
            had_toast = toast_now;
        }

        /* Only accept gameplay hotkeys while the game window is focused */
        if (host && !focused) {
            prev_menu = (GetAsyncKeyState(g_state.cfg.menu_vk) & 0x8000) != 0;
            continue;
        }

        /* Warning shortcuts (F11 Skip / F12 Dismiss) */
        if (g_state.warn.active) {
            if (key_edge(g_state.cfg.warn_skip_vk, &prev_skip))
                resolve_warning_internal(WARN_DECISION_SKIP, "hotkey");
            if (key_edge(g_state.cfg.warn_dismiss_vk, &prev_dis))
                resolve_warning_internal(WARN_DECISION_DISMISS, "hotkey");
        } else {
            prev_skip = (GetAsyncKeyState(g_state.cfg.warn_skip_vk) & 0x8000) != 0;
            prev_dis  = (GetAsyncKeyState(g_state.cfg.warn_dismiss_vk) & 0x8000) != 0;
        }

        /* Toggle top-left overlay (Home), Shift+Home master toggle, Ctrl+Home pause */
        if (key_edge(g_state.cfg.menu_vk, &prev_menu)) {
            int ctrl  = (GetAsyncKeyState(VK_CONTROL) & 0x8000) != 0;
            int shift = (GetAsyncKeyState(VK_SHIFT) & 0x8000) != 0;
            if (ctrl) {
                InterlockedExchange(&g_state.paused, 1);
                InterlockedExchange(&g_state.enabled, 0);
                resolve_warning_internal(WARN_DECISION_DISMISS, "emergency_pause");
                show_overlay_internal(0);
                log_line("WARN", "Ctrl+Hotkey pressed: Halal Mod PAUSED.");
            } else if (shift) {
                LONG next = (g_state.enabled && !g_state.paused) ? 0 : 1;
                InterlockedExchange(&g_state.enabled, next);
                InterlockedExchange(&g_state.paused, 0);
                EnterCriticalSection(&g_state.state_lock);
                g_state.cfg.enabled = (int)next;
                save_main_ini_locked();
                LeaveCriticalSection(&g_state.state_lock);
                set_toast(next ? "Halal Mod: ENABLED" : "Halal Mod: DISABLED");
                if (g_state.ovl_visible && g_state.ovl_hwnd)
                    PostMessageA(g_state.ovl_hwnd, WM_HALAL_OVL_SYNC, 0, 0);
                log_line("INFO", "Shift+Hotkey pressed: Halal Mod %s", next ? "ENABLED" : "DISABLED");
            } else {
                show_overlay_internal(!g_state.ovl_visible);
            }
        }
    }
    return 0;
}

/* ---------------- Exported C ABI ---------------- */

__declspec(dllexport) const char *halal_mod_version(void) { return HALAL_MOD_VERSION; }
__declspec(dllexport) int halal_mod_is_enabled(void) { return (g_state.enabled != 0 && g_state.paused == 0) ? 1 : 0; }
__declspec(dllexport) int halal_mod_is_dry_run(void) { return g_state.cfg.dry_run ? 1 : 0; }

__declspec(dllexport) int halal_mod_reload_config(void) {
    ensure_initialized(g_state.self_module);
    reload_all_files();
    log_status_summary("reload");
    return 0;
}

__declspec(dllexport) void halal_mod_open_menu(void) {
    ensure_initialized(g_state.self_module);
    show_overlay_internal(!g_state.ovl_visible);
}

__declspec(dllexport) void halal_mod_show_overlay(int show) {
    ensure_initialized(g_state.self_module);
    show_overlay_internal(show);
}

__declspec(dllexport) void halal_mod_get_overlay_state(int *visible, int *menu_id, int *selected_idx) {
    if (visible) *visible = (int)g_state.ovl_visible;
    if (menu_id) *menu_id = (int)g_state.ovl_menu;
    if (selected_idx) *selected_idx = (int)g_state.ovl_sel;
}

static int find_mission_match(const char *label, const MissionRule **out_rule) {
    for (int i = 0; i < g_state.mission_rule_count; i++) {
        const MissionRule *r = &g_state.mission_rules[i];
        if (!category_enabled(&g_state.cfg, r->category)) continue;
        if (is_rule_disabled("mission", r->id)) continue;
        int hit = str_eq_ci(r->match_type, "script_prefix")
                  ? str_starts_ci(label, r->pattern)
                  : str_contains_ci(label, r->pattern);
        if (hit) { if (out_rule) *out_rule = r; return 1; }
    }
    return 0;
}

__declspec(dllexport) int halal_mod_check_mission(const char *label,
                                                  char *out_action, int out_action_sz,
                                                  char *out_rule, int out_rule_sz) {
    if (!label || !halal_mod_is_enabled()) return 0;
    EnterCriticalSection(&g_state.state_lock);
    const MissionRule *r = NULL;
    int matched = find_mission_match(label, &r);
    if (matched && r) {
        const char *eff = str_eq_ci(r->action, "inherit") ? g_state.cfg.mission_action : r->action;
        if (g_state.cfg.dry_run) eff = "log_only";
        copy_str(out_action, (size_t)out_action_sz, eff);
        copy_str(out_rule, (size_t)out_rule_sz, r->id);
        InterlockedIncrement(&g_state.mission_hits);
        if (g_state.cfg.log_verbose)
            log_line("MATCH", "MISSION label='%s' rule='%s' category='%s' action='%s' (dry_run=%d)",
                     label, r->id, r->category, eff, g_state.cfg.dry_run);
    }
    LeaveCriticalSection(&g_state.state_lock);
    return matched;
}

__declspec(dllexport) int halal_mod_trigger_warning(const char *kind, const char *label,
                                                    char *out_rule, int out_rule_sz) {
    ensure_initialized(g_state.self_module);
    if (!kind || !label || !halal_mod_is_enabled() || !g_state.cfg.warn_enabled) return 0;
    int is_cp = str_eq_ci(kind, "checkpoint");
    if (is_cp && !g_state.cfg.warn_before_checkpoints) return 0;
    if (!is_cp && !g_state.cfg.warn_before_cutscenes) return 0;

    EnterCriticalSection(&g_state.state_lock);
    const MissionRule *r = NULL;
    int matched = find_mission_match(label, &r);
    if (matched && r) {
        copy_str(g_state.warn.kind, sizeof(g_state.warn.kind), is_cp ? "checkpoint" : "cutscene");
        copy_str(g_state.warn.label, sizeof(g_state.warn.label), label);
        copy_str(g_state.warn.rule_id, sizeof(g_state.warn.rule_id), r->id);
        copy_str(g_state.warn.category, sizeof(g_state.warn.category), r->category);
        g_state.warn.timeout_s = g_state.cfg.warn_auto_dismiss_s;
        g_state.warn.started_tick = GetTickCount();
        InterlockedExchange(&g_state.warn.last_decision, WARN_DECISION_NONE);
        InterlockedExchange(&g_state.warn.active, 1);
        InterlockedIncrement(&g_state.warnings_shown);
        copy_str(out_rule, (size_t)out_rule_sz, r->id);
    }
    int show_banner = matched && g_state.cfg.warn_show_banner;
    LeaveCriticalSection(&g_state.state_lock);

    if (matched && r) {
        log_line("WARN", "WARNING SHOWN kind='%s' label='%s' rule='%s' category='%s' timeout=%ds",
                 g_state.warn.kind, label, r->id, r->category, g_state.warn.timeout_s);
        if (show_banner) {
            ensure_ui_thread();
            if (g_state.banner_hwnd) PostMessageA(g_state.banner_hwnd, WM_HALAL_SHOW_WARN, 0, 0);
        }
    }
    return matched;
}

__declspec(dllexport) int halal_mod_preview_warning(void) {
    ensure_initialized(g_state.self_module);
    trigger_preview_warning_internal();
    return 1;
}

__declspec(dllexport) void halal_mod_resolve_warning(int decision) {
    if (decision != WARN_DECISION_SKIP && decision != WARN_DECISION_DISMISS) return;
    resolve_warning_internal(decision, "api");
}

__declspec(dllexport) void halal_mod_get_warning_state(int *active, int *last_decision,
                                                     char *out_label, int out_label_sz) {
    if (active) *active = (int)g_state.warn.active;
    if (last_decision) *last_decision = (int)g_state.warn.last_decision;
    if (out_label && out_label_sz > 0) copy_str(out_label, (size_t)out_label_sz, g_state.warn.label);
}

__declspec(dllexport) int halal_mod_check_outfit(const char *model_or_garment,
                                                 char *out_action, int out_action_sz,
                                                 char *out_keyword, int out_keyword_sz) {
    if (!model_or_garment || !halal_mod_is_enabled() || !g_state.cfg.modesty_enabled) return 0;
    EnterCriticalSection(&g_state.state_lock);
    int matched = 0;
    for (int i = 0; i < g_state.outfit_keyword_count; i++) {
        const OutfitKeyword *kw = &g_state.outfit_keywords[i];
        if (is_rule_disabled("outfit", kw->name)) continue;
        if (str_contains_ci(model_or_garment, kw->keyword)) {
            const char *eff = g_state.cfg.dry_run ? "log_only" : g_state.cfg.modesty_action;
            copy_str(out_action, (size_t)out_action_sz, eff);
            copy_str(out_keyword, (size_t)out_keyword_sz, kw->name);
            InterlockedIncrement(&g_state.outfit_hits);
            matched = 1;
            if (g_state.cfg.log_verbose)
                log_line("MATCH", "OUTFIT item='%s' keyword='%s' action='%s' preset='%s' (dry_run=%d)",
                         model_or_garment, kw->name, eff, g_state.cfg.default_cover_preset, g_state.cfg.dry_run);
            break;
        }
    }
    LeaveCriticalSection(&g_state.state_lock);
    return matched;
}

__declspec(dllexport) void halal_mod_get_stats(int *mission_rules, int *location_rules,
                                               int *outfit_keywords,
                                               int *mission_hits, int *outfit_hits) {
    if (mission_rules) *mission_rules = g_state.mission_rule_count;
    if (location_rules) *location_rules = g_state.location_rule_count;
    if (outfit_keywords) *outfit_keywords = g_state.outfit_keyword_count;
    if (mission_hits) *mission_hits = (int)g_state.mission_hits;
    if (outfit_hits) *outfit_hits = (int)g_state.outfit_hits;
}

__declspec(dllexport) void halal_mod_shutdown(void) {
    if (InterlockedCompareExchange(&g_state.initialized, 2, 2) != 2) return;
    InterlockedExchange(&g_state.stop_requested, 1);
    if (g_state.stop_event) SetEvent(g_state.stop_event);
    if (g_state.ovl_hwnd) PostMessageA(g_state.ovl_hwnd, WM_CLOSE, 0, 0);
    if (g_state.banner_hwnd) PostMessageA(g_state.banner_hwnd, WM_CLOSE, 0, 0);
    if (g_state.worker_thread) { WaitForSingleObject(g_state.worker_thread, 2000); CloseHandle(g_state.worker_thread); g_state.worker_thread = NULL; }
    if (g_state.ui_thread) { WaitForSingleObject(g_state.ui_thread, 2000); CloseHandle(g_state.ui_thread); g_state.ui_thread = NULL; }
    if (g_state.ui_ready_event) { CloseHandle(g_state.ui_ready_event); g_state.ui_ready_event = NULL; }
    if (g_state.stop_event) { CloseHandle(g_state.stop_event); g_state.stop_event = NULL; }
    log_status_summary("shutdown");
}

BOOL WINAPI DllMain(HINSTANCE hinst, DWORD reason, LPVOID reserved) {
    if (reason == DLL_PROCESS_ATTACH) {
        DisableThreadLibraryCalls(hinst);
        g_state.self_module = hinst;
        g_state.stop_event = CreateEventW(NULL, TRUE, FALSE, NULL);
        if (g_state.stop_event) g_state.worker_thread = CreateThread(NULL, 0, worker_proc, NULL, 0, NULL);
    } else if (reason == DLL_PROCESS_DETACH) {
        InterlockedExchange(&g_state.stop_requested, 1);
        if (g_state.stop_event) SetEvent(g_state.stop_event);
        if (g_state.ovl_hwnd) PostMessageA(g_state.ovl_hwnd, WM_CLOSE, 0, 0);
        if (g_state.banner_hwnd) PostMessageA(g_state.banner_hwnd, WM_CLOSE, 0, 0);
        (void)reserved;
    }
    return TRUE;
}
