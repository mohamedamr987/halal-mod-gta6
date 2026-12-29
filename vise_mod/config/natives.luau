-- ============================================================================
-- Halal Mod - Verified Native Binding Table (Fail-Closed Adapter)
-- ============================================================================
-- IMPORTANT:
-- We intentionally DO NOT hardcode guessed 64-bit native hashes!
-- Calling a wrong hash can crash the script thread or destabilize a mission.
--
-- Fill in verified 64-bit hashes from your VISE SDK (`sdk/luau/vise.d.luau`)
-- or `RAGEngineer/GTAVI-Native-Database` (`natives.json`) for Series X 1.0.2.1.
-- Leave any entry as `nil` to keep that feature safely in log-only mode.

return {
    -- Cutscene inspection & skipping
    IS_CUTSCENE_ACTIVE = nil,            -- () -> bool
    STOP_CUTSCENE_IMMEDIATELY = nil,     -- () -> void
    GET_CUTSCENE_TIME = nil,             -- () -> int

    -- Screen fade / audio safety shield
    DO_SCREEN_FADE_OUT = nil,            -- (durationMs: int) -> void
    DO_SCREEN_FADE_IN = nil,             -- (durationMs: int) -> void
    IS_SCREEN_FADED_OUT = nil,           -- () -> bool

    -- Player & Ped inspection
    PLAYER_PED_ID = nil,                 -- () -> Ped
    GET_ENTITY_COORDS = nil,             -- (entity: int, alive: bool) -> Vector3
    GET_ENTITY_MODEL = nil,              -- (entity: int) -> Hash
    IS_PED_MALE = nil,                   -- (ped: Ped) -> bool
    IS_PED_FEMALE = nil,                 -- (ped: Ped) -> bool (optional fallback: not IS_PED_MALE)
    GET_PED_DRAWABLE_VARIATION = nil,    -- (ped: Ped, componentId: int) -> int
    GET_PED_TEXTURE_VARIATION = nil,     -- (ped: Ped, componentId: int) -> int
    SET_PED_COMPONENT_VARIATION = nil,   -- (ped: Ped, componentId: int, drawableId: int, textureId: int, paletteId: int) -> void

    -- Script / world context
    GET_NUMBER_OF_ACTIVE_THREADS = nil,  -- () -> int (if exposed by native DB)
    GET_INTERIOR_FROM_ENTITY = nil,      -- (entity: int) -> Interior
    GET_NAME_OF_ZONE = nil,              -- (x: float, y: float, z: float) -> string
    GET_CLOSEST_PED = nil,               -- optional alternative to ped pool enumerator
}
