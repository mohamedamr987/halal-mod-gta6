-- Auto-generated live config bridge from halal_mod.dll (v0.7.0)
local cfg = {
    rev = 200,
    enabled = true,
    dry_run = false,
    log_verbose = true,
    mission_action = "log_only",
    filter_nudity_and_adult = true,
    filter_strip_clubs = true,
    filter_alcohol_scenes = true,
    filter_gambling_scenes = true,
    filter_music_haram = false,
    warn_enabled = true,
    warn_before_cutscenes = true,
    warn_before_checkpoints = true,
    warn_auto_dismiss_s = 12,
    warn_fade_during = false,
    modesty_enabled = true,
    cover_females = true,
    cover_males = true,
    modesty_action = "dress_modest",
    apply_to_player = false,
    scan_radius_m = 60.0,
    scan_interval_ms = 400,
    last_warning_decision = 0,
}
if type(vise) == "table" and vise.events and vise.events.emit then
    vise.events.emit("halal_mod:config", cfg)
end
return cfg