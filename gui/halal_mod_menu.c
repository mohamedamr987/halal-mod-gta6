/*
 * HalalModMenu.exe (v0.2.0-test) - Interactive Control Panel for Halal Mod
 * ============================================================================
 * Pure Win32 GUI (zero external dependencies). Lets the user open the mod menu
 * anytime (standalone OR via F9 in-game) and enable/disable every single
 * feature, category, action, cover preset, hotkey, and individual rule.
 *
 * Writes ONLY to `halal_mod.ini` in its own directory (never touches game
 * files, Americas Launcher configs, Vodka-RDNA settings, or save progress).
 * Running `halal_mod.dll` detects the timestamp change and hot-reloads live.
 *
 * Supports `--self-test` for automated headless load/save/roundtrip testing.
 */

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <commctrl.h>
#include <shellapi.h>
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define APP_VERSION "0.3.0-test"
#define NUM_TABS 5
#define MAX_RULES 128
#define MAX_KEYWORDS 64
#define MAX_DISABLED 256
#define MAX_FIELD 128
#define MAX_PATH_BUF 512
#define FULL_PATH_BUF (MAX_PATH_BUF + MAX_FIELD + 64)

/* Control IDs */
enum {
    ID_TAB = 100,

    /* Bottom bar */
    ID_BTN_SAVE = 200,
    ID_BTN_RELOAD,
    ID_BTN_RESET,
    ID_BTN_CLOSE,
    ID_LBL_STATUS,

    /* Tab 0: General & Safety */
    ID_CHK_ENABLED = 300,
    ID_CHK_DRY_RUN,
    ID_CHK_VERBOSE,
    ID_CHK_VERIFIED_NATIVES,
    ID_CHK_READONLY_SAVES,
    ID_CMB_HOTKEY,
    ID_CHK_OPEN_MENU_HK,
    ID_BTN_PRESET_SAFE,
    ID_BTN_PRESET_ALL_ON,
    ID_BTN_PRESET_ALL_OFF,
    ID_BTN_OPEN_LOG,
    ID_BTN_OPEN_DIR,
    ID_BTN_EDIT_INI,
    ID_BTN_EDIT_OUTFITS,

    /* Tab 1: Missions & Content */
    ID_CHK_CAT_NUDITY = 400,
    ID_CHK_CAT_STRIP,
    ID_CHK_CAT_ALCOHOL,
    ID_CHK_CAT_GAMBLING,
    ID_CHK_CAT_DRUGS,
    ID_CHK_CAT_PROFANITY,
    ID_CHK_CAT_MUSIC,
    ID_CHK_CAT_VIOLENCE,
    ID_CMB_MISSION_ACTION,
    ID_EDT_SHIELD_MS,

    /* Tab 2: Modesty & Cover */
    ID_CHK_MODESTY_ENABLED = 500,
    ID_CHK_APPLY_PLAYER,
    ID_CHK_RESPECT_DRYRUN,
    ID_CMB_MODESTY_ACTION,
    ID_CMB_COVER_PRESET,
    ID_EDT_SCAN_RADIUS,
    ID_EDT_SCAN_INTERVAL,

    /* Tab 3: Individual Rules */
    ID_LST_MISSION_RULES = 600,
    ID_BTN_M_ALL,
    ID_BTN_M_NONE,
    ID_LST_OUTFIT_RULES,
    ID_BTN_O_ALL,
    ID_BTN_O_NONE,

    /* Tab 4: Warnings & Shortcuts */
    ID_CHK_WARN_ENABLED = 700,
    ID_CHK_WARN_CUTSCENES,
    ID_CHK_WARN_CHECKPOINTS,
    ID_CHK_WARN_BANNER,
    ID_CHK_WARN_FADE,
    ID_CMB_WARN_SKIP_VK,
    ID_CMB_WARN_DISMISS_VK,
    ID_CMB_WARN_TIMEOUT_ACT,
    ID_EDT_WARN_TIMEOUT_S,
    ID_BTN_WARN_PREVIEW
};

typedef struct {
    char id[MAX_FIELD];
    char category[MAX_FIELD];
    char pattern[MAX_FIELD];
    int enabled;
} MissionRuleItem;

typedef struct {
    char name[MAX_FIELD];
    char keyword[MAX_FIELD];
    int enabled;
} OutfitKeywordItem;

typedef struct {
    int enabled;
    int dry_run;
    int log_verbose;
    int require_verified_natives;
    int max_shield_duration_ms;
    int filter_nudity_and_adult;
    int filter_strip_clubs;
    int filter_alcohol_scenes;
    int filter_gambling_scenes;
    int filter_drugs_scenes;
    int filter_profanity_subtitles;
    int filter_music_haram;
    int filter_violence_crimes;
    char mission_action[32];
    int modesty_enabled;
    int apply_to_player;
    int respect_dry_run;
    char modesty_action[32];
    char default_cover_preset[MAX_FIELD];
    float scan_radius_m;
    int scan_interval_ms;
    int menu_vk;
    int open_menu_on_hotkey;
    int warn_enabled;
    int warn_before_cutscenes;
    int warn_before_checkpoints;
    int warn_show_banner;
    int warn_auto_dismiss_s;
    int warn_skip_vk;
    int warn_dismiss_vk;
    int warn_fade_during;
    char warn_default_on_timeout[16];
    char log_file[MAX_FIELD];
    char expected_build[MAX_FIELD];
    char expected_blake3[MAX_FIELD];
} MenuSettings;

typedef struct {
    char base_dir[MAX_PATH_BUF];
    char ini_path[FULL_PATH_BUF];
    char log_path[FULL_PATH_BUF];
    char missions_path[FULL_PATH_BUF];
    char outfits_path[FULL_PATH_BUF];
    MenuSettings s;
    MissionRuleItem mission_rules[MAX_RULES];
    int mission_count;
    OutfitKeywordItem outfit_rules[MAX_KEYWORDS];
    int outfit_count;
    char disabled_keys[MAX_DISABLED][MAX_FIELD];
    int disabled_count;
    HWND hwnd;
    HWND tab;
    HWND status_lbl;
    HFONT font_ui;
    HFONT font_bold;
    HFONT font_title;
    HBRUSH br_header;
    HWND tab_ctrls[NUM_TABS][24];
    int tab_ctrl_count[NUM_TABS];
    HMODULE preview_dll;
} AppState;

static AppState g_app;

static const char *MISSION_ACTIONS[] = { "log_only", "fade_and_mute", "skip_cutscene", "notify_prompt" };
static const char *MISSION_ACTION_LABELS[] = {
    "Log only (safest for testing)",
    "Fade screen black + mute audio",
    "Skip cutscene immediately (requires VISE)",
    "Notify & wait for hotkey"
};
static const char *MODESTY_ACTIONS[] = { "log_only", "swap_outfit", "attach_cover", "texture_replace" };
static const char *MODESTY_ACTION_LABELS[] = {
    "Log only (safest for testing)",
    "Swap to modest outfit preset (requires VISE)",
    "Attach cover override (future asset)",
    "Texture cover (.dgtex via vise-textures)"
};
static const char *COVER_PRESETS[] = {
    "casual_jacket_and_pants",
    "long_dress_modest",
    "hoodie_and_jeans",
    "tshirt_and_shorts_long"
};
static const char *COVER_PRESET_LABELS[] = {
    "Casual jacket & long pants",
    "Long modest dress / robe",
    "Oversized hoodie & jeans",
    "Loose shirt & knee-length cover"
};
static const int WARN_SKIP_VKS[] = { 0x7A, 0x76, 0x21, 0x24, 0xDB };
static const char *WARN_SKIP_LABELS[] = {
    "F11 (recommended)", "F7", "Page Up", "Home", "["
};
static const int WARN_DISMISS_VKS[] = { 0x7B, 0x73, 0x22, 0x23, 0xDD };
static const char *WARN_DISMISS_LABELS[] = {
    "F12 (recommended)", "F4", "Page Down", "End", "]"
};
static const char *TIMEOUT_ACTS[] = { "dismiss", "skip" };
static const char *TIMEOUT_ACT_LABELS[] = {
    "Dismiss warning (safe default)", "Skip scene automatically"
};

static const int HOTKEY_VKS[] = { 0x78, 0x76, 0x7A, 0x7B, 0x2D };
static const char *HOTKEY_LABELS[] = {
    "F9 (recommended - no conflicts)",
    "F7",
    "F11",
    "F12",
    "Insert"
};

/* ---------------- String & INI Helpers ---------------- */

static char *trim(char *s) {
    while (*s && isspace((unsigned char)*s)) s++;
    size_t len = strlen(s);
    while (len > 0 && isspace((unsigned char)s[len - 1])) s[--len] = '\0';
    return s;
}

static void copy_str(char *dst, size_t sz, const char *src) {
    if (!dst || sz == 0) return;
    snprintf(dst, sz, "%s", src ? src : "");
}

static int str_eq_ci(const char *a, const char *b) {
    if (!a || !b) return 0;
    while (*a && *b) {
        if (tolower((unsigned char)*a) != tolower((unsigned char)*b)) return 0;
        a++; b++;
    }
    return *a == *b;
}

static int parse_int(const char *s, int fb) {
    if (!s || !*s) return fb;
    char *end = NULL;
    long v = strtol(s, &end, 0);
    return (end != s) ? (int)v : fb;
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

static int is_disabled_key(const char *prefix, const char *id) {
    char key[MAX_FIELD * 2 + 8];
    snprintf(key, sizeof(key), "%s_%s", prefix, id);
    for (int i = 0; i < g_app.disabled_count; i++) {
        if (str_eq_ci(g_app.disabled_keys[i], key)) return 1;
    }
    return 0;
}

static void set_defaults(MenuSettings *s) {
    memset(s, 0, sizeof(*s));
    s->enabled = 1;
    s->dry_run = 1;
    s->log_verbose = 1;
    s->require_verified_natives = 1;
    s->max_shield_duration_ms = 30000;
    s->filter_nudity_and_adult = 1;
    s->filter_strip_clubs = 1;
    s->filter_alcohol_scenes = 1;
    s->filter_gambling_scenes = 1;
    s->filter_drugs_scenes = 0;
    s->filter_profanity_subtitles = 0;
    s->filter_music_haram = 0;
    s->filter_violence_crimes = 0;
    copy_str(s->mission_action, sizeof(s->mission_action), "log_only");
    s->modesty_enabled = 1;
    s->apply_to_player = 1;
    s->respect_dry_run = 1;
    copy_str(s->modesty_action, sizeof(s->modesty_action), "log_only");
    copy_str(s->default_cover_preset, sizeof(s->default_cover_preset), "casual_jacket_and_pants");
    s->scan_radius_m = 45.0f;
    s->scan_interval_ms = 500;
    s->menu_vk = 0x78;
    s->open_menu_on_hotkey = 1;
    s->warn_enabled = 1;
    s->warn_before_cutscenes = 1;
    s->warn_before_checkpoints = 1;
    s->warn_show_banner = 1;
    s->warn_auto_dismiss_s = 12;
    s->warn_skip_vk = 0x7A;
    s->warn_dismiss_vk = 0x7B;
    s->warn_fade_during = 0;
    copy_str(s->warn_default_on_timeout, sizeof(s->warn_default_on_timeout), "dismiss");
    copy_str(s->log_file, sizeof(s->log_file), "halal_mod.log");
    copy_str(s->expected_build, sizeof(s->expected_build), "Series X 1.0.2.1");
    copy_str(s->expected_blake3, sizeof(s->expected_blake3),
             "b99f876b74d4a77f03af5f878223b27bd647b5c35a79d5decd9f716504239e93");
}

static void resolve_paths(void) {
    char exe[MAX_PATH_BUF] = {0};
    GetModuleFileNameA(NULL, exe, sizeof(exe));
    char *slash = strrchr(exe, '\\');
    if (!slash) slash = strrchr(exe, '/');
    if (slash) *slash = '\0';
    copy_str(g_app.base_dir, sizeof(g_app.base_dir), exe);
    snprintf(g_app.ini_path, sizeof(g_app.ini_path), "%s\\halal_mod.ini", g_app.base_dir);
    snprintf(g_app.missions_path, sizeof(g_app.missions_path), "%s\\rules\\missions.ini", g_app.base_dir);
    snprintf(g_app.outfits_path, sizeof(g_app.outfits_path), "%s\\rules\\outfits.ini", g_app.base_dir);
    snprintf(g_app.log_path, sizeof(g_app.log_path), "%s\\halal_mod.log", g_app.base_dir);
}

static void load_all(void) {
    set_defaults(&g_app.s);
    g_app.disabled_count = 0;

    FILE *fp = fopen(g_app.ini_path, "r");
    if (fp) {
        char line[512], sec[64] = "";
        while (fgets(line, sizeof(line), fp)) {
            char *p = trim(line);
            if (!*p || *p == ';' || *p == '#') continue;
            if (*p == '[') {
                char *end = strchr(p, ']');
                if (end) { *end = '\0'; copy_str(sec, sizeof(sec), trim(p + 1)); }
                continue;
            }
            char *eq = strchr(p, '=');
            if (!eq) continue;
            *eq = '\0';
            char *k = trim(p), *v = trim(eq + 1);
            if (str_eq_ci(sec, "general")) {
                if (str_eq_ci(k, "enabled")) g_app.s.enabled = parse_int(v, 1);
                else if (str_eq_ci(k, "dry_run")) g_app.s.dry_run = parse_int(v, 1);
                else if (str_eq_ci(k, "log_verbose")) g_app.s.log_verbose = parse_int(v, 1);
                else if (str_eq_ci(k, "log_file") && v[0] && !strchr(v, '\\') && !strchr(v, '/') && !strstr(v, ".."))
                    copy_str(g_app.s.log_file, sizeof(g_app.s.log_file), v);
                else if (str_eq_ci(k, "expected_build")) copy_str(g_app.s.expected_build, sizeof(g_app.s.expected_build), v);
                else if (str_eq_ci(k, "expected_blake3")) copy_str(g_app.s.expected_blake3, sizeof(g_app.s.expected_blake3), v);
            } else if (str_eq_ci(sec, "safety")) {
                if (str_eq_ci(k, "require_verified_natives")) g_app.s.require_verified_natives = parse_int(v, 1);
                else if (str_eq_ci(k, "max_shield_duration_ms")) g_app.s.max_shield_duration_ms = parse_int(v, 30000);
            } else if (str_eq_ci(sec, "mission_filter")) {
                if (str_eq_ci(k, "filter_nudity_and_adult")) g_app.s.filter_nudity_and_adult = parse_int(v, 1);
                else if (str_eq_ci(k, "filter_strip_clubs")) g_app.s.filter_strip_clubs = parse_int(v, 1);
                else if (str_eq_ci(k, "filter_alcohol_scenes")) g_app.s.filter_alcohol_scenes = parse_int(v, 1);
                else if (str_eq_ci(k, "filter_gambling_scenes")) g_app.s.filter_gambling_scenes = parse_int(v, 1);
                else if (str_eq_ci(k, "filter_drugs_scenes")) g_app.s.filter_drugs_scenes = parse_int(v, 0);
                else if (str_eq_ci(k, "filter_profanity_subtitles")) g_app.s.filter_profanity_subtitles = parse_int(v, 0);
                else if (str_eq_ci(k, "filter_music_haram")) g_app.s.filter_music_haram = parse_int(v, 0);
                else if (str_eq_ci(k, "filter_violence_crimes")) g_app.s.filter_violence_crimes = parse_int(v, 0);
                else if (str_eq_ci(k, "action")) copy_str(g_app.s.mission_action, sizeof(g_app.s.mission_action), v);
            } else if (str_eq_ci(sec, "warnings")) {
                if (str_eq_ci(k, "enabled")) g_app.s.warn_enabled = parse_int(v, 1);
                else if (str_eq_ci(k, "warn_before_cutscenes")) g_app.s.warn_before_cutscenes = parse_int(v, 1);
                else if (str_eq_ci(k, "warn_before_checkpoints")) g_app.s.warn_before_checkpoints = parse_int(v, 1);
                else if (str_eq_ci(k, "show_banner")) g_app.s.warn_show_banner = parse_int(v, 1);
                else if (str_eq_ci(k, "auto_dismiss_s")) g_app.s.warn_auto_dismiss_s = parse_int(v, 12);
                else if (str_eq_ci(k, "skip_vk")) g_app.s.warn_skip_vk = parse_int(v, 0x7A);
                else if (str_eq_ci(k, "dismiss_vk")) g_app.s.warn_dismiss_vk = parse_int(v, 0x7B);
                else if (str_eq_ci(k, "fade_during_warning")) g_app.s.warn_fade_during = parse_int(v, 0);
                else if (str_eq_ci(k, "default_on_timeout")) copy_str(g_app.s.warn_default_on_timeout, sizeof(g_app.s.warn_default_on_timeout), v);
            } else if (str_eq_ci(sec, "modesty_cover")) {
                if (str_eq_ci(k, "enabled")) g_app.s.modesty_enabled = parse_int(v, 1);
                else if (str_eq_ci(k, "scan_radius_m")) g_app.s.scan_radius_m = (float)atof(v);
                else if (str_eq_ci(k, "scan_interval_ms")) g_app.s.scan_interval_ms = parse_int(v, 500);
                else if (str_eq_ci(k, "action")) copy_str(g_app.s.modesty_action, sizeof(g_app.s.modesty_action), v);
                else if (str_eq_ci(k, "default_cover_preset")) copy_str(g_app.s.default_cover_preset, sizeof(g_app.s.default_cover_preset), v);
                else if (str_eq_ci(k, "apply_to_player")) g_app.s.apply_to_player = parse_int(v, 1);
                else if (str_eq_ci(k, "respect_dry_run")) g_app.s.respect_dry_run = parse_int(v, 1);
            } else if (str_eq_ci(sec, "hotkeys")) {
                if (str_eq_ci(k, "menu_vk")) g_app.s.menu_vk = parse_int(v, 0x78);
                else if (str_eq_ci(k, "open_menu_on_hotkey")) g_app.s.open_menu_on_hotkey = parse_int(v, 1);
            } else if (str_eq_ci(sec, "disabled_rules")) {
                if (parse_int(v, 0) != 0 && g_app.disabled_count < MAX_DISABLED) {
                    copy_str(g_app.disabled_keys[g_app.disabled_count++], MAX_FIELD, k);
                }
            }
        }
        fclose(fp);
    }

    snprintf(g_app.log_path, sizeof(g_app.log_path), "%s\\%s", g_app.base_dir, g_app.s.log_file);

    /* Load mission rules */
    g_app.mission_count = 0;
    fp = fopen(g_app.missions_path, "r");
    if (fp) {
        char line[512], sec[64] = "";
        while (fgets(line, sizeof(line), fp) && g_app.mission_count < MAX_RULES) {
            char *p = trim(line);
            if (!*p || *p == ';' || *p == '#') continue;
            if (*p == '[') {
                char *end = strchr(p, ']');
                if (end) { *end = '\0'; copy_str(sec, sizeof(sec), trim(p + 1)); }
                continue;
            }
            if (!str_eq_ci(sec, "rules")) continue;
            char *eq = strchr(p, '=');
            if (!eq) continue;
            *eq = '\0';
            char *id = trim(p);
            char *parts[6] = {0};
            if (split_pipe(eq + 1, parts, 6) < 4) continue;
            MissionRuleItem *r = &g_app.mission_rules[g_app.mission_count++];
            copy_str(r->id, sizeof(r->id), id);
            copy_str(r->category, sizeof(r->category), parts[0]);
            copy_str(r->pattern, sizeof(r->pattern), parts[2]);
            r->enabled = !is_disabled_key("mission", id);
        }
        fclose(fp);
    }

    /* Load outfit keywords */
    g_app.outfit_count = 0;
    fp = fopen(g_app.outfits_path, "r");
    if (fp) {
        char line[512], sec[64] = "";
        while (fgets(line, sizeof(line), fp) && g_app.outfit_count < MAX_KEYWORDS) {
            char *p = trim(line);
            if (!*p || *p == ';' || *p == '#') continue;
            if (*p == '[') {
                char *end = strchr(p, ']');
                if (end) { *end = '\0'; copy_str(sec, sizeof(sec), trim(p + 1)); }
                continue;
            }
            if (!str_eq_ci(sec, "keywords")) continue;
            char *eq = strchr(p, '=');
            if (!eq) continue;
            *eq = '\0';
            OutfitKeywordItem *kw = &g_app.outfit_rules[g_app.outfit_count++];
            copy_str(kw->name, sizeof(kw->name), trim(p));
            copy_str(kw->keyword, sizeof(kw->keyword), trim(eq + 1));
            kw->enabled = !is_disabled_key("outfit", kw->name);
        }
        fclose(fp);
    }
}

static int save_ini(void) {
    char tmp_path[FULL_PATH_BUF + 8];
    snprintf(tmp_path, sizeof(tmp_path), "%s.tmp", g_app.ini_path);
    FILE *fp = fopen(tmp_path, "w");
    if (!fp) return 0;

    fprintf(fp,
        "; ============================================================================\n"
        "; Halal Mod (v%s) - Saved by HalalModMenu.exe\n"
        "; ============================================================================\n"
        "; Running halal_mod.dll detects changes automatically and hot-reloads live.\n"
        "; Never modifies game archives, launcher configs, or save files.\n\n"
        "[general]\n"
        "enabled = %d\n"
        "dry_run = %d\n"
        "log_file = %s\n"
        "log_verbose = %d\n"
        "expected_build = %s\n"
        "expected_blake3 = %s\n\n"
        "[safety]\n"
        "read_only_saves = 1\n"
        "allow_mission_auto_pass = 0\n"
        "require_verified_natives = %d\n"
        "max_shield_duration_ms = %d\n\n"
        "[mission_filter]\n"
        "filter_nudity_and_adult = %d\n"
        "filter_strip_clubs = %d\n"
        "filter_alcohol_scenes = %d\n"
        "filter_gambling_scenes = %d\n"
        "filter_drugs_scenes = %d\n"
        "filter_profanity_subtitles = %d\n"
        "filter_music_haram = %d\n"
        "filter_violence_crimes = %d\n"
        "action = %s\n\n"
        "[warnings]\n"
        "enabled = %d\n"
        "warn_before_cutscenes = %d\n"
        "warn_before_checkpoints = %d\n"
        "show_banner = %d\n"
        "auto_dismiss_s = %d\n"
        "skip_vk = 0x%X\n"
        "dismiss_vk = 0x%X\n"
        "default_on_timeout = %s\n"
        "fade_during_warning = %d\n\n"
        "[modesty_cover]\n"
        "enabled = %d\n"
        "scan_radius_m = %.1f\n"
        "scan_interval_ms = %d\n"
        "action = %s\n"
        "default_cover_preset = %s\n"
        "apply_to_player = %d\n"
        "respect_dry_run = %d\n\n"
        "[hotkeys]\n"
        "menu_vk = 0x%X\n"
        "toggle_vk = 0x%X\n"
        "open_menu_on_hotkey = %d\n\n"
        "[disabled_rules]\n",
        APP_VERSION,
        g_app.s.enabled ? 1 : 0,
        g_app.s.dry_run ? 1 : 0,
        g_app.s.log_file,
        g_app.s.log_verbose ? 1 : 0,
        g_app.s.expected_build,
        g_app.s.expected_blake3,
        g_app.s.require_verified_natives ? 1 : 0,
        g_app.s.max_shield_duration_ms,
        g_app.s.filter_nudity_and_adult ? 1 : 0,
        g_app.s.filter_strip_clubs ? 1 : 0,
        g_app.s.filter_alcohol_scenes ? 1 : 0,
        g_app.s.filter_gambling_scenes ? 1 : 0,
        g_app.s.filter_drugs_scenes ? 1 : 0,
        g_app.s.filter_profanity_subtitles ? 1 : 0,
        g_app.s.filter_music_haram ? 1 : 0,
        g_app.s.filter_violence_crimes ? 1 : 0,
        g_app.s.mission_action,
        g_app.s.warn_enabled ? 1 : 0,
        g_app.s.warn_before_cutscenes ? 1 : 0,
        g_app.s.warn_before_checkpoints ? 1 : 0,
        g_app.s.warn_show_banner ? 1 : 0,
        g_app.s.warn_auto_dismiss_s,
        g_app.s.warn_skip_vk,
        g_app.s.warn_dismiss_vk,
        g_app.s.warn_default_on_timeout,
        g_app.s.warn_fade_during ? 1 : 0,
        g_app.s.modesty_enabled ? 1 : 0,
        g_app.s.scan_radius_m,
        g_app.s.scan_interval_ms,
        g_app.s.modesty_action,
        g_app.s.default_cover_preset,
        g_app.s.apply_to_player ? 1 : 0,
        g_app.s.respect_dry_run ? 1 : 0,
        g_app.s.menu_vk,
        g_app.s.menu_vk,
        g_app.s.open_menu_on_hotkey ? 1 : 0);

    for (int i = 0; i < g_app.mission_count; i++) {
        if (!g_app.mission_rules[i].enabled) {
            fprintf(fp, "mission_%s = 1\n", g_app.mission_rules[i].id);
        }
    }
    for (int i = 0; i < g_app.outfit_count; i++) {
        if (!g_app.outfit_rules[i].enabled) {
            fprintf(fp, "outfit_%s = 1\n", g_app.outfit_rules[i].name);
        }
    }

    fclose(fp);
    return MoveFileExA(tmp_path, g_app.ini_path, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) ? 1 : 0;
}

/* ---------------- UI Helpers ---------------- */

static HWND add_ctrl(int tab_idx, DWORD ex_style, const char *cls, const char *text,
                     DWORD style, int x, int y, int w, int h, int id, HFONT font) {
    HWND hw = CreateWindowExA(ex_style, cls, text, WS_CHILD | WS_VISIBLE | style,
                              x, y, w, h, g_app.hwnd, (HMENU)(INT_PTR)id,
                              GetModuleHandle(NULL), NULL);
    if (font) SendMessageA(hw, WM_SETFONT, (WPARAM)font, TRUE);
    if (tab_idx >= 0 && tab_idx < NUM_TABS && g_app.tab_ctrl_count[tab_idx] < 24) {
        g_app.tab_ctrls[tab_idx][g_app.tab_ctrl_count[tab_idx]++] = hw;
    }
    return hw;
}

static void show_tab(int idx) {
    for (int t = 0; t < NUM_TABS; t++) {
        int show = (t == idx) ? SW_SHOW : SW_HIDE;
        for (int i = 0; i < g_app.tab_ctrl_count[t]; i++) {
            ShowWindow(g_app.tab_ctrls[t][i], show);
        }
    }
}

static void set_chk(int id, int val) {
    CheckDlgButton(g_app.hwnd, id, val ? BST_CHECKED : BST_UNCHECKED);
}

static int get_chk(int id) {
    return IsDlgButtonChecked(g_app.hwnd, id) == BST_CHECKED ? 1 : 0;
}

static void set_status(const char *msg) {
    if (g_app.status_lbl) SetWindowTextA(g_app.status_lbl, msg);
}

static int find_str_index(const char **arr, int count, const char *val) {
    for (int i = 0; i < count; i++) {
        if (str_eq_ci(arr[i], val)) return i;
    }
    return 0;
}

static int find_int_index(const int *arr, int count, int val) {
    for (int i = 0; i < count; i++) {
        if (arr[i] == val) return i;
    }
    return 0;
}

static void populate_ui(void) {
    set_chk(ID_CHK_ENABLED, g_app.s.enabled);
    set_chk(ID_CHK_DRY_RUN, g_app.s.dry_run);
    set_chk(ID_CHK_VERBOSE, g_app.s.log_verbose);
    set_chk(ID_CHK_VERIFIED_NATIVES, g_app.s.require_verified_natives);
    set_chk(ID_CHK_READONLY_SAVES, 1);
    set_chk(ID_CHK_OPEN_MENU_HK, g_app.s.open_menu_on_hotkey);
    SendDlgItemMessageA(g_app.hwnd, ID_CMB_HOTKEY, CB_SETCURSEL,
                        (WPARAM)find_int_index(HOTKEY_VKS, 5, g_app.s.menu_vk), 0);

    set_chk(ID_CHK_CAT_NUDITY, g_app.s.filter_nudity_and_adult);
    set_chk(ID_CHK_CAT_STRIP, g_app.s.filter_strip_clubs);
    set_chk(ID_CHK_CAT_ALCOHOL, g_app.s.filter_alcohol_scenes);
    set_chk(ID_CHK_CAT_GAMBLING, g_app.s.filter_gambling_scenes);
    set_chk(ID_CHK_CAT_DRUGS, g_app.s.filter_drugs_scenes);
    set_chk(ID_CHK_CAT_PROFANITY, g_app.s.filter_profanity_subtitles);
    set_chk(ID_CHK_CAT_MUSIC, g_app.s.filter_music_haram);
    set_chk(ID_CHK_CAT_VIOLENCE, g_app.s.filter_violence_crimes);
    SendDlgItemMessageA(g_app.hwnd, ID_CMB_MISSION_ACTION, CB_SETCURSEL,
                        (WPARAM)find_str_index(MISSION_ACTIONS, 4, g_app.s.mission_action), 0);

    char buf[64];
    snprintf(buf, sizeof(buf), "%d", g_app.s.max_shield_duration_ms);
    SetDlgItemTextA(g_app.hwnd, ID_EDT_SHIELD_MS, buf);

    set_chk(ID_CHK_MODESTY_ENABLED, g_app.s.modesty_enabled);
    set_chk(ID_CHK_APPLY_PLAYER, g_app.s.apply_to_player);
    set_chk(ID_CHK_RESPECT_DRYRUN, g_app.s.respect_dry_run);
    SendDlgItemMessageA(g_app.hwnd, ID_CMB_MODESTY_ACTION, CB_SETCURSEL,
                        (WPARAM)find_str_index(MODESTY_ACTIONS, 4, g_app.s.modesty_action), 0);
    SendDlgItemMessageA(g_app.hwnd, ID_CMB_COVER_PRESET, CB_SETCURSEL,
                        (WPARAM)find_str_index(COVER_PRESETS, 4, g_app.s.default_cover_preset), 0);
    snprintf(buf, sizeof(buf), "%.1f", g_app.s.scan_radius_m);
    SetDlgItemTextA(g_app.hwnd, ID_EDT_SCAN_RADIUS, buf);
    snprintf(buf, sizeof(buf), "%d", g_app.s.scan_interval_ms);
    SetDlgItemTextA(g_app.hwnd, ID_EDT_SCAN_INTERVAL, buf);

    set_chk(ID_CHK_WARN_ENABLED, g_app.s.warn_enabled);
    set_chk(ID_CHK_WARN_CUTSCENES, g_app.s.warn_before_cutscenes);
    set_chk(ID_CHK_WARN_CHECKPOINTS, g_app.s.warn_before_checkpoints);
    set_chk(ID_CHK_WARN_BANNER, g_app.s.warn_show_banner);
    set_chk(ID_CHK_WARN_FADE, g_app.s.warn_fade_during);
    SendDlgItemMessageA(g_app.hwnd, ID_CMB_WARN_SKIP_VK, CB_SETCURSEL,
                        (WPARAM)find_int_index(WARN_SKIP_VKS, 5, g_app.s.warn_skip_vk), 0);
    SendDlgItemMessageA(g_app.hwnd, ID_CMB_WARN_DISMISS_VK, CB_SETCURSEL,
                        (WPARAM)find_int_index(WARN_DISMISS_VKS, 5, g_app.s.warn_dismiss_vk), 0);
    SendDlgItemMessageA(g_app.hwnd, ID_CMB_WARN_TIMEOUT_ACT, CB_SETCURSEL,
                        (WPARAM)find_str_index(TIMEOUT_ACTS, 2, g_app.s.warn_default_on_timeout), 0);
    snprintf(buf, sizeof(buf), "%d", g_app.s.warn_auto_dismiss_s);
    SetDlgItemTextA(g_app.hwnd, ID_EDT_WARN_TIMEOUT_S, buf);

    /* Populate mission rule checklist */
    HWND lm = GetDlgItem(g_app.hwnd, ID_LST_MISSION_RULES);
    ListView_DeleteAllItems(lm);
    for (int i = 0; i < g_app.mission_count; i++) {
        char label[256];
        snprintf(label, sizeof(label), "%s  (%s)", g_app.mission_rules[i].id, g_app.mission_rules[i].category);
        LVITEMA it;
        ZeroMemory(&it, sizeof(it));
        it.mask = LVIF_TEXT;
        it.iItem = i;
        it.pszText = label;
        ListView_InsertItem(lm, &it);
        ListView_SetCheckState(lm, i, g_app.mission_rules[i].enabled ? TRUE : FALSE);
    }

    /* Populate outfit keyword checklist */
    HWND lo = GetDlgItem(g_app.hwnd, ID_LST_OUTFIT_RULES);
    ListView_DeleteAllItems(lo);
    for (int i = 0; i < g_app.outfit_count; i++) {
        char label[256];
        snprintf(label, sizeof(label), "%s  (\"%s\")", g_app.outfit_rules[i].name, g_app.outfit_rules[i].keyword);
        LVITEMA it;
        ZeroMemory(&it, sizeof(it));
        it.mask = LVIF_TEXT;
        it.iItem = i;
        it.pszText = label;
        ListView_InsertItem(lo, &it);
        ListView_SetCheckState(lo, i, g_app.outfit_rules[i].enabled ? TRUE : FALSE);
    }
}

static void read_ui_into_settings(void) {
    g_app.s.enabled = get_chk(ID_CHK_ENABLED);
    g_app.s.dry_run = get_chk(ID_CHK_DRY_RUN);
    g_app.s.log_verbose = get_chk(ID_CHK_VERBOSE);
    g_app.s.require_verified_natives = get_chk(ID_CHK_VERIFIED_NATIVES);
    g_app.s.open_menu_on_hotkey = get_chk(ID_CHK_OPEN_MENU_HK);
    int hk = (int)SendDlgItemMessageA(g_app.hwnd, ID_CMB_HOTKEY, CB_GETCURSEL, 0, 0);
    if (hk >= 0 && hk < 5) g_app.s.menu_vk = HOTKEY_VKS[hk];

    g_app.s.filter_nudity_and_adult = get_chk(ID_CHK_CAT_NUDITY);
    g_app.s.filter_strip_clubs = get_chk(ID_CHK_CAT_STRIP);
    g_app.s.filter_alcohol_scenes = get_chk(ID_CHK_CAT_ALCOHOL);
    g_app.s.filter_gambling_scenes = get_chk(ID_CHK_CAT_GAMBLING);
    g_app.s.filter_drugs_scenes = get_chk(ID_CHK_CAT_DRUGS);
    g_app.s.filter_profanity_subtitles = get_chk(ID_CHK_CAT_PROFANITY);
    g_app.s.filter_music_haram = get_chk(ID_CHK_CAT_MUSIC);
    g_app.s.filter_violence_crimes = get_chk(ID_CHK_CAT_VIOLENCE);
    int ma = (int)SendDlgItemMessageA(g_app.hwnd, ID_CMB_MISSION_ACTION, CB_GETCURSEL, 0, 0);
    if (ma >= 0 && ma < 4) copy_str(g_app.s.mission_action, sizeof(g_app.s.mission_action), MISSION_ACTIONS[ma]);

    char buf[64];
    GetDlgItemTextA(g_app.hwnd, ID_EDT_SHIELD_MS, buf, sizeof(buf));
    int sm = parse_int(buf, 30000);
    if (sm < 1000) sm = 1000;
    if (sm > 120000) sm = 120000;
    g_app.s.max_shield_duration_ms = sm;

    g_app.s.modesty_enabled = get_chk(ID_CHK_MODESTY_ENABLED);
    g_app.s.apply_to_player = get_chk(ID_CHK_APPLY_PLAYER);
    g_app.s.respect_dry_run = get_chk(ID_CHK_RESPECT_DRYRUN);
    int moa = (int)SendDlgItemMessageA(g_app.hwnd, ID_CMB_MODESTY_ACTION, CB_GETCURSEL, 0, 0);
    if (moa >= 0 && moa < 4) copy_str(g_app.s.modesty_action, sizeof(g_app.s.modesty_action), MODESTY_ACTIONS[moa]);
    int cp = (int)SendDlgItemMessageA(g_app.hwnd, ID_CMB_COVER_PRESET, CB_GETCURSEL, 0, 0);
    if (cp >= 0 && cp < 4) copy_str(g_app.s.default_cover_preset, sizeof(g_app.s.default_cover_preset), COVER_PRESETS[cp]);

    GetDlgItemTextA(g_app.hwnd, ID_EDT_SCAN_RADIUS, buf, sizeof(buf));
    float rad = (float)atof(buf);
    if (rad < 5.0f) rad = 5.0f;
    if (rad > 300.0f) rad = 300.0f;
    g_app.s.scan_radius_m = rad;

    GetDlgItemTextA(g_app.hwnd, ID_EDT_SCAN_INTERVAL, buf, sizeof(buf));
    int iv = parse_int(buf, 500);
    if (iv < 100) iv = 100;
    if (iv > 5000) iv = 5000;
    g_app.s.scan_interval_ms = iv;

    g_app.s.warn_enabled = get_chk(ID_CHK_WARN_ENABLED);
    g_app.s.warn_before_cutscenes = get_chk(ID_CHK_WARN_CUTSCENES);
    g_app.s.warn_before_checkpoints = get_chk(ID_CHK_WARN_CHECKPOINTS);
    g_app.s.warn_show_banner = get_chk(ID_CHK_WARN_BANNER);
    g_app.s.warn_fade_during = get_chk(ID_CHK_WARN_FADE);
    int wsk = (int)SendDlgItemMessageA(g_app.hwnd, ID_CMB_WARN_SKIP_VK, CB_GETCURSEL, 0, 0);
    if (wsk >= 0 && wsk < 5) g_app.s.warn_skip_vk = WARN_SKIP_VKS[wsk];
    int wds = (int)SendDlgItemMessageA(g_app.hwnd, ID_CMB_WARN_DISMISS_VK, CB_GETCURSEL, 0, 0);
    if (wds >= 0 && wds < 5) g_app.s.warn_dismiss_vk = WARN_DISMISS_VKS[wds];
    int wta = (int)SendDlgItemMessageA(g_app.hwnd, ID_CMB_WARN_TIMEOUT_ACT, CB_GETCURSEL, 0, 0);
    if (wta >= 0 && wta < 2) copy_str(g_app.s.warn_default_on_timeout, sizeof(g_app.s.warn_default_on_timeout), TIMEOUT_ACTS[wta]);
    GetDlgItemTextA(g_app.hwnd, ID_EDT_WARN_TIMEOUT_S, buf, sizeof(buf));
    int wt = parse_int(buf, 12);
    if (wt < 3) wt = 3;
    if (wt > 60) wt = 60;
    g_app.s.warn_auto_dismiss_s = wt;

    HWND lm = GetDlgItem(g_app.hwnd, ID_LST_MISSION_RULES);
    for (int i = 0; i < g_app.mission_count; i++) {
        g_app.mission_rules[i].enabled = ListView_GetCheckState(lm, i) ? 1 : 0;
    }
    HWND lo = GetDlgItem(g_app.hwnd, ID_LST_OUTFIT_RULES);
    for (int i = 0; i < g_app.outfit_count; i++) {
        g_app.outfit_rules[i].enabled = ListView_GetCheckState(lo, i) ? 1 : 0;
    }
}

static void init_checklist_view(HWND lv, const char *col_title, int width) {
    ListView_SetExtendedListViewStyle(lv, LVS_EX_CHECKBOXES | LVS_EX_FULLROWSELECT | LVS_EX_DOUBLEBUFFER);
    LVCOLUMNA col;
    ZeroMemory(&col, sizeof(col));
    col.mask = LVCF_TEXT | LVCF_WIDTH;
    col.cx = width;
    col.pszText = (LPSTR)col_title;
    ListView_InsertColumn(lv, 0, &col);
}

static void create_controls(HWND hwnd) {
    g_app.hwnd = hwnd;
    g_app.font_ui = CreateFontA(-13, 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, "Segoe UI");
    g_app.font_bold = CreateFontA(-13, 0, 0, 0, FW_SEMIBOLD, 0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, "Segoe UI");
    g_app.font_title = CreateFontA(-20, 0, 0, 0, FW_BOLD, 0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, "Segoe UI");
    g_app.br_header = CreateSolidBrush(RGB(18, 72, 52));

    /* Tab Control */
    g_app.tab = CreateWindowExA(0, WC_TABCONTROLA, "", WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS,
                                14, 72, 656, 392, hwnd, (HMENU)(INT_PTR)ID_TAB, GetModuleHandle(NULL), NULL);
    SendMessageA(g_app.tab, WM_SETFONT, (WPARAM)g_app.font_bold, TRUE);
    TCITEMA ti;
    ZeroMemory(&ti, sizeof(ti));
    ti.mask = TCIF_TEXT;
    const char *tab_names[NUM_TABS] = { "General & Safety", "Missions & Content", "Warnings", "Modesty & Cover", "Individual Rules" };
    for (int i = 0; i < NUM_TABS; i++) {
        ti.pszText = (LPSTR)tab_names[i];
        TabCtrl_InsertItem(g_app.tab, i, &ti);
    }

    /* ---------------- Tab 0: General & Safety ---------------- */
    add_ctrl(0, 0, "BUTTON", "Core Controls & Safety Guards", BS_GROUPBOX, 30, 108, 624, 152, -1, g_app.font_bold);
    add_ctrl(0, 0, "BUTTON", "Enable Halal Mod (master ON/OFF switch)", BS_AUTOCHECKBOX, 48, 134, 340, 22, ID_CHK_ENABLED, g_app.font_bold);
    add_ctrl(0, 0, "BUTTON", "Dry-Run / Test Mode (log detections only, change nothing)", BS_AUTOCHECKBOX, 48, 160, 440, 22, ID_CHK_DRY_RUN, g_app.font_ui);
    add_ctrl(0, 0, "BUTTON", "Verbose Logging (write every match to halal_mod.log)", BS_AUTOCHECKBOX, 48, 186, 400, 22, ID_CHK_VERBOSE, g_app.font_ui);
    add_ctrl(0, 0, "BUTTON", "Require Verified Natives (fail-closed, never call guessed hashes)", BS_AUTOCHECKBOX, 48, 212, 460, 22, ID_CHK_VERIFIED_NATIVES, g_app.font_ui);
    HWND ro = add_ctrl(0, 0, "BUTTON", "Read-Only Saves & Game Files (always enforced for safety)", BS_AUTOCHECKBOX, 48, 236, 430, 20, ID_CHK_READONLY_SAVES, g_app.font_ui);
    EnableWindow(ro, FALSE);

    add_ctrl(0, 0, "BUTTON", "Menu Hotkey & Quick Presets", BS_GROUPBOX, 30, 272, 624, 104, -1, g_app.font_bold);
    add_ctrl(0, 0, "STATIC", "Menu Hotkey:", 0, 48, 301, 95, 20, -1, g_app.font_ui);
    HWND cmb_hk = add_ctrl(0, 0, "COMBOBOX", "", CBS_DROPDOWNLIST | WS_VSCROLL, 146, 297, 250, 140, ID_CMB_HOTKEY, g_app.font_ui);
    for (int i = 0; i < 5; i++) SendMessageA(cmb_hk, CB_ADDSTRING, 0, (LPARAM)HOTKEY_LABELS[i]);
    add_ctrl(0, 0, "BUTTON", "Open this menu on hotkey (Shift=toggle, Ctrl=pause)", BS_AUTOCHECKBOX, 48, 330, 390, 22, ID_CHK_OPEN_MENU_HK, g_app.font_ui);

    add_ctrl(0, 0, "BUTTON", "Safe Test Preset", BS_PUSHBUTTON, 444, 296, 190, 26, ID_BTN_PRESET_SAFE, g_app.font_ui);
    add_ctrl(0, 0, "BUTTON", "Enable All Categories", BS_PUSHBUTTON, 444, 328, 190, 26, ID_BTN_PRESET_ALL_ON, g_app.font_ui);

    add_ctrl(0, 0, "BUTTON", "Quick Actions & Files", BS_GROUPBOX, 30, 386, 624, 62, -1, g_app.font_bold);
    add_ctrl(0, 0, "BUTTON", "Open halal_mod.log", BS_PUSHBUTTON, 48, 410, 138, 28, ID_BTN_OPEN_LOG, g_app.font_ui);
    add_ctrl(0, 0, "BUTTON", "Open Mod Folder", BS_PUSHBUTTON, 196, 410, 130, 28, ID_BTN_OPEN_DIR, g_app.font_ui);
    add_ctrl(0, 0, "BUTTON", "Edit halal_mod.ini", BS_PUSHBUTTON, 336, 410, 138, 28, ID_BTN_EDIT_INI, g_app.font_ui);
    add_ctrl(0, 0, "BUTTON", "Disable All Filters", BS_PUSHBUTTON, 484, 410, 150, 28, ID_BTN_PRESET_ALL_OFF, g_app.font_ui);

    /* ---------------- Tab 1: Missions & Content ---------------- */
    add_ctrl(1, 0, "BUTTON", "Choose Which Content Categories to Filter", BS_GROUPBOX, 30, 108, 624, 178, -1, g_app.font_bold);
    add_ctrl(1, 0, "BUTTON", "Nudity & Explicit Adult Scenes", BS_AUTOCHECKBOX, 48, 136, 270, 22, ID_CHK_CAT_NUDITY, g_app.font_ui);
    add_ctrl(1, 0, "BUTTON", "Strip Clubs & Adult Venues", BS_AUTOCHECKBOX, 48, 166, 270, 22, ID_CHK_CAT_STRIP, g_app.font_ui);
    add_ctrl(1, 0, "BUTTON", "Alcohol & Bar Scenes", BS_AUTOCHECKBOX, 48, 196, 270, 22, ID_CHK_CAT_ALCOHOL, g_app.font_ui);
    add_ctrl(1, 0, "BUTTON", "Gambling & Casino Minigames", BS_AUTOCHECKBOX, 48, 226, 270, 22, ID_CHK_CAT_GAMBLING, g_app.font_ui);

    add_ctrl(1, 0, "BUTTON", "Drugs & Substance Scenes", BS_AUTOCHECKBOX, 350, 136, 270, 22, ID_CHK_CAT_DRUGS, g_app.font_ui);
    add_ctrl(1, 0, "BUTTON", "Profanity / Strong Language Subtitles", BS_AUTOCHECKBOX, 350, 166, 270, 22, ID_CHK_CAT_PROFANITY, g_app.font_ui);
    add_ctrl(1, 0, "BUTTON", "Music / Radio Tracks", BS_AUTOCHECKBOX, 350, 196, 270, 22, ID_CHK_CAT_MUSIC, g_app.font_ui);
    add_ctrl(1, 0, "BUTTON", "Violence / Crime Scenes", BS_AUTOCHECKBOX, 350, 226, 270, 22, ID_CHK_CAT_VIOLENCE, g_app.font_ui);

    add_ctrl(1, 0, "BUTTON", "When a Matching Mission Part or Cutscene Triggers", BS_GROUPBOX, 30, 298, 624, 146, -1, g_app.font_bold);
    add_ctrl(1, 0, "STATIC", "Action:", 0, 48, 330, 100, 20, -1, g_app.font_ui);
    HWND cmb_ma = add_ctrl(1, 0, "COMBOBOX", "", CBS_DROPDOWNLIST | WS_VSCROLL, 160, 326, 360, 140, ID_CMB_MISSION_ACTION, g_app.font_ui);
    for (int i = 0; i < 4; i++) SendMessageA(cmb_ma, CB_ADDSTRING, 0, (LPARAM)MISSION_ACTION_LABELS[i]);

    add_ctrl(1, 0, "STATIC", "Max Shield (ms):", 0, 48, 368, 105, 20, -1, g_app.font_ui);
    add_ctrl(1, WS_EX_CLIENTEDGE, "EDIT", "30000", ES_NUMBER, 160, 364, 110, 24, ID_EDT_SHIELD_MS, g_app.font_ui);
    add_ctrl(1, 0, "STATIC", "Auto-restores screen if a fade/skip stalls so missions cannot soft-lock.", 0, 282, 368, 356, 20, -1, g_app.font_ui);
    add_ctrl(1, 0, "STATIC", "Tip: While Dry-Run is enabled, all actions safely stay 'log_only'. Install VISE for live cutscene skipping.", 0, 48, 404, 580, 22, -1, g_app.font_ui);

    /* ---------------- Tab 2: Warnings & Shortcuts ---------------- */
    add_ctrl(2, 0, "BUTTON", "Pre-Cutscene & Mission Checkpoint Warnings", BS_GROUPBOX, 30, 108, 624, 152, -1, g_app.font_bold);
    add_ctrl(2, 0, "BUTTON", "Enable Pre-Scene Warnings", BS_AUTOCHECKBOX, 48, 134, 340, 22, ID_CHK_WARN_ENABLED, g_app.font_bold);
    add_ctrl(2, 0, "BUTTON", "Warn before cutscenes containing haram content", BS_AUTOCHECKBOX, 48, 160, 420, 22, ID_CHK_WARN_CUTSCENES, g_app.font_ui);
    add_ctrl(2, 0, "BUTTON", "Warn before mission checkpoints entering haram areas/scenes", BS_AUTOCHECKBOX, 48, 186, 460, 22, ID_CHK_WARN_CHECKPOINTS, g_app.font_ui);
    add_ctrl(2, 0, "BUTTON", "Show floating non-focus-stealing warning banner", BS_AUTOCHECKBOX, 48, 212, 420, 22, ID_CHK_WARN_BANNER, g_app.font_ui);
    add_ctrl(2, 0, "BUTTON", "Fade screen black while warning is shown (live VISE mode)", BS_AUTOCHECKBOX, 48, 236, 440, 20, ID_CHK_WARN_FADE, g_app.font_ui);

    add_ctrl(2, 0, "BUTTON", "Skip / Dismiss Shortcuts & Timeout", BS_GROUPBOX, 30, 272, 624, 172, -1, g_app.font_bold);
    add_ctrl(2, 0, "STATIC", "Skip Shortcut:", 0, 48, 302, 110, 20, -1, g_app.font_ui);
    HWND cmb_ws = add_ctrl(2, 0, "COMBOBOX", "", CBS_DROPDOWNLIST | WS_VSCROLL, 164, 298, 200, 140, ID_CMB_WARN_SKIP_VK, g_app.font_ui);
    for (int i = 0; i < 5; i++) SendMessageA(cmb_ws, CB_ADDSTRING, 0, (LPARAM)WARN_SKIP_LABELS[i]);

    add_ctrl(2, 0, "STATIC", "Dismiss Shortcut:", 0, 384, 302, 110, 20, -1, g_app.font_ui);
    HWND cmb_wd = add_ctrl(2, 0, "COMBOBOX", "", CBS_DROPDOWNLIST | WS_VSCROLL, 494, 298, 140, 140, ID_CMB_WARN_DISMISS_VK, g_app.font_ui);
    for (int i = 0; i < 5; i++) SendMessageA(cmb_wd, CB_ADDSTRING, 0, (LPARAM)WARN_DISMISS_LABELS[i]);

    add_ctrl(2, 0, "STATIC", "Auto-Dismiss (s):", 0, 48, 340, 110, 20, -1, g_app.font_ui);
    add_ctrl(2, WS_EX_CLIENTEDGE, "EDIT", "12", ES_NUMBER, 164, 336, 80, 24, ID_EDT_WARN_TIMEOUT_S, g_app.font_ui);

    add_ctrl(2, 0, "STATIC", "On Timeout:", 0, 274, 340, 80, 20, -1, g_app.font_ui);
    HWND cmb_wt = add_ctrl(2, 0, "COMBOBOX", "", CBS_DROPDOWNLIST | WS_VSCROLL, 360, 336, 274, 100, ID_CMB_WARN_TIMEOUT_ACT, g_app.font_ui);
    for (int i = 0; i < 2; i++) SendMessageA(cmb_wt, CB_ADDSTRING, 0, (LPARAM)TIMEOUT_ACT_LABELS[i]);

    add_ctrl(2, 0, "BUTTON", "Preview Warning Banner (test Skip / Dismiss)", BS_PUSHBUTTON, 48, 386, 300, 30, ID_BTN_WARN_PREVIEW, g_app.font_bold);
    add_ctrl(2, 0, "STATIC", "Saves your shortcut choices first, then pops the banner.", 0, 362, 393, 278, 20, -1, g_app.font_ui);

    /* ---------------- Tab 3: Modesty & Cover ---------------- */
    add_ctrl(3, 0, "BUTTON", "Female Swimwear / Bikini / Minimal Clothing Cover", BS_GROUPBOX, 30, 108, 624, 130, -1, g_app.font_bold);
    add_ctrl(3, 0, "BUTTON", "Enable Female Modesty Cover System", BS_AUTOCHECKBOX, 48, 136, 340, 22, ID_CHK_MODESTY_ENABLED, g_app.font_bold);
    add_ctrl(3, 0, "BUTTON", "Also Apply Cover Rules to Player Character", BS_AUTOCHECKBOX, 48, 166, 360, 22, ID_CHK_APPLY_PLAYER, g_app.font_ui);
    add_ctrl(3, 0, "BUTTON", "Respect Global Dry-Run Test Mode (recommended)", BS_AUTOCHECKBOX, 48, 196, 380, 22, ID_CHK_RESPECT_DRYRUN, g_app.font_ui);

    add_ctrl(3, 0, "BUTTON", "Coverage Style & Scan Settings", BS_GROUPBOX, 30, 250, 624, 194, -1, g_app.font_bold);
    add_ctrl(3, 0, "STATIC", "Cover Action:", 0, 48, 284, 105, 20, -1, g_app.font_ui);
    HWND cmb_moa = add_ctrl(3, 0, "COMBOBOX", "", CBS_DROPDOWNLIST | WS_VSCROLL, 160, 280, 380, 140, ID_CMB_MODESTY_ACTION, g_app.font_ui);
    for (int i = 0; i < 4; i++) SendMessageA(cmb_moa, CB_ADDSTRING, 0, (LPARAM)MODESTY_ACTION_LABELS[i]);

    add_ctrl(3, 0, "STATIC", "Cover Preset:", 0, 48, 320, 105, 20, -1, g_app.font_ui);
    HWND cmb_cp = add_ctrl(3, 0, "COMBOBOX", "", CBS_DROPDOWNLIST | WS_VSCROLL, 160, 316, 380, 140, ID_CMB_COVER_PRESET, g_app.font_ui);
    for (int i = 0; i < 4; i++) SendMessageA(cmb_cp, CB_ADDSTRING, 0, (LPARAM)COVER_PRESET_LABELS[i]);

    add_ctrl(3, 0, "STATIC", "Scan Radius (m):", 0, 48, 358, 105, 20, -1, g_app.font_ui);
    add_ctrl(3, WS_EX_CLIENTEDGE, "EDIT", "45.0", 0, 160, 354, 90, 24, ID_EDT_SCAN_RADIUS, g_app.font_ui);
    add_ctrl(3, 0, "STATIC", "Interval (ms):", 0, 290, 358, 90, 20, -1, g_app.font_ui);
    add_ctrl(3, WS_EX_CLIENTEDGE, "EDIT", "500", ES_NUMBER, 380, 354, 90, 24, ID_EDT_SCAN_INTERVAL, g_app.font_ui);

    add_ctrl(3, 0, "BUTTON", "Edit rules\\outfits.ini", BS_PUSHBUTTON, 48, 396, 170, 28, ID_BTN_EDIT_OUTFITS, g_app.font_ui);
    add_ctrl(3, 0, "STATIC", "Fill verified drawable IDs or .dgtex covers before enabling live swaps.", 0, 232, 402, 400, 20, -1, g_app.font_ui);

    /* ---------------- Tab 4: Individual Rules ---------------- */
    add_ctrl(4, 0, "STATIC", "Mission / Cutscene Rules (uncheck to disable individually):", 0, 30, 108, 305, 18, -1, g_app.font_bold);
    HWND lm = add_ctrl(4, WS_EX_CLIENTEDGE, WC_LISTVIEWA, "", LVS_REPORT | LVS_SINGLESEL | WS_VSCROLL,
                       30, 130, 302, 286, ID_LST_MISSION_RULES, g_app.font_ui);
    init_checklist_view(lm, "Mission Rule (Category)", 276);
    add_ctrl(4, 0, "BUTTON", "Check All", BS_PUSHBUTTON, 30, 422, 90, 26, ID_BTN_M_ALL, g_app.font_ui);
    add_ctrl(4, 0, "BUTTON", "Uncheck All", BS_PUSHBUTTON, 128, 422, 96, 26, ID_BTN_M_NONE, g_app.font_ui);

    add_ctrl(4, 0, "STATIC", "Clothing / Bikini Keywords (uncheck to disable):", 0, 350, 108, 305, 18, -1, g_app.font_bold);
    HWND lo = add_ctrl(4, WS_EX_CLIENTEDGE, WC_LISTVIEWA, "", LVS_REPORT | LVS_SINGLESEL | WS_VSCROLL,
                       350, 130, 302, 286, ID_LST_OUTFIT_RULES, g_app.font_ui);
    init_checklist_view(lo, "Outfit / Swimwear Keyword", 276);
    add_ctrl(4, 0, "BUTTON", "Check All", BS_PUSHBUTTON, 350, 422, 90, 26, ID_BTN_O_ALL, g_app.font_ui);
    add_ctrl(4, 0, "BUTTON", "Uncheck All", BS_PUSHBUTTON, 448, 422, 96, 26, ID_BTN_O_NONE, g_app.font_ui);

    /* ---------------- Bottom Action Bar (Always Visible) ---------------- */
    g_app.status_lbl = add_ctrl(-1, 0, "STATIC", "Ready.", 0, 16, 476, 330, 22, ID_LBL_STATUS, g_app.font_ui);
    add_ctrl(-1, 0, "BUTTON", "Save && Apply", BS_DEFPUSHBUTTON, 356, 471, 108, 30, ID_BTN_SAVE, g_app.font_bold);
    add_ctrl(-1, 0, "BUTTON", "Reload", BS_PUSHBUTTON, 470, 471, 66, 30, ID_BTN_RELOAD, g_app.font_ui);
    add_ctrl(-1, 0, "BUTTON", "Defaults", BS_PUSHBUTTON, 542, 471, 66, 30, ID_BTN_RESET, g_app.font_ui);
    add_ctrl(-1, 0, "BUTTON", "Close", BS_PUSHBUTTON, 614, 471, 56, 30, ID_BTN_CLOSE, g_app.font_ui);

    show_tab(0);
    populate_ui();
    char st[160];
    snprintf(st, sizeof(st), "Loaded %d mission rules, %d outfit keywords | Live hot-reload ready",
             g_app.mission_count, g_app.outfit_count);
    set_status(st);
}

static void check_all_lv(int id, BOOL val) {
    HWND lv = GetDlgItem(g_app.hwnd, id);
    int n = ListView_GetItemCount(lv);
    for (int i = 0; i < n; i++) ListView_SetCheckState(lv, i, val);
}

static void set_all_categories(int val) {
    set_chk(ID_CHK_CAT_NUDITY, val);
    set_chk(ID_CHK_CAT_STRIP, val);
    set_chk(ID_CHK_CAT_ALCOHOL, val);
    set_chk(ID_CHK_CAT_GAMBLING, val);
    set_chk(ID_CHK_CAT_DRUGS, val);
    set_chk(ID_CHK_CAT_PROFANITY, val);
    set_chk(ID_CHK_CAT_MUSIC, val);
    set_chk(ID_CHK_CAT_VIOLENCE, val);
}

static LRESULT CALLBACK wnd_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
    case WM_CREATE:
        create_controls(hwnd);
        return 0;

    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC hdc = BeginPaint(hwnd, &ps);
        RECT rc = { 0, 0, 700, 62 };
        FillRect(hdc, &rc, g_app.br_header);
        SetBkMode(hdc, TRANSPARENT);
        SetTextColor(hdc, RGB(255, 255, 255));
        SelectObject(hdc, g_app.font_title);
        TextOutA(hdc, 18, 10, "Halal Mod Settings", 18);
        SelectObject(hdc, g_app.font_ui);
        SetTextColor(hdc, RGB(210, 240, 226));
        const char *sub = "Toggle any feature, category, cover style, or rule freely  |  Zero edits to saves or game files";
        TextOutA(hdc, 19, 38, sub, (int)strlen(sub));
        EndPaint(hwnd, &ps);
        return 0;
    }

    case WM_NOTIFY: {
        NMHDR *nm = (NMHDR *)lp;
        if (nm && nm->idFrom == ID_TAB && nm->code == TCN_SELCHANGE) {
            show_tab(TabCtrl_GetCurSel(g_app.tab));
        }
        return 0;
    }

    case WM_COMMAND: {
        int id = LOWORD(wp);
        if (id == ID_BTN_SAVE) {
            read_ui_into_settings();
            if (save_ini()) {
                set_status("Saved & applied! Running DLL hot-reloads in ~0.5s.");
            } else {
                set_status("ERROR: Failed to save halal_mod.ini.");
                MessageBoxA(hwnd, "Could not write halal_mod.ini.", "Halal Mod", MB_ICONERROR);
            }
        } else if (id == ID_BTN_RELOAD) {
            load_all();
            populate_ui();
            set_status("Reloaded settings from halal_mod.ini & rules.");
        } else if (id == ID_BTN_RESET) {
            set_defaults(&g_app.s);
            for (int i = 0; i < g_app.mission_count; i++) g_app.mission_rules[i].enabled = 1;
            for (int i = 0; i < g_app.outfit_count; i++) g_app.outfit_rules[i].enabled = 1;
            populate_ui();
            set_status("Defaults restored (click Save & Apply to write).");
        } else if (id == ID_BTN_CLOSE) {
            DestroyWindow(hwnd);
        } else if (id == ID_BTN_PRESET_SAFE) {
            set_chk(ID_CHK_ENABLED, 1);
            set_chk(ID_CHK_DRY_RUN, 1);
            set_chk(ID_CHK_MODESTY_ENABLED, 1);
            set_all_categories(0);
            set_chk(ID_CHK_CAT_NUDITY, 1);
            set_chk(ID_CHK_CAT_STRIP, 1);
            set_chk(ID_CHK_CAT_ALCOHOL, 1);
            set_chk(ID_CHK_CAT_GAMBLING, 1);
            SendDlgItemMessageA(hwnd, ID_CMB_MISSION_ACTION, CB_SETCURSEL, 0, 0);
            SendDlgItemMessageA(hwnd, ID_CMB_MODESTY_ACTION, CB_SETCURSEL, 0, 0);
            set_status("Safe Test Preset loaded (click Save & Apply).");
        } else if (id == ID_BTN_PRESET_ALL_ON) {
            set_chk(ID_CHK_ENABLED, 1);
            set_chk(ID_CHK_MODESTY_ENABLED, 1);
            set_all_categories(1);
            set_status("All content categories checked (click Save & Apply).");
        } else if (id == ID_BTN_PRESET_ALL_OFF) {
            set_all_categories(0);
            set_chk(ID_CHK_MODESTY_ENABLED, 0);
            set_status("All filters & modesty cover unchecked (click Save & Apply).");
        } else if (id == ID_BTN_OPEN_LOG) {
            if (GetFileAttributesA(g_app.log_path) == INVALID_FILE_ATTRIBUTES) {
                set_status("No halal_mod.log yet (launch game once with the mod).");
            } else {
                ShellExecuteA(hwnd, "open", g_app.log_path, NULL, NULL, SW_SHOWNORMAL);
            }
        } else if (id == ID_BTN_OPEN_DIR) {
            ShellExecuteA(hwnd, "open", g_app.base_dir, NULL, NULL, SW_SHOWNORMAL);
        } else if (id == ID_BTN_EDIT_INI) {
            ShellExecuteA(hwnd, "open", g_app.ini_path, NULL, NULL, SW_SHOWNORMAL);
        } else if (id == ID_BTN_EDIT_OUTFITS) {
            ShellExecuteA(hwnd, "open", g_app.outfits_path, NULL, NULL, SW_SHOWNORMAL);
        } else if (id == ID_BTN_M_ALL) {
            check_all_lv(ID_LST_MISSION_RULES, TRUE);
        } else if (id == ID_BTN_M_NONE) {
            check_all_lv(ID_LST_MISSION_RULES, FALSE);
        } else if (id == ID_BTN_O_ALL) {
            check_all_lv(ID_LST_OUTFIT_RULES, TRUE);
        } else if (id == ID_BTN_O_NONE) {
            check_all_lv(ID_LST_OUTFIT_RULES, FALSE);
        } else if (id == ID_BTN_WARN_PREVIEW) {
            read_ui_into_settings();
            save_ini();
            if (!g_app.preview_dll) {
                char dll_p[FULL_PATH_BUF];
                snprintf(dll_p, sizeof(dll_p), "%s\\halal_mod.dll", g_app.base_dir);
                g_app.preview_dll = LoadLibraryA(dll_p);
            }
            if (g_app.preview_dll) {
                typedef int (*fn_reload)(void);
                typedef int (*fn_prev)(void);
                fn_reload r = (fn_reload)(void *)GetProcAddress(g_app.preview_dll, "halal_mod_reload_config");
                fn_prev p = (fn_prev)(void *)GetProcAddress(g_app.preview_dll, "halal_mod_preview_warning");
                if (r) r();
                if (p) p();
                set_status("Preview warning shown! Press Skip/Dismiss shortcut or click button.");
            } else {
                set_status("ERROR: halal_mod.dll not found next to HalalModMenu.exe.");
            }
        }
        return 0;
    }

    case WM_DESTROY:
        if (g_app.preview_dll) {
            typedef void (*fn_shut)(void);
            fn_shut s = (fn_shut)(void *)GetProcAddress(g_app.preview_dll, "halal_mod_shutdown");
            if (s) s();
            FreeLibrary(g_app.preview_dll);
            g_app.preview_dll = NULL;
        }
        if (g_app.font_ui) DeleteObject(g_app.font_ui);
        if (g_app.font_bold) DeleteObject(g_app.font_bold);
        if (g_app.font_title) DeleteObject(g_app.font_title);
        if (g_app.br_header) DeleteObject(g_app.br_header);
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcA(hwnd, msg, wp, lp);
}

static int run_self_test(void) {
    load_all();
    if (g_app.mission_count < 10 || g_app.outfit_count < 10) return 1;
    int orig_drugs = g_app.s.filter_drugs_scenes;
    int orig_m0 = g_app.mission_rules[0].enabled;

    g_app.s.filter_drugs_scenes = 1;
    g_app.mission_rules[0].enabled = 0;
    if (!save_ini()) return 2;

    load_all();
    int ok = (g_app.s.filter_drugs_scenes == 1 && g_app.mission_rules[0].enabled == 0);

    /* Restore original values */
    g_app.s.filter_drugs_scenes = orig_drugs;
    g_app.mission_rules[0].enabled = orig_m0;
    save_ini();
    return ok ? 0 : 3;
}

int WINAPI WinMain(HINSTANCE hinst, HINSTANCE prev, LPSTR cmdline, int show) {
    (void)prev;
    resolve_paths();

    if (cmdline && strstr(cmdline, "--self-test")) {
        return run_self_test();
    }

    /* Single-instance check: focus existing window if already open */
    HWND existing = FindWindowA("HalalModMenuClass", NULL);
    if (existing) {
        ShowWindow(existing, SW_RESTORE);
        SetForegroundWindow(existing);
        return 0;
    }

    INITCOMMONCONTROLSEX icc;
    icc.dwSize = sizeof(icc);
    icc.dwICC = ICC_TAB_CLASSES | ICC_LISTVIEW_CLASSES;
    InitCommonControlsEx(&icc);

    load_all();

    WNDCLASSEXA wc;
    ZeroMemory(&wc, sizeof(wc));
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = wnd_proc;
    wc.hInstance = hinst;
    wc.hCursor = LoadCursor(NULL, IDC_ARROW);
    wc.hbrBackground = (HBRUSH)(COLOR_BTNFACE + 1);
    wc.lpszClassName = "HalalModMenuClass";
    RegisterClassExA(&wc);

    int win_w = 700, win_h = 552;
    int sx = (GetSystemMetrics(SM_CXSCREEN) - win_w) / 2;
    int sy = (GetSystemMetrics(SM_CYSCREEN) - win_h) / 2;

    HWND hwnd = CreateWindowExA(0, "HalalModMenuClass",
                                "Halal Mod v" APP_VERSION " - Settings Menu",
                                WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX,
                                sx, sy, win_w, win_h, NULL, NULL, hinst, NULL);
    if (!hwnd) return 1;

    ShowWindow(hwnd, show);
    UpdateWindow(hwnd);

    MSG msg;
    while (GetMessageA(&msg, NULL, 0, 0) > 0) {
        if (!IsDialogMessageA(hwnd, &msg)) {
            TranslateMessage(&msg);
            DispatchMessageA(&msg);
        }
    }
    return 0;
}
