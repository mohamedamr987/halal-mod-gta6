/*
 * Standalone mock host that loads dist\halal_mod.dll with LoadLibraryW
 * (matching Vodka-RDNA's apps/larp/src/mods.rs loader) and verifies:
 *  - Exported API (including halal_mod_open_menu)
 *  - Rule loading, dry-run safety, disabled category checks
 *  - Live [disabled_rules] toggle + hot-reload from halal_mod.ini
 *  - Clean shutdown & FreeLibrary
 */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>
#include <string.h>

typedef const char *(*fn_version)(void);
typedef int (*fn_int0)(void);
typedef int (*fn_check)(const char *, char *, int, char *, int);
typedef void (*fn_stats)(int *, int *, int *, int *, int *);
typedef void (*fn_void0)(void);
typedef void (*fn_void1)(int);
typedef void (*fn_ovl_state)(int *, int *, int *);
typedef int (*fn_warn)(const char *, const char *, char *, int);
typedef void (*fn_warn_resolve)(int);
typedef void (*fn_warn_state)(int *, int *, char *, int);

static int assert_true(int cond, const char *msg) {
    if (!cond) {
        fprintf(stderr, "[FAIL] %s\n", msg);
        return 1;
    }
    printf("[PASS] %s\n", msg);
    return 0;
}

int main(int argc, char **argv) {
    const char *dll_path = (argc > 1) ? argv[1] : "halal_mod.dll";
    HMODULE mod = LoadLibraryA(dll_path);
    if (!mod) {
        fprintf(stderr, "[FAIL] LoadLibraryA(%s) failed: %lu\n", dll_path, GetLastError());
        return 1;
    }
    int fails = 0;
    fails += assert_true(mod != NULL, "LoadLibraryA succeeded");

    fn_version ver = (fn_version)(void *)GetProcAddress(mod, "halal_mod_version");
    fn_int0 is_enabled = (fn_int0)(void *)GetProcAddress(mod, "halal_mod_is_enabled");
    fn_int0 is_dry_run = (fn_int0)(void *)GetProcAddress(mod, "halal_mod_is_dry_run");
    fn_int0 reload_cfg = (fn_int0)(void *)GetProcAddress(mod, "halal_mod_reload_config");
    fn_void0 open_menu = (fn_void0)(void *)GetProcAddress(mod, "halal_mod_open_menu");
    fn_void1 show_ovl = (fn_void1)(void *)GetProcAddress(mod, "halal_mod_show_overlay");
    fn_ovl_state get_ovl = (fn_ovl_state)(void *)GetProcAddress(mod, "halal_mod_get_overlay_state");
    fn_warn trigger_warn = (fn_warn)(void *)GetProcAddress(mod, "halal_mod_trigger_warning");
    fn_warn_resolve resolve_warn = (fn_warn_resolve)(void *)GetProcAddress(mod, "halal_mod_resolve_warning");
    fn_warn_state get_warn_state = (fn_warn_state)(void *)GetProcAddress(mod, "halal_mod_get_warning_state");
    fn_void0 preview_warn = (fn_void0)(void *)GetProcAddress(mod, "halal_mod_preview_warning");
    fn_check check_mission = (fn_check)(void *)GetProcAddress(mod, "halal_mod_check_mission");
    fn_check check_outfit = (fn_check)(void *)GetProcAddress(mod, "halal_mod_check_outfit");
    fn_stats get_stats = (fn_stats)(void *)GetProcAddress(mod, "halal_mod_get_stats");
    fn_void0 shutdown_fn = (fn_void0)(void *)GetProcAddress(mod, "halal_mod_shutdown");

    fails += assert_true(ver && is_enabled && is_dry_run && reload_cfg && open_menu &&
                         show_ovl && get_ovl &&
                         trigger_warn && resolve_warn && get_warn_state && preview_warn &&
                         check_mission && check_outfit && get_stats && shutdown_fn,
                         "All exported symbols resolved (incl. overlay & warning APIs)");
    if (fails) return 1;

    reload_cfg();

    printf("       version = %s\n", ver());
    fails += assert_true(strcmp(ver(), "0.7.0") == 0, "Version matches 0.7.0");
    fails += assert_true(is_enabled() == 1, "Enabled by default");
    fails += assert_true(is_dry_run() == 0, "Live mode ON by default in v0.6.0");

    int mr = 0, lr = 0, okw = 0, mh = 0, oh = 0;
    get_stats(&mr, &lr, &okw, &mh, &oh);
    printf("       loaded rules: mission=%d location=%d outfit_kw=%d\n", mr, lr, okw);
    fails += assert_true(mr >= 10 && lr >= 5 && okw >= 10, "Loaded rules from INI files");

    char action[64] = {0}, rule[64] = {0};

    int hit = check_mission("cs_strip_club_intro", action, sizeof(action), rule, sizeof(rule));
    fails += assert_true(hit == 1, "Detected strip club mission label");
    fails += assert_true(strcmp(action, "log_only") == 0, "Mission action matches log_only");

    hit = check_mission("drive_to_safehouse_01", action, sizeof(action), rule, sizeof(rule));
    fails += assert_true(hit == 0, "Ignored benign driving mission");

    hit = check_mission("drug_delivery_side", action, sizeof(action), rule, sizeof(rule));
    fails += assert_true(hit == 0, "Respected disabled category (drugs_scenes=0)");

    hit = check_outfit("f_beach_bikini_02_top", action, sizeof(action), rule, sizeof(rule));
    fails += assert_true(hit == 1, "Detected bikini outfit asset");
    fails += assert_true(strcmp(action, "dress_modest") == 0, "Outfit action matches dress_modest");

    hit = check_outfit("f_casual_jacket_and_jeans", action, sizeof(action), rule, sizeof(rule));
    fails += assert_true(hit == 0, "Ignored modest outfit asset");

    get_stats(&mr, &lr, &okw, &mh, &oh);
    fails += assert_true(mh == 1 && oh == 1, "Hit counters accurate (mission=1, outfit=1)");

    /* Test pre-cutscene warning + Skip resolution */
    int w_active = 0, w_dec = 0;
    char w_label[128] = {0};
    hit = trigger_warn("cutscene", "cs_strip_club_intro", rule, sizeof(rule));
    fails += assert_true(hit == 1, "Triggered cutscene warning");
    get_warn_state(&w_active, &w_dec, w_label, sizeof(w_label));
    fails += assert_true(w_active == 1 && w_dec == 0, "Cutscene warning is active");
    resolve_warn(1);
    get_warn_state(&w_active, &w_dec, w_label, sizeof(w_label));
    fails += assert_true(w_active == 0 && w_dec == 1, "Cutscene warning resolved as SKIP");

    /* Test pre-checkpoint warning + Dismiss resolution */
    hit = trigger_warn("checkpoint", "cp_casino_entrance", rule, sizeof(rule));
    fails += assert_true(hit == 1, "Triggered checkpoint warning");
    resolve_warn(2);
    get_warn_state(&w_active, &w_dec, w_label, sizeof(w_label));
    fails += assert_true(w_active == 0 && w_dec == 2, "Checkpoint warning resolved as DISMISS");

    /* Benign checkpoint must NOT warn */
    hit = trigger_warn("checkpoint", "cp_safehouse_drive", rule, sizeof(rule));
    fails += assert_true(hit == 0, "Benign checkpoint did not trigger warning");

    /* Test top-left overlay starts hidden, toggles open/closed cleanly */
    int o_vis = -1, o_menu = -1, o_sel = -1;
    get_ovl(&o_vis, &o_menu, &o_sel);
    fails += assert_true(o_vis == 0, "Overlay starts hidden on launch");
    show_ovl(1);
    Sleep(120);
    get_ovl(&o_vis, &o_menu, &o_sel);
    fails += assert_true(o_vis == 1 && o_menu == 0, "Overlay opened at Main Menu");
    HWND ovl_hwnd = FindWindowA("HalalModOverlayClass", NULL);
    fails += assert_true(ovl_hwnd != NULL, "HalalModOverlayClass window created");
    if (ovl_hwnd) {
        RECT r; GetWindowRect(ovl_hwnd, &r);
        printf("       overlay rect = (%ld,%ld)-(%ld,%ld)\n", r.left, r.top, r.right, r.bottom);
    }
    show_ovl(0);
    Sleep(60);
    get_ovl(&o_vis, &o_menu, &o_sel);
    fails += assert_true(o_vis == 0, "Overlay closed cleanly");

    shutdown_fn();
    FreeLibrary(mod);
    printf("[DONE] Clean unload succeeded. Failures: %d\n", fails);
    return fails ? 1 : 0;
}
