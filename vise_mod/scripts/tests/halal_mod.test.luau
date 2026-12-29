-- Verify Halal Mod v0.7.3 filtering (animals, cops/uniforms, modest NPCs, bikini & shirtless)
local T = require("vise_test")

local PLAYER = "player_ped_handle"
local SEAGULL = "ped_seagull"
local DOG = "ped_dog"
local NON_HUMAN = "ped_nonhuman"
local ANIMAL_FLAG = "ped_animal_flag"
local COP_REL = "ped_cop_rel"
local COP_LAW = "ped_cop_law"
local POLICE_UNIFORM = "ped_police_uniform"
local MODEST_F = "ped_modest_f"
local BIKINI_F = "ped_bikini_f"
local SHIRTLESS_M = "ped_shirtless_m"

local MODELS = {
    [PLAYER] = "0x5EFE239AA3EEA47F",
    [SEAGULL] = "0x2804EC5DF4CCB358",        -- crb_gull_laughing_m_00
    [DOG] = "0xED4418E4994E2A59",            -- crm_dog_carolina_m_00
    [NON_HUMAN] = "0x1111111111111111",      -- IS_PED_HUMAN = false
    [ANIMAL_FLAG] = "0x2222222222222222",    -- GET_IS_ANIMAL = true
    [COP_REL] = "0x3333333333333333",        -- rel = cop (0xA49E591C)
    [COP_LAW] = "0x4444444444444444",        -- law faction = 0x55556666
    [POLICE_UNIFORM] = "0x5555555555555555", -- wears garment_armortorsolaw_fr1
    [MODEST_F] = "0x6666666666666666",       -- hoodie + bootcut jeans
    [BIKINI_F] = "0x7777777777777777",       -- bikini top
    [SHIRTLESS_M] = "0x8888888888888888",    -- no clothes
}

local ITEMS = {
    [POLICE_UNIFORM] = { "0x44E21C9024FA27F3" },                        -- garment_armortorsolaw_fr1
    [MODEST_F] = { "0x44E21C902F617C6D", "0x44E21C904A035119" },        -- hoodie + jeans
    [BIKINI_F] = { "0x44E21C902DB3D228" },                              -- Ribbon Tie Bikini Top
    [SHIRTLESS_M] = {},
}

local IS_MALE = {
    [PLAYER] = true,
    [SEAGULL] = false,
    [DOG] = true,
    [NON_HUMAN] = false,
    [ANIMAL_FLAG] = false,
    [COP_REL] = false,
    [COP_LAW] = false,
    [POLICE_UNIFORM] = false,
    [MODEST_F] = false,
    [BIKINI_F] = false,
    [SHIRTLESS_M] = true,
}

local next_col = 1
local col_owner: { [number]: string } = {}
local removed_items: { [string]: { number } } = {}
local inserted_items: { [string]: { string } } = {}
local loaded_cols: { [number]: boolean } = {}
local applied_peds: { [string]: boolean } = {}

T.fake("PLAYER::PLAYER_PED_ID", "h", PLAYER)
T.fake("ENTITY::GET_ENTITY_COORDS", function(h)
    if h == PLAYER then return 2174.0, 525.0, 3.0 end
    return 2178.0, 526.0, 3.0
end)
T.fake("ENTITY::GET_ENTITY_MODEL", function(h) return MODELS[h] or "0x0" end)
T.fake("PED::IS_PED_MALE", function(h) return IS_MALE[h] == true end)
T.fake("PED::IS_PED_HUMAN", function(h) return h ~= NON_HUMAN end)
T.fake("ENTITY::GET_IS_ANIMAL", function(h) return h == ANIMAL_FLAG end)
T.fake("PED::GET_PED_RELATIONSHIP_GROUP_HASH", function(h)
    if h == COP_REL then return 0xA49E591C end
    return 0x47033600
end)
T.fake("LAW::_GET_LAW_FACTION_OF_PED", function(h)
    if h == COP_LAW then return 0x55556666 end
    return 0
end)
T.fake("PED::_GET_EQUIPPED_OUTFIT_FOR_PED", "u32", 0)
T.fake("ANIMSCENE::_IS_CUTSCENE_PLAYING", "b", false)
T.fake("CAMERA::_REVOKE_SCREEN_FADE_OUT", function() end)
T.fake("VISE::_POOL_GET_COUNT", function() return 10 end)
T.fake("VISE::_POOL_SNAPSHOT", function() return 10 end)
T.fake("VISE::_POOL_SNAPSHOT_AT", function(_pool, i)
    local all = { SEAGULL, DOG, NON_HUMAN, ANIMAL_FLAG, COP_REL, COP_LAW, POLICE_UNIFORM, MODEST_F, BIKINI_F, SHIRTLESS_M }
    return all[i + 1]
end)
T.fake("ITEMDATABASE::ITEMDATABASE_FILLOUT_ITEM_INFO", function(item_hash, buf)
    buffer.writeu32(buf, 0x18, item_hash)
    return true
end)
T.fake("MISC::_REQUEST_OUTFIT_COLLECTION", function()
    local c = next_col
    next_col += 1
    return c
end)
T.fake("MISC::_COPY_PED_OUTFIT_TO_COLLECTION", function(ped, c)
    col_owner[c] = ped
    return true
end)
T.fake("VISE::_GET_OUTFIT_COLLECTION_ITEM", function(c, idx)
    local owner = col_owner[c]
    local list = ITEMS[owner]
    if list == nil then return nil end
    return list[idx + 1]
end)
T.fake("MISC::_REMOVE_OUTFIT_COLLECTION_ITEM", function(c, h)
    local owner = col_owner[c] or "?"
    removed_items[owner] = removed_items[owner] or {}
    table.insert(removed_items[owner], h)
    return true
end)
T.fake("MISC::_INSERT_OUTFIT_COLLECTION_ITEM", function(c, pair)
    local owner = col_owner[c] or "?"
    inserted_items[owner] = inserted_items[owner] or {}
    table.insert(inserted_items[owner], tostring(pair))
    return true
end)
T.fake("VISE::_LOAD_OUTFIT_COLLECTION", function(c)
    loaded_cols[c] = true
    return true
end)
T.fake("MISC::_GET_APPEARANCE_OF_OUTFIT_COLLECTION", function(c)
    if loaded_cols[c] then return "req_" .. tostring(c) end
    return nil
end)
T.fake("MISC::_HAS_OUTFIT_REQUEST_LOADED", function(_req) return true end)
T.fake("INVENTORY::_APPLY_INVENTORY_ITEM_TO_PED", function(ped, _req, _flag)
    applied_peds[ped] = true
    return true
end)
T.fake("MISC::_RELEASE_OUTFIT_COLLECTION", function() end)

T.after(7.0, function()
    -- Animals must NEVER be dressed
    assert(not applied_peds[SEAGULL], "seagull was dressed!")
    assert(not applied_peds[DOG], "dog was dressed!")
    assert(not applied_peds[NON_HUMAN], "non-human ped was dressed!")
    assert(not applied_peds[ANIMAL_FLAG], "GET_IS_ANIMAL ped was dressed!")
    -- Police & uniformed NPCs must NEVER be dressed
    assert(not applied_peds[COP_REL], "cop (rel group) was dressed!")
    assert(not applied_peds[COP_LAW], "cop (law faction) was dressed!")
    assert(not applied_peds[POLICE_UNIFORM], "policewoman (uniform item) was dressed!")
    -- Already-modest female must NOT be overwritten
    assert(not applied_peds[MODEST_F], "already-modest female was overwritten!")
    -- Bikini woman MUST be dressed AND have bikini top removed first
    assert(applied_peds[BIKINI_F] == true, "bikini woman was NOT dressed!")
    assert(removed_items[BIKINI_F] ~= nil and removed_items[BIKINI_F][1] == 0x2DB3D228, "bikini top was NOT removed!")
    assert(inserted_items[BIKINI_F] ~= nil and #inserted_items[BIKINI_F] == 2, "bikini woman did not get top+bottom!")
    -- Shirtless man MUST be dressed with top+bottom
    assert(applied_peds[SHIRTLESS_M] == true, "shirtless man was NOT dressed!")
    assert(inserted_items[SHIRTLESS_M] ~= nil and #inserted_items[SHIRTLESS_M] == 2, "shirtless man did not get top+bottom!")
    T.pass("Halal Mod v0.7.3 passed all animal, police, uniform, modest, bikini, and shirtless assertions")
    T.finish()
end)
