--!strict
-- ============================================================================
-- Halal Mod (v0.7.7) - Full Pool Scan + Speedo Tag Probe + Cooldown Retries
-- ============================================================================
-- Fixes in v0.7.7:
--   * Scans ALL live peds (World.get_all_peds(1024) instead of truncating at
--     arbitrary slot 256) so nearby bikini/club women are never skipped!
--   * Replaces permanent 4-try give-up with cooldown retries (up to 12 tries,
--     6s stream timeout, keeps bottoms on females through try 6, falls back
--     to _COPY_APPEARANCE_OF_PED_TO_OUTFIT_COLLECTION when copy returns 0 items).
--   * Probes unnamed/swim male NPCs with MALE_TOO_SHORT_TAGS (speedo, briefs,
--     underwear, boxers, swimsuit, swimwear, bikini, thong, towel, etc.) —
--     covers Speedos/briefs/swimsuits in hoodie + long pants while keeping
--     men in normal shorts/shirts/pants untouched!
--   * Expands clubwear/bikini strip tags (bodysuit, fishnet, stockings, leotard,
--     catsuit, monokini, swim, thong, halter, tubetop, strapless, cropped).
--   * Logs exact JOB_FAIL reasons and pool counts for diagnostics.

local World = require("world_helpers")

type LiveCfg = {
    rev: number?,
    enabled: boolean,
    dry_run: boolean,
    log_verbose: boolean,
    mission_action: string,
    filter_nudity_and_adult: boolean,
    filter_strip_clubs: boolean,
    filter_alcohol_scenes: boolean,
    filter_gambling_scenes: boolean,
    filter_music_haram: boolean,
    warn_enabled: boolean,
    warn_before_cutscenes: boolean,
    warn_before_checkpoints: boolean,
    warn_auto_dismiss_s: number,
    warn_fade_during: boolean,
    modesty_enabled: boolean,
    cover_females: boolean,
    cover_males: boolean,
    modesty_action: string?,
    apply_to_player: boolean,
    scan_radius_m: number,
    scan_interval_ms: number,
    last_warning_decision: number?,
}

local cfg: LiveCfg = {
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
    scan_interval_ms = 350,
    last_warning_decision = 0,
}

local DEFAULT_OUTFIT_VARIANT = 0x44E21C90
local FEMALE_FALLBACK_TOP = 0x2F617C6D -- Key Lento Sunset Hoodie (female)
local MALE_FALLBACK_TOP = 0x33BA6DB2   -- Second-Hand Sweatshirt (male)
local MAX_STARTS_PER_SCAN = 4
local MAX_ATTEMPTS = 12
local JOB_TIMEOUT_S = 6.0

-- Female (_fr1_) full-length modest tops (cropped Eris hoodies excluded)
local FEMALE_TOPS: { number } = {
    0x2F617C6D, -- Key Lento Sunset Hoodie (Light Gray)
    0xDC3AD621, -- Key Lento Sunset Hoodie (White)
    0x0A75B296, -- Key Lento Sunset Hoodie (Pale Blue)
    0xB4468639, -- Key Lento Sunset Hoodie (Burgundy)
    0xE277629A, -- Key Lento Sunset Hoodie (Cream)
    0xB96F5915, -- San Fierro Football Sweatshirt (Gray)
    0x0BB17D98, -- Liberty City Beavers Sweatshirt (White)
    0x996C190F, -- Puerto Del Sol Sweatshirt (Gray)
}

-- Female (_fr1_) full-length bottoms (jeans, baggy cargos, sweatpants)
local FEMALE_BOTTOMS: { number } = {
    0x4A035119, -- Bootcut Jeans (Bleached Indigo)
    0x5EE07AD3, -- Bootcut Jeans (Bleached Black)
    0x2C0E1527, -- Bootcut Jeans (Light Gray Wash)
    0xD565A90C, -- Baggy Cargos (Stone)
    0xF1E96213, -- Baggy Cargos (Muted Green)
    0x5D8591E7, -- Cuffed Utility Cargos (Black)
    0xAA9A3750, -- Terry Sweatpants (White)
    0xCF91278D, -- Terry Sweatpants (Baby Blue)
}

-- Male (_mr1_) full-length modest tops (hoodies & sweatshirts)
local MALE_TOPS: { number } = {
    0x68012ED4, -- Key Lento Sunset Hoodie (Midnight Blue)
    0x8F0D2890, -- Orson Keele Pullover Hoodie (White)
    0xDC60C336, -- Shodi Logo Hoodie (Light Gray)
    0xEBC361FB, -- Shodi Pullover Hoodie (Dark Blue)
    0xBD9D85B0, -- Drip Drops Pullover Hoodie (Light Gray)
    0x57CDBA0E, -- Drip Drops Pullover Hoodie (Black)
    0xAA41DEF9, -- Drip Drops Pullover Hoodie (Forest Green)
    0x33BA6DB2, -- Sweatshirt (Gray)
}

-- Male (_mr1_) full-length bottoms (used only when shorter than normal shorts or unknown swimwear)
local MALE_BOTTOMS: { number } = {
    0xE733A197, -- Pre-Loved Slim Fit Jeans (Dark Faded Black)
    0xC5995E5F, -- Pre-Loved Slim Fit Jeans (Light Gray Wash)
    0x67D9CB18, -- Cargos (Olive)
    0x0D079399, -- Large Pocket Cargos (Khaki)
    0x278B48A0, -- Hunting Cargos (Forest Camo)
    0x08E4B12C, -- Leather Jeans (Black)
}

-- Garment-only tags for MISC::_REMOVE_OUTFIT_COLLECTION_ITEMS_WITH_TAG.
-- NEVER include body/identity tags (head, heads, hair, hairstyles, eyes, skin,
-- teeth, stubble, body, legs, torso, arms, hands, feet) or shoes/accessories!
-- Core confirmed tags from VISE docs/luau-cookbook.md:
--   tops, tshirts, bras, bikini, bottoms, shorts, skirts
local TOP_TAG_NAMES: { string } = {
    "tops", "tshirts", "bras", "bikini", "bikinitop", "bikinitops", "bratops",
    "shirts", "blouses", "sweaters", "sweatshirts", "hoodies", "jackets",
    "coats", "outerwear", "vests", "tanktops", "tanktop", "tank", "tanks",
    "croptops", "croptop", "cropped", "crops", "corsets", "bustiers",
    "coverups", "midlayer", "baselayer", "halter", "haltertop", "tubetop",
    "tube", "strapless", "top", "shirt", "bra", "bikinis",
}

local BOTTOM_TAG_NAMES: { string } = {
    "bottoms", "shorts", "skirts", "dresses", "dress", "swimwear", "swimsuits",
    "swimsuit", "swim", "underwear", "panties", "lingerie", "bodysuits",
    "bodysuit", "catsuit", "leotard", "monokini", "fishnet", "fishnets",
    "stockings", "jumpsuits", "rompers", "overalls", "leggings", "tights",
    "pants", "jeans", "trousers", "miniskirts", "minidresses", "bikinibottom",
    "bikinibottoms", "boxers", "briefs", "swimbriefs", "speedo", "speedos",
    "thong", "thongs", "trunks", "towels", "towel", "undies", "onepiece",
    "onepieces", "fullbody", "nightwear", "sleepwear", "robe", "robes",
    "pajamas", "bottom", "skirt", "short", "pant", "jean",
}

-- Tags that indicate a man is wearing something SHORTER than normal shorts
-- (strictly excludes "short", "shorts", "bottom", "bottoms", "pants", "jeans"!)
local MALE_TOO_SHORT_TAG_NAMES: { string } = {
    "speedo", "speedos", "briefs", "swimbriefs", "swimbrief",
    "underwear", "undies", "boxers", "panties", "lingerie",
    "bikini", "bikinibottom", "bikinibottoms", "thong", "thongs",
    "towel", "towels", "jockstrap", "swimsuit", "swimsuits", "swimwear",
    "swim", "monokini", "budgiesmugglers", "beachbriefs", "micro",
}

-- Standard JOAAT32 hashes for law enforcement / emergency / security groups
local LAW_REL_GROUPS: { [number]: boolean } = {
    [0xA49E591C] = true, -- cop (verified live on Vice Beach police + EMTs)
    [0x79FBB0C5] = true, -- police
    [0x9BAA707C] = true, -- sheriff
    [0x98787966] = true, -- swat
    [0x11CA4541] = true, -- law
    [0x2A318608] = true, -- rel_cop
    [0xB08D4479] = true, -- rel_police
    [0x28AE66AB] = true, -- rel_law
    [0x6AF316DB] = true, -- rel_law_enforcement
    [0xF50B51B7] = true, -- security_guard
    [0x7A9E9509] = true, -- rel_security_guard
    [0xE3D976F3] = true, -- army
    [0xAD7B8C13] = true, -- military
    [0x32E72061] = true, -- rel_army
    [0xB0423AA0] = true, -- medic
    [0xFC2CA767] = true, -- fireman
    [0xE609BB4B] = true, -- paramedic
    [0x6A7CF894] = true, -- rel_medic
    [0xDB486699] = true, -- rel_fire
}

local ANIMAL_MODELS: { [string]: boolean } = {
    ["0x006B6DFC5EEB3E19"] = true, ["0x00A7CA802D95CF65"] = true, ["0x00B008B15630F9F8"] = true, ["0x03BB33360683F90B"] = true, -- vise-validate: model-hash
    ["0x04018E13211264C8"] = true, ["0x04739EA95782A9C9"] = true, ["0x0579851101E049D1"] = true, ["0x06AE53F9F9416B58"] = true, -- vise-validate: model-hash
    ["0x0972600D7E9EA1EC"] = true, ["0x09DF2A8FEA549FC7"] = true, ["0x0A7F85B3E3323FAE"] = true, ["0x0A96439A006436D6"] = true, -- vise-validate: model-hash
    ["0x0B135E2D42816BCB"] = true, ["0x0C667DA1D98DF38F"] = true, ["0x0D218D6D1BC9A48E"] = true, ["0x0D8BB09A64DBF5F9"] = true, -- vise-validate: model-hash
    ["0x11407CE84A6C4684"] = true, ["0x124BF883A1E481BB"] = true, ["0x134769313A7D4BB8"] = true, ["0x13ABF047DDA07FBD"] = true, -- vise-validate: model-hash
    ["0x147405EB1BD01145"] = true, ["0x14DD6EE78894DBED"] = true, ["0x150551C453EA7AF1"] = true, ["0x15E27C8DD4E7B55B"] = true, -- vise-validate: model-hash
    ["0x16CE78044EED2B21"] = true, ["0x16D9C21E0562FBFB"] = true, ["0x16F688DD327AB1AF"] = true, ["0x19C29F14560B5178"] = true, -- vise-validate: model-hash
    ["0x1B875A15A0B28457"] = true, ["0x1BB77C8D529BAC74"] = true, ["0x1BBCE74E70DFE583"] = true, ["0x1C0F8062993A5CE7"] = true, -- vise-validate: model-hash
    ["0x1CFE14F55D98CE23"] = true, ["0x1D114E22446C969D"] = true, ["0x1EB9238F686A8FFC"] = true, ["0x1F1EF3358EC2F4BC"] = true, -- vise-validate: model-hash
    ["0x1FC105F712AC5FFE"] = true, ["0x20637CADD3E166C4"] = true, ["0x20A01E0A3DFB74DF"] = true, ["0x21C22A21438D2714"] = true, -- vise-validate: model-hash
    ["0x238089A714D7AC04"] = true, ["0x23FB60934E938F92"] = true, ["0x261B04D6FAF12141"] = true, ["0x26417F50D0746FE7"] = true, -- vise-validate: model-hash
    ["0x2804EC5DF4CCB358"] = true, ["0x28AA5A0B4023564A"] = true, ["0x2921491F2AC19A7B"] = true, ["0x2B36F9213FE774F5"] = true, -- vise-validate: model-hash
    ["0x2B85548FF876EBAC"] = true, ["0x2BAC3FDB15AB81A9"] = true, ["0x2DA2039A58ECB543"] = true, ["0x2F357042A15FAD2D"] = true, -- vise-validate: model-hash
    ["0x2FF03F5EA4157F80"] = true, ["0x2FFE1F58C74E6F91"] = true, ["0x3043EB5B92788CE1"] = true, ["0x31A72D634EE06CFC"] = true, -- vise-validate: model-hash
    ["0x3221ACA0CDC1F58D"] = true, ["0x32AB66A590F10B28"] = true, ["0x3483B991545EB8C3"] = true, ["0x368842D42E48262F"] = true, -- vise-validate: model-hash
    ["0x36AFAD903A6373FB"] = true, ["0x37DCBB4393B34BD3"] = true, ["0x3851359D5123190C"] = true, ["0x3899C402EF91761F"] = true, -- vise-validate: model-hash
    ["0x389F3B73FB0A0D87"] = true, ["0x394D5729078711DB"] = true, ["0x397755239C9BED8E"] = true, ["0x3B07B997653A57C7"] = true, -- vise-validate: model-hash
    ["0x3B7318464FD78059"] = true, ["0x3C01CDE11F3550CE"] = true, ["0x3CD15BC7AE86F886"] = true, ["0x3F6AC9CC05284F83"] = true, -- vise-validate: model-hash
    ["0x3FEAC7E484A76A55"] = true, ["0x4014084A72F4F532"] = true, ["0x417BD40508A721A1"] = true, ["0x41DB242711A2662C"] = true, -- vise-validate: model-hash
    ["0x428AC324A19BFBBA"] = true, ["0x43593B465A4CAEE5"] = true, ["0x44C11C94F8351E3F"] = true, ["0x4543FAFF6B46C0C7"] = true, -- vise-validate: model-hash
    ["0x45B215F3E2E37C29"] = true, ["0x46BD640CDD63D62D"] = true, ["0x46D06C3AFD2299E8"] = true, ["0x47848F158B3BCBB2"] = true, -- vise-validate: model-hash
    ["0x4AA229ACA02A13CB"] = true, ["0x4B600D7CC43F914B"] = true, ["0x4CEF56F74A60D46A"] = true, ["0x4F1EA219DAA1FD01"] = true, -- vise-validate: model-hash
    ["0x4FE7CCDEF490A242"] = true, ["0x502A0DAC6F986643"] = true, ["0x50781DF9655BC276"] = true, ["0x524F727E17D9E3DA"] = true, -- vise-validate: model-hash
    ["0x530119CE2C8C2C7B"] = true, ["0x5346443AEC578397"] = true, ["0x540996C4036DDA07"] = true, ["0x55583DCC6F7F4F4D"] = true, -- vise-validate: model-hash
    ["0x567E5686EE64E605"] = true, ["0x5768F373FBEB1D09"] = true, ["0x590C4FEC573771A1"] = true, ["0x5A35DA930DAC25E3"] = true, -- vise-validate: model-hash
    ["0x5B60C3986164BFBB"] = true, ["0x5BA85D8A8C5DF8FF"] = true, ["0x5BDB951FD578A409"] = true, ["0x60484B4C8192A3B9"] = true, -- vise-validate: model-hash
    ["0x60B6B703517AE350"] = true, ["0x617DEE7EADF9B4E4"] = true, ["0x6380BA3264E90DFF"] = true, ["0x63CD79FA8E9A2350"] = true, -- vise-validate: model-hash
    ["0x654A68ABE90DC342"] = true, ["0x66AF9CE05E7DB99C"] = true, ["0x69013EA33CA9D767"] = true, ["0x696AD784718503C1"] = true, -- vise-validate: model-hash
    ["0x698E5BAC8D94EA77"] = true, ["0x69B3CE595C36A94F"] = true, ["0x6BF3296CA050F086"] = true, ["0x6C1530B04FACC889"] = true, -- vise-validate: model-hash
    ["0x6DE86F7C80E4767B"] = true, ["0x6F4CD19325065B7F"] = true, ["0x72FA12A8666EFEF6"] = true, ["0x7443A70527844EB4"] = true, -- vise-validate: model-hash
    ["0x7527005B005C813E"] = true, ["0x756FFE347C563523"] = true, ["0x757D29DD008C9A10"] = true, ["0x75A05266990C8F4B"] = true, -- vise-validate: model-hash
    ["0x763AEC56FEF02612"] = true, ["0x77DC3510037DCE9B"] = true, ["0x785067786233950A"] = true, ["0x794B7CF4C221BC3C"] = true, -- vise-validate: model-hash
    ["0x79B88D477D9BB0D3"] = true, ["0x7A838884E2AD865C"] = true, ["0x7B17DF6E9F694C8F"] = true, ["0x7B9AE43FD3812ABC"] = true, -- vise-validate: model-hash
    ["0x7DB8AF74BA896E37"] = true, ["0x7EB1764F767D6DB6"] = true, ["0x7EFE132328B8A025"] = true, ["0x7F0C451F063187D9"] = true, -- vise-validate: model-hash
    ["0x7F9C9A53448B095E"] = true, ["0x7FAA4948BF9821A5"] = true, ["0x80EEF5A7F4B0D9A7"] = true, ["0x813496669306689D"] = true, -- vise-validate: model-hash
    ["0x849096680F879F41"] = true, ["0x86D61B446B73A0F8"] = true, ["0x86F582C846A9860E"] = true, ["0x886820B8B82C3E9E"] = true, -- vise-validate: model-hash
    ["0x89123293AF13E8B0"] = true, ["0x8948195E4814E12E"] = true, ["0x8B19306E7F81E808"] = true, ["0x8C685EA75A1C78D2"] = true, -- vise-validate: model-hash
    ["0x8CC3B15E89B87F37"] = true, ["0x8D8BB9C60CC63D76"] = true, ["0x8E247A08E7E47EFC"] = true, ["0x8EBF18A914C983AF"] = true, -- vise-validate: model-hash
    ["0x90672F82474E460F"] = true, ["0x9358E3A84ADD3C63"] = true, ["0x93E7B25792C942F7"] = true, ["0x94C42965DC9945D4"] = true, -- vise-validate: model-hash
    ["0x96C46FF5B2DF4D34"] = true, ["0x984A14C449F3CDB2"] = true, ["0x9957513219147E9C"] = true, ["0x9C2151090FF80B2A"] = true, -- vise-validate: model-hash
    ["0x9F0F8BC9AA7474B5"] = true, ["0x9FAFF57301B2D64B"] = true, ["0xA069DB761A405E2F"] = true, ["0xA09E694941B76EC4"] = true, -- vise-validate: model-hash
    ["0xA13F54B1AF590A18"] = true, ["0xA2EEE55DE09E0892"] = true, ["0xA4042CEBCB47589E"] = true, ["0xA4BC403328D25299"] = true, -- vise-validate: model-hash
    ["0xA6DA38950FE0CD06"] = true, ["0xA7CF530F0F0C474F"] = true, ["0xA81503572F836490"] = true, ["0xA89CE0D2D897711A"] = true, -- vise-validate: model-hash
    ["0xA90728165725A86D"] = true, ["0xA935F87073B6349B"] = true, ["0xAB0489377890EA63"] = true, ["0xAC1AD04D7334E54B"] = true, -- vise-validate: model-hash
    ["0xAC8542F2AC438A96"] = true, ["0xAF03E34B3CAEFB2A"] = true, ["0xB232025905F80B59"] = true, ["0xB2B38E40FE17F532"] = true, -- vise-validate: model-hash
    ["0xB2C77AE94D15791C"] = true, ["0xB583B1BEC277B731"] = true, ["0xB63445F9AC41BF1A"] = true, ["0xB6A3DAC55A48CBAF"] = true, -- vise-validate: model-hash
    ["0xB6E532E2CA5A44DB"] = true, ["0xB6F798137791350D"] = true, ["0xB778A297C781F9F8"] = true, ["0xB8D81A56022438CD"] = true, -- vise-validate: model-hash
    ["0xBA83FD7BCC9015C9"] = true, ["0xBA88840521297B20"] = true, ["0xBDD54D10ADBAC9D8"] = true, ["0xBF0968D0E726B44C"] = true, -- vise-validate: model-hash
    ["0xBFD0011105057E26"] = true, ["0xC141C11066A12B8F"] = true, ["0xC24CB5299FDF7046"] = true, ["0xC4E07D71B2C0169C"] = true, -- vise-validate: model-hash
    ["0xC5B27CA43A97C6F4"] = true, ["0xC6E7E49266B1EE9F"] = true, ["0xC70D3751ADB2F360"] = true, ["0xC8075BDF1823F37E"] = true, -- vise-validate: model-hash
    ["0xC938B3B02E22482C"] = true, ["0xC968E5447A26CB76"] = true, ["0xC9B1F3598F911CB1"] = true, ["0xC9F1FF591AA8C2E2"] = true, -- vise-validate: model-hash
    ["0xCAFD90900985BFF8"] = true, ["0xCB7E79FB88843E3B"] = true, ["0xCBA22053E601503A"] = true, ["0xCBA36F16F60127AB"] = true, -- vise-validate: model-hash
    ["0xCC163C23E5B4C53A"] = true, ["0xCCE78F4460AAE5DE"] = true, ["0xCE236E48E657B076"] = true, ["0xCF12CC90403B0EC9"] = true, -- vise-validate: model-hash
    ["0xD067B5F0EDEAFCCF"] = true, ["0xD0D9D90B4952D157"] = true, ["0xD2EB9FFBE65A59E4"] = true, ["0xD4895EB93B0B210D"] = true, -- vise-validate: model-hash
    ["0xD4B6BD5542F359A2"] = true, ["0xD5A1FD9B84AE619A"] = true, ["0xD824844D21A18524"] = true, ["0xD955E0D015E02B62"] = true, -- vise-validate: model-hash
    ["0xD9FAD6DC1C50C60C"] = true, ["0xDA416CD962204047"] = true, ["0xDBBA7C3D07B76953"] = true, ["0xDD7F9E77506B9B78"] = true, -- vise-validate: model-hash
    ["0xDD858E36C43748F1"] = true, ["0xDF44DF5198CAF527"] = true, ["0xE07715A62483A78F"] = true, ["0xE33C86AE4646CB4E"] = true, -- vise-validate: model-hash
    ["0xE3B9AC6FEE19E020"] = true, ["0xE502DFE97EC6494E"] = true, ["0xE525FB690D0F7922"] = true, ["0xE5AC21F019D0FEAB"] = true, -- vise-validate: model-hash
    ["0xE69175F200B551C1"] = true, ["0xE6BB03754CFEC831"] = true, ["0xE7F7F58DC54686D9"] = true, ["0xE822A22C68E824A8"] = true, -- vise-validate: model-hash
    ["0xE90F78054BF7F874"] = true, ["0xEB46F3055CFCD3B6"] = true, ["0xEC7925849ED0145C"] = true, ["0xED4418E4994E2A59"] = true, -- vise-validate: model-hash
    ["0xEDAC520B2013A1B1"] = true, ["0xEFF1C667AF06119D"] = true, ["0xF0BB751A736358B5"] = true, ["0xF214BEDDCCA5D317"] = true, -- vise-validate: model-hash
    ["0xF2ECFE4F3DADC788"] = true, ["0xF32D888726E0B25E"] = true, ["0xF3928FEB8B3A9E6A"] = true, ["0xF4023397EF3B54C1"] = true, -- vise-validate: model-hash
    ["0xF531FC253EC0DCAA"] = true, ["0xF54FE917BD4C3602"] = true, ["0xF57BB1C97ED148F6"] = true, ["0xF5AFAB9D3DC3D199"] = true, -- vise-validate: model-hash
    ["0xF5D268E5D381D898"] = true, ["0xF66D786383A564C6"] = true, ["0xF85DA27F7CF047AE"] = true, ["0xF91F69A1FA7E3482"] = true, -- vise-validate: model-hash
    ["0xF9E6D0D00315F95F"] = true, ["0xFB70E5F41A8EB361"] = true, ["0xFC68E808B510F820"] = true, ["0xFF5E4870D8D101D6"] = true, -- vise-validate: model-hash
    ["0xFF86739986095A63"] = true, -- vise-validate: model-hash
}

local SERVICE_MODELS: { [string]: boolean } = {
    ["0x0F020235CF8C75C3"] = true, ["0x12CD96FF8452592A"] = true, ["0x15F5FCD02A72293B"] = true, ["0x186DDF6F4B4D496C"] = true, -- vise-validate: model-hash
    ["0x1BEA588ACACF75AD"] = true, ["0x271C0AC455253A38"] = true, ["0x31AF7A67D00A3DA8"] = true, ["0x36C6DFE548D27FD5"] = true, -- vise-validate: model-hash
    ["0x397ADC12AC14EEE3"] = true, ["0x477907AEFE9D4C6B"] = true, ["0x6134999300302880"] = true, ["0x7462BBDCEB2B8C3B"] = true, -- vise-validate: model-hash
    ["0x7836282484C64B0B"] = true, ["0x7C1609848CA49D85"] = true, ["0x83B003FFE45AE0EC"] = true, ["0x8D09B19AC63A62BE"] = true, -- vise-validate: model-hash
    ["0x8EB4DCF5D5E5A2D4"] = true, ["0x903978ED51A7B94A"] = true, ["0x9B6F23983ACBEF8A"] = true, ["0xA1695AA4EC0B92FC"] = true, -- vise-validate: model-hash
    ["0xA20BFADA649F3D76"] = true, ["0xA5624D7F943BF2D0"] = true, ["0xBB49149E2D33CDE9"] = true, ["0xC85909FC49B1A5E2"] = true, -- vise-validate: model-hash
    ["0xCE2C08B13D84309F"] = true, ["0xD0416E71775A976D"] = true, ["0xDFD6736EAE43BE37"] = true, ["0xF2CCD7F5BB46D40E"] = true, -- vise-validate: model-hash
}

local MALE_CASUAL_MODELS: { [string]: boolean } = {
    ["0x0323EA959DAF6D5C"] = true, ["0x09F52475B7518AE5"] = true, ["0x11CE72690BB236BC"] = true, ["0x13BB5F7616899F6D"] = true, -- vise-validate: model-hash
    ["0x2A183FEB65E84A8C"] = true, ["0x4554DD7544D4916D"] = true, ["0x51CFBDC89C6EE592"] = true, ["0x522BD429401B50A5"] = true, -- vise-validate: model-hash
    ["0x57703B892E19BFB7"] = true, ["0x5811C7659F82FBAB"] = true, ["0x5CAAD4E2E9561012"] = true, ["0x6955E94595097D7C"] = true, -- vise-validate: model-hash
    ["0x6F4A92E77592F563"] = true, ["0x7A6604249727B63F"] = true, ["0x84A9F662ACAE3344"] = true, ["0x86F6FD1D6950BF3D"] = true, -- vise-validate: model-hash
    ["0x91D8F38C82134E06"] = true, ["0x91E16AFB10DB2C21"] = true, ["0x964E50D3F75B1144"] = true, ["0x96826311FB061B98"] = true, -- vise-validate: model-hash
    ["0xAB8DF6C27B09EB9B"] = true, ["0xAC3482C95BD9C551"] = true, ["0xB50ECC15B661FDE5"] = true, ["0xB7994351C2B24C88"] = true, -- vise-validate: model-hash
    ["0xC7B77BD15CC17384"] = true, ["0xCB497456903293DE"] = true, ["0xCDE2077F65E4A194"] = true, ["0xD7BAD4E7696DAD03"] = true, -- vise-validate: model-hash
    ["0xD8AB84D6E479A62A"] = true, ["0xE020EF3A1A48776F"] = true, -- vise-validate: model-hash
}

local MALE_SWIM_MODELS: { [string]: boolean } = {
    ["0x00541A3823676E19"] = true, ["0x184CA4D03E5B4CEC"] = true, ["0x18D9C65D3A007740"] = true, ["0x6711F5ABD530E273"] = true, -- vise-validate: model-hash
    ["0x713815A915DB4A0A"] = true, ["0x8C57769D1D726E6B"] = true, ["0x993BEC8441505093"] = true, ["0xA4A95D087FC214C7"] = true, -- vise-validate: model-hash
    ["0xC0052BC7EC88C1B7"] = true, -- vise-validate: model-hash
}

local MALE_NAKED_MODELS: { [string]: boolean } = {
    ["0x2A48446C69F9D5FA"] = true, ["0x319748DE90CE237C"] = true, ["0x67BDB9CC6A2F38BD"] = true, ["0x97EB860B08D7BFB4"] = true, -- vise-validate: model-hash
}

local UNIFORM_ITEMS: { [number]: boolean } = {
    [0x0284D4C7] = true, [0x03B49E0F] = true, [0x07ADE72B] = true, [0x115B0A2F] = true, [0x12289416] = true, [0x12C94970] = true,
    [0x24F9B9B8] = true, [0x24FA27F3] = true, [0x28179FEC] = true, [0x2EB4CF52] = true, [0x38A6B07A] = true, [0x3C8B6AFF] = true,
    [0x4336720C] = true, [0x5071BD4A] = true, [0x55006528] = true, [0x5599FB5B] = true, [0x6B6E1203] = true, [0x72E81543] = true,
    [0x89174C8C] = true, [0x9319F3EA] = true, [0x99700AAD] = true, [0x9E2FF786] = true, [0xA10F972C] = true, [0xAD72FB7E] = true,
    [0xC0EF1B4E] = true, [0xC8D69F59] = true, [0xC8F303D0] = true, [0xC906E1C8] = true, [0xCBA8F54A] = true, [0xD8F19181] = true,
    [0xE3231E16] = true, [0xEDD2AB63] = true, [0xF01CCFFF] = true, [0xF4F941C2] = true, [0xF6343F87] = true, [0xF951BDD0] = true,
}

local FEMALE_REVEALING_ITEMS: { [number]: boolean } = {
    [0x002530C0] = true, [0x004A0F51] = true, [0x00897030] = true, [0x008EF27D] = true, [0x00AA9854] = true, [0x00E06EBF] = true,
    [0x01338471] = true, [0x018D43C4] = true, [0x01A61686] = true, [0x01E2019E] = true, [0x0220B21F] = true, [0x023EE41D] = true,
    [0x032EE7FD] = true, [0x034B989D] = true, [0x0366D6EA] = true, [0x037C9843] = true, [0x03A335C5] = true, [0x03CA8EE1] = true,
    [0x03CE9CDB] = true, [0x045CC76A] = true, [0x047798FC] = true, [0x04F7DB81] = true, [0x056AADFA] = true, [0x05839B0C] = true,
    [0x0616882B] = true, [0x06F3A325] = true, [0x06FB5025] = true, [0x070CE5D7] = true, [0x07110953] = true, [0x07393E68] = true,
    [0x07C25F9D] = true, [0x08A59DBB] = true, [0x08D808C1] = true, [0x09633417] = true, [0x0A9B9EC9] = true, [0x0AA403FF] = true,
    [0x0AB324FE] = true, [0x0B505823] = true, [0x0B59A7FD] = true, [0x0C6E1C09] = true, [0x0C774CDF] = true, [0x0CB4DC5B] = true,
    [0x0CED55CD] = true, [0x0DB1F724] = true, [0x0E8EABDA] = true, [0x0E99BF60] = true, [0x0E9AD496] = true, [0x0EA9A3A3] = true,
    [0x0EE34FAA] = true, [0x0F7232CA] = true, [0x0F85C468] = true, [0x0FC8E536] = true, [0x0FDBD03B] = true, [0x106E5174] = true,
    [0x10748088] = true, [0x1077E199] = true, [0x10A46AD8] = true, [0x12218DA4] = true, [0x129D5F2B] = true, [0x12C00045] = true,
    [0x131FB3CC] = true, [0x134B3B98] = true, [0x13788DE5] = true, [0x13DACC4D] = true, [0x14B2719F] = true, [0x14F32207] = true,
    [0x14FA3A01] = true, [0x1502A7A3] = true, [0x154503DC] = true, [0x1546D86B] = true, [0x1627434D] = true, [0x164B3906] = true,
    [0x169288E9] = true, [0x16A82461] = true, [0x16CBA42D] = true, [0x16F57F7C] = true, [0x17451FE9] = true, [0x178E531F] = true,
    [0x182546FC] = true, [0x18CD978D] = true, [0x193C2E76] = true, [0x1942ADB2] = true, [0x19C0BDA9] = true, [0x1A2FC3F7] = true,
    [0x1AFA3F86] = true, [0x1B72FD10] = true, [0x1B79E8D7] = true, [0x1BC2BAB2] = true, [0x1D80AA1E] = true, [0x1D9E4458] = true,
    [0x1DB460C5] = true, [0x1E115160] = true, [0x1E35C368] = true, [0x1E886604] = true, [0x1E997123] = true, [0x1F63E35F] = true,
    [0x1F6A8211] = true, [0x1FEAE202] = true, [0x2021CE50] = true, [0x209E9595] = true, [0x20AC92EA] = true, [0x20B4BEEF] = true,
    [0x21476931] = true, [0x219574E1] = true, [0x223335D7] = true, [0x228AD49D] = true, [0x2324EEF2] = true, [0x23E8368B] = true,
    [0x23FD2EEE] = true, [0x243A54E4] = true, [0x24405212] = true, [0x244DFC90] = true, [0x2474F25A] = true, [0x24CC56B0] = true,
    [0x24D9BB12] = true, [0x25303274] = true, [0x2532F80B] = true, [0x253E5C8A] = true, [0x2585B8F8] = true, [0x25B04D6A] = true,
    [0x2624A70E] = true, [0x26ACDD66] = true, [0x270B4A67] = true, [0x274984CB] = true, [0x27B83944] = true, [0x2819E732] = true,
    [0x282511CC] = true, [0x2877DBA9] = true, [0x288D9FCD] = true, [0x28CD25E2] = true, [0x28D00594] = true, [0x28F3CFC1] = true,
    [0x299AC494] = true, [0x29AF0541] = true, [0x29C7452C] = true, [0x2B21528B] = true, [0x2B67C7B2] = true, [0x2B7F90FF] = true,
    [0x2BA464B3] = true, [0x2BEEB3A1] = true, [0x2C1BC754] = true, [0x2C653A69] = true, [0x2C868A97] = true, [0x2CB6E427] = true,
    [0x2CFDE87E] = true, [0x2D1F8AD6] = true, [0x2D840B8B] = true, [0x2DB3D228] = true, [0x2E253F6E] = true, [0x2E686ADD] = true,
    [0x2F146A8D] = true, [0x2F70EE79] = true, [0x2F860859] = true, [0x2F87AADA] = true, [0x301503E0] = true, [0x31656AEC] = true,
    [0x317F783C] = true, [0x31B9A439] = true, [0x31D5A7E2] = true, [0x32733677] = true, [0x337896DB] = true, [0x337930BD] = true,
    [0x3385E915] = true, [0x33C695C7] = true, [0x33E37B00] = true, [0x341810E0] = true, [0x3421F55B] = true, [0x345A5FC5] = true,
    [0x35072046] = true, [0x356DD6EC] = true, [0x35F9E7F1] = true, [0x369E5710] = true, [0x36E85F41] = true, [0x36F8C249] = true,
    [0x37326C3E] = true, [0x3765D6DF] = true, [0x37A08442] = true, [0x38743191] = true, [0x389B0473] = true, [0x38A6622F] = true,
    [0x38AB0F03] = true, [0x38BFC3AD] = true, [0x3906F85D] = true, [0x391EA471] = true, [0x39293480] = true, [0x3938AC71] = true,
    [0x395AEDE6] = true, [0x397A0304] = true, [0x39D4343A] = true, [0x3AA10747] = true, [0x3AFB1023] = true, [0x3B0D2A0E] = true,
    [0x3BD20135] = true, [0x3BD7493F] = true, [0x3CC685F5] = true, [0x3D3B8117] = true, [0x3D676B95] = true, [0x3E552E34] = true,
    [0x3E570229] = true, [0x3EF32E7D] = true, [0x3F5507C1] = true, [0x3F79AF76] = true, [0x3F9BF11C] = true, [0x3FD9A92B] = true,
    [0x408AEAB1] = true, [0x40C61113] = true, [0x40F542B0] = true, [0x41197E7B] = true, [0x412D163B] = true, [0x41C88AC5] = true,
    [0x41D225C8] = true, [0x42606FB8] = true, [0x42D89921] = true, [0x4365F09F] = true, [0x4451FFB4] = true, [0x44ADFACC] = true,
    [0x4544717C] = true, [0x45A54E86] = true, [0x45A8929C] = true, [0x45BC1505] = true, [0x45C3BB71] = true, [0x4651B553] = true,
    [0x46F7ED82] = true, [0x478F0B66] = true, [0x47934926] = true, [0x47E63940] = true, [0x4837AD5B] = true, [0x490CC29C] = true,
    [0x49B004D4] = true, [0x49B92D9F] = true, [0x4A1303A3] = true, [0x4A44D532] = true, [0x4B1C4827] = true, [0x4C56ADAE] = true,
    [0x4D2F8765] = true, [0x4D4A4408] = true, [0x4D6818A9] = true, [0x4D8E2AB3] = true, [0x4DCEEFF5] = true, [0x4E0BA5A8] = true,
    [0x4E0BCDA1] = true, [0x4E62E0FC] = true, [0x4FD5CABD] = true, [0x50724F1E] = true, [0x508537BB] = true, [0x50F41842] = true,
    [0x51009D31] = true, [0x510245BA] = true, [0x51D612F9] = true, [0x528F3235] = true, [0x52B09050] = true, [0x52D86D76] = true,
    [0x54763C5C] = true, [0x54B89827] = true, [0x54BA8907] = true, [0x54F84586] = true, [0x55001546] = true, [0x555F5EB2] = true,
    [0x556E986E] = true, [0x559A9C1B] = true, [0x565566AA] = true, [0x567FA852] = true, [0x56813C89] = true, [0x5695B6B8] = true,
    [0x56D431CB] = true, [0x5768E641] = true, [0x578B3661] = true, [0x5918C76E] = true, [0x5941A17C] = true, [0x59BBDA19] = true,
    [0x59DD65A9] = true, [0x5A0A2204] = true, [0x5A23474D] = true, [0x5A98B754] = true, [0x5ACB99C0] = true, [0x5B59348B] = true,
    [0x5BF924F8] = true, [0x5C1FA708] = true, [0x5C80E275] = true, [0x5C92CD06] = true, [0x5CD4209B] = true, [0x5D27D506] = true,
    [0x5D61BA5B] = true, [0x5D6A4F8C] = true, [0x5D97F515] = true, [0x5DDA37FC] = true, [0x5DF2CDCA] = true, [0x5EA4EB83] = true,
    [0x5F4739BE] = true, [0x5F75D918] = true, [0x5FBE6413] = true, [0x601680F2] = true, [0x605325CC] = true, [0x60BDCF9F] = true,
    [0x617AD17B] = true, [0x61DC3FEA] = true, [0x61F0E797] = true, [0x62D2E13B] = true, [0x6332BCBF] = true, [0x633C252A] = true,
    [0x6393B674] = true, [0x6487D1ED] = true, [0x651F5F3F] = true, [0x65540EDE] = true, [0x65B0DAE8] = true, [0x65C86091] = true,
    [0x65EFD847] = true, [0x66155AAC] = true, [0x6627373D] = true, [0x676C52CC] = true, [0x677AD544] = true, [0x67F501CC] = true,
    [0x68149364] = true, [0x6845B408] = true, [0x68B65F37] = true, [0x69318308] = true, [0x6970846A] = true, [0x6AB9230D] = true,
    [0x6ACD0B77] = true, [0x6B04349F] = true, [0x6B697189] = true, [0x6B7CC48A] = true, [0x6C1C0671] = true, [0x6C933D4F] = true,
    [0x6CCD6771] = true, [0x6D29B088] = true, [0x6D81D15D] = true, [0x6DE93523] = true, [0x6DF76A12] = true, [0x6E0DC30E] = true,
    [0x6EC569AA] = true, [0x6F5D2EE9] = true, [0x6F6EF2BE] = true, [0x7008E58C] = true, [0x7010264D] = true, [0x705F51A4] = true,
    [0x71004FF0] = true, [0x7157C161] = true, [0x715F6FD5] = true, [0x7172E934] = true, [0x722872D6] = true, [0x724F65C9] = true,
    [0x72E4D70B] = true, [0x741290D4] = true, [0x7473A9BF] = true, [0x75FF14EA] = true, [0x76D331DC] = true, [0x779C9088] = true,
    [0x77C74A6A] = true, [0x77D5865B] = true, [0x77EEEC25] = true, [0x780483ED] = true, [0x78331986] = true, [0x784DFA2C] = true,
    [0x787BDC3D] = true, [0x78AB5E5C] = true, [0x78E025F4] = true, [0x7A49A2CC] = true, [0x7A7F5A24] = true, [0x7A820385] = true,
    [0x7AEF0568] = true, [0x7AF22C1B] = true, [0x7B0E2420] = true, [0x7B4B6DAA] = true, [0x7BA5A300] = true, [0x7C21D194] = true,
    [0x7C834A49] = true, [0x7D68054E] = true, [0x7DC78DAF] = true, [0x7E11CC52] = true, [0x7E24BD0E] = true, [0x7E4C4DE7] = true,
    [0x7E53A5F7] = true, [0x7E6C8EE9] = true, [0x7E95EB1B] = true, [0x7ED8F429] = true, [0x7F4BEDE4] = true, [0x7FB375C0] = true,
    [0x810CDDFD] = true, [0x81227386] = true, [0x8126E940] = true, [0x81340D20] = true, [0x81C39E19] = true, [0x81C83BB7] = true,
    [0x823D0615] = true, [0x82E6EF31] = true, [0x83113A15] = true, [0x833DF1C1] = true, [0x834AC17E] = true, [0x84054C40] = true,
    [0x840F48AC] = true, [0x84807AF7] = true, [0x85C10CD2] = true, [0x86881A9B] = true, [0x86AFEC11] = true, [0x86BCBFB8] = true,
    [0x875340E5] = true, [0x876C20C0] = true, [0x8770378F] = true, [0x8815F454] = true, [0x88458D02] = true, [0x88A1D47E] = true,
    [0x88C40EB9] = true, [0x88D65FCA] = true, [0x89000150] = true, [0x8A534493] = true, [0x8A84EFE5] = true, [0x8AE7A9B3] = true,
    [0x8B02CC3C] = true, [0x8B2803E4] = true, [0x8B3649F4] = true, [0x8B812922] = true, [0x8B9E2B51] = true, [0x8BAF5157] = true,
    [0x8BCE0286] = true, [0x8C014152] = true, [0x8C32E9B4] = true, [0x8D1AF985] = true, [0x8D655B8F] = true, [0x8DA025FC] = true,
    [0x8DA49816] = true, [0x8E55AAE7] = true, [0x8E90803F] = true, [0x8EAD5759] = true, [0x8F342CE9] = true, [0x8F55A963] = true,
    [0x916E7DE6] = true, [0x91E7AA21] = true, [0x92459685] = true, [0x9319EA69] = true, [0x938CDB4D] = true, [0x93F75790] = true,
    [0x94271553] = true, [0x94A5A47A] = true, [0x94DC8FC6] = true, [0x94E68180] = true, [0x95CCC8A7] = true, [0x968B298D] = true,
    [0x96CE0863] = true, [0x97345A1D] = true, [0x97885FB5] = true, [0x97E3270F] = true, [0x97EEE21C] = true, [0x9802C36C] = true,
    [0x9875BE76] = true, [0x989459D7] = true, [0x994568C1] = true, [0x99A87415] = true, [0x9A006DF9] = true, [0x9A5477E3] = true,
    [0x9BD64537] = true, [0x9BDB4234] = true, [0x9C0DA76B] = true, [0x9C7AFC34] = true, [0x9D0869FD] = true, [0x9D52BF35] = true,
    [0x9ED1CC66] = true, [0x9F022EE9] = true, [0x9F20292A] = true, [0x9F9DF32E] = true, [0x9FD152A4] = true, [0xA08C4EE2] = true,
    [0xA0B4C476] = true, [0xA0BB721B] = true, [0xA0FF33F8] = true, [0xA15C2189] = true, [0xA18A0EA5] = true, [0xA19E6C8C] = true,
    [0xA1BEB279] = true, [0xA1E59519] = true, [0xA23140D9] = true, [0xA30A4B8E] = true, [0xA33189A1] = true, [0xA3A7589A] = true,
    [0xA3D061D4] = true, [0xA3EA7CAB] = true, [0xA3FA5C09] = true, [0xA425130A] = true, [0xA4A24F96] = true, [0xA4E57279] = true,
    [0xA548C7C2] = true, [0xA58C1D15] = true, [0xA5C67FC0] = true, [0xA60BCE23] = true, [0xA6DAF966] = true, [0xA6E53ACF] = true,
    [0xA6EDF990] = true, [0xA7013327] = true, [0xA757C504] = true, [0xA76CB8AB] = true, [0xA8A35568] = true, [0xA8BEC6FE] = true,
    [0xA9115BB2] = true, [0xA9A944AF] = true, [0xA9ABEA0B] = true, [0xA9C764DA] = true, [0xAA4567F1] = true, [0xAA46DBD7] = true,
    [0xAB51FB35] = true, [0xAB8E0C0D] = true, [0xABEFD234] = true, [0xAC75D41A] = true, [0xACEE29F6] = true, [0xAD3C0CAA] = true,
    [0xAD480381] = true, [0xAE6120F7] = true, [0xAE9353E9] = true, [0xAF0D4246] = true, [0xAF27CFAB] = true, [0xAFD3D04B] = true,
    [0xB0E525BA] = true, [0xB13B33C4] = true, [0xB19AC85A] = true, [0xB1BF5AC7] = true, [0xB1D0F5B1] = true, [0xB31B16DE] = true,
    [0xB336B86A] = true, [0xB348C562] = true, [0xB382B1C5] = true, [0xB3BA75F5] = true, [0xB41CFB79] = true, [0xB49856C4] = true,
    [0xB4CED8ED] = true, [0xB5623F1A] = true, [0xB57B5A6C] = true, [0xB5EFD5B1] = true, [0xB613D9AA] = true, [0xB614F943] = true,
    [0xB6420735] = true, [0xB67DEA2C] = true, [0xB6BA92D3] = true, [0xB718D91B] = true, [0xB762E022] = true, [0xB84E6D13] = true,
    [0xB86A021F] = true, [0xB9D0A892] = true, [0xBAD170D1] = true, [0xBB461FFE] = true, [0xBB7CAE5B] = true, [0xBB8BC8AE] = true,
    [0xBCC0ABB3] = true, [0xBD1CCA53] = true, [0xBF0EE24D] = true, [0xBFE2EFF2] = true, [0xC0AF643D] = true, [0xC0E61050] = true,
    [0xC1778C7E] = true, [0xC1AD6678] = true, [0xC1D7E7DB] = true, [0xC2515ADA] = true, [0xC267F1D4] = true, [0xC28BA9A8] = true,
    [0xC2BE864D] = true, [0xC2CD0EB3] = true, [0xC30FDF1B] = true, [0xC32C10D5] = true, [0xC3377285] = true, [0xC3EB6CFB] = true,
    [0xC45267D7] = true, [0xC4D5737C] = true, [0xC5240D76] = true, [0xC64DC3FD] = true, [0xC6679786] = true, [0xC67386F1] = true,
    [0xC68C5E66] = true, [0xC6C8095C] = true, [0xC7008A77] = true, [0xC7917E72] = true, [0xC7C4EB4B] = true, [0xC7E5FF5C] = true,
    [0xC7FFB6A3] = true, [0xC80DEEAC] = true, [0xC83CACB1] = true, [0xC87C3A47] = true, [0xC87F9BAA] = true, [0xC8E155F7] = true,
    [0xC8FFBB71] = true, [0xC91A42B5] = true, [0xC9667DB6] = true, [0xCA16C860] = true, [0xCA522232] = true, [0xCA8A2779] = true,
    [0xCB769D3E] = true, [0xCBA51525] = true, [0xCCE4D608] = true, [0xCD0D822C] = true, [0xCD418E98] = true, [0xCD456C21] = true,
    [0xCDDFC841] = true, [0xCE38AC7F] = true, [0xCE4E989C] = true, [0xCE4F518F] = true, [0xCE588E11] = true, [0xCEA5AD51] = true,
    [0xCEB57D03] = true, [0xCEC146D1] = true, [0xCF232F91] = true, [0xCF982000] = true, [0xD00CFECA] = true, [0xD0C60D9E] = true,
    [0xD104F223] = true, [0xD17E4EB4] = true, [0xD1B059AA] = true, [0xD1F29AF7] = true, [0xD220D673] = true, [0xD2240E19] = true,
    [0xD22E35AB] = true, [0xD24B93E6] = true, [0xD312202E] = true, [0xD3233CF5] = true, [0xD39A8EDC] = true, [0xD3A6F89B] = true,
    [0xD3B3B812] = true, [0xD3B71C60] = true, [0xD4A9FB64] = true, [0xD4FFD87F] = true, [0xD542B0D6] = true, [0xD5FFF6BF] = true,
    [0xD64ED341] = true, [0xD65E5A15] = true, [0xD6A68C25] = true, [0xD6C229FA] = true, [0xD7099130] = true, [0xD7AF164B] = true,
    [0xD7E4213A] = true, [0xD7F92168] = true, [0xD8001D93] = true, [0xD84EC107] = true, [0xD888D9BB] = true, [0xD8A1AD0F] = true,
    [0xD8D033AB] = true, [0xD9540E9C] = true, [0xDA69BF8A] = true, [0xDA92F3D7] = true, [0xDAE4E64A] = true, [0xDAE69AF9] = true,
    [0xDAF6AC13] = true, [0xDB01E489] = true, [0xDB670846] = true, [0xDD11CE7B] = true, [0xDD6D4EF2] = true, [0xDF190FC4] = true,
    [0xDF4070B2] = true, [0xDF709AA2] = true, [0xDF872C16] = true, [0xDFC6B69F] = true, [0xDFFBBCC7] = true, [0xE0101FC0] = true,
    [0xE0723CE3] = true, [0xE07ED10B] = true, [0xE0E0AB92] = true, [0xE16256AF] = true, [0xE23A40BE] = true, [0xE24DD101] = true,
    [0xE2B532FD] = true, [0xE31707B1] = true, [0xE3369686] = true, [0xE3C03E42] = true, [0xE461DF72] = true, [0xE4F45301] = true,
    [0xE4F5D779] = true, [0xE54F9BEC] = true, [0xE5732C86] = true, [0xE6BB01A8] = true, [0xE6E85421] = true, [0xE7055EB5] = true,
    [0xE7097C92] = true, [0xE784A35E] = true, [0xE7D8DA2E] = true, [0xE81D4700] = true, [0xE832A1B2] = true, [0xE83BF508] = true,
    [0xE8C0F3AF] = true, [0xE92280CA] = true, [0xE92BE115] = true, [0xE93F48A4] = true, [0xE9FC5726] = true, [0xEA646920] = true,
    [0xEA653BB7] = true, [0xEA92ED21] = true, [0xEAA61613] = true, [0xEAE15349] = true, [0xEB09BC87] = true, [0xEB28698F] = true,
    [0xEBBAC146] = true, [0xEBD2B7D5] = true, [0xEC27A5EC] = true, [0xEC4C9280] = true, [0xED169062] = true, [0xED56BA4D] = true,
    [0xED6B51E8] = true, [0xEDA64CBE] = true, [0xEDBB4CEC] = true, [0xEE2CA284] = true, [0xEE8FED89] = true, [0xEECF8B97] = true,
    [0xEF525F74] = true, [0xF03F7129] = true, [0xF0863A19] = true, [0xF08FDEFA] = true, [0xF0B04300] = true, [0xF0E27C75] = true,
    [0xF0EC9058] = true, [0xF1BB0CC4] = true, [0xF2A9DC15] = true, [0xF31F7A17] = true, [0xF3BB7B61] = true, [0xF3C2282E] = true,
    [0xF3F16310] = true, [0xF44EF832] = true, [0xF4591690] = true, [0xF45EE009] = true, [0xF4BC19FC] = true, [0xF577BB08] = true,
    [0xF5B2FCB4] = true, [0xF5D31A3F] = true, [0xF5F852DD] = true, [0xF655A72F] = true, [0xF65BF308] = true, [0xF6907344] = true,
    [0xF6953210] = true, [0xF766468A] = true, [0xF7911CC8] = true, [0xF85B6D00] = true, [0xF8A5EB55] = true, [0xF8E57C47] = true,
    [0xF91368EC] = true, [0xFA77580B] = true, [0xFAEB0090] = true, [0xFBC14C6E] = true, [0xFC34F939] = true, [0xFC7C62C9] = true,
    [0xFD0EF7A4] = true, [0xFD5C7893] = true, [0xFF1D7A39] = true, [0xFF8DA869] = true,
}

local MALE_REVEALING_TOP_ITEMS: { [number]: boolean } = {
    [0x0051BC8C] = true, [0x04C2BBB2] = true, [0x08F027B5] = true, [0x0B83A3F0] = true, [0x0CF9AA50] = true, [0x0DD22C86] = true,
    [0x0F858585] = true, [0x11A534AF] = true, [0x11C1B7C5] = true, [0x127DDE2E] = true, [0x14BDBA8D] = true, [0x18342160] = true,
    [0x19A26275] = true, [0x1A3967A7] = true, [0x1BA1C825] = true, [0x1EA5D320] = true, [0x22795B4B] = true, [0x23A3D7A4] = true,
    [0x23CC5454] = true, [0x25233BFE] = true, [0x2A7DE5DD] = true, [0x2C6CEEAE] = true, [0x2C7B6D38] = true, [0x2F3C502C] = true,
    [0x2F42EDAA] = true, [0x31747345] = true, [0x33201974] = true, [0x33BDFDD4] = true, [0x3637FDD4] = true, [0x36875E06] = true,
    [0x3844816A] = true, [0x40A13476] = true, [0x46279CAF] = true, [0x4636B7CD] = true, [0x4874A52A] = true, [0x4A46C7C1] = true,
    [0x4CE70E1D] = true, [0x500535E2] = true, [0x51B0D591] = true, [0x51BF2F7E] = true, [0x53D7380E] = true, [0x567C37D8] = true,
    [0x5707BEF0] = true, [0x580D634E] = true, [0x5B0CC429] = true, [0x5B0FAA6E] = true, [0x5F24D28A] = true, [0x5F6E710C] = true,
    [0x64DD5A9B] = true, [0x6A97658E] = true, [0x6BE78B02] = true, [0x6F314F59] = true, [0x73A4F82A] = true, [0x75579CDE] = true,
    [0x7562FF06] = true, [0x7858010F] = true, [0x7C5A29A7] = true, [0x7DFEECF4] = true, [0x814C137C] = true, [0x831A3863] = true,
    [0x840C8C50] = true, [0x85EF3E09] = true, [0x86911921] = true, [0x878EC148] = true, [0x88F2A244] = true, [0x8AEF46D1] = true,
    [0x8AFE06F6] = true, [0x8D67A5AE] = true, [0x8D88AF91] = true, [0x94DBB8DE] = true, [0x965CBAC8] = true, [0x96A5C18F] = true,
    [0x986062EB] = true, [0x9930A35B] = true, [0x9980BF00] = true, [0x9D286D83] = true, [0x9EEACE34] = true, [0xA11033D6] = true,
    [0xA247D872] = true, [0xA363D2C6] = true, [0xA4C9D7A2] = true, [0xA7BEDA5C] = true, [0xADAE6BBB] = true, [0xB0C355D8] = true,
    [0xB14D71C1] = true, [0xB1C27193] = true, [0xB2FBD7AD] = true, [0xB42C79C3] = true, [0xB54C7697] = true, [0xB5EEDCD7] = true,
    [0xB7511F98] = true, [0xB8B782D5] = true, [0xBC0F2A4C] = true, [0xBDFD1079] = true, [0xBE0AF067] = true, [0xBE110804] = true,
    [0xBED309A0] = true, [0xBF66B203] = true, [0xC0159BB9] = true, [0xC3B8786A] = true, [0xC47613AE] = true, [0xC4B6175E] = true,
    [0xCC803476] = true, [0xCE72AE4B] = true, [0xCED4ACD3] = true, [0xD064ACAB] = true, [0xD0AAAD4F] = true, [0xD1839400] = true,
    [0xD1F2B1D7] = true, [0xD26C5706] = true, [0xD5E007C4] = true, [0xD628B713] = true, [0xDD444BEE] = true, [0xDD566590] = true,
    [0xDEA658C2] = true, [0xDF8449CA] = true, [0xE03A316D] = true, [0xE055D3CE] = true, [0xE7F78324] = true, [0xECB96554] = true,
    [0xECE3EB2D] = true, [0xF03EF4FC] = true, [0xF0DBFD2D] = true, [0xF68D7B0C] = true, [0xF73804C9] = true, [0xF9320839] = true,
    [0xFA16812E] = true, [0xFA64E67E] = true, [0xFBE2F3DE] = true,
}

local MALE_REVEALING_BOT_ITEMS: { [number]: boolean } = {
    [0x02202800] = true, [0x03205CDB] = true, [0x03E5A476] = true, [0x0560FD49] = true, [0x08006A1C] = true, [0x09C6DB23] = true,
    [0x166DC986] = true, [0x29957416] = true, [0x2BE6AFC3] = true, [0x2D67E8C4] = true, [0x2E332403] = true, [0x2F92B95F] = true,
    [0x3922492A] = true, [0x4153DCAE] = true, [0x418EDD38] = true, [0x4539EA1F] = true, [0x4A19048D] = true, [0x4F177835] = true,
    [0x4FD679C7] = true, [0x591711D9] = true, [0x59CC8DD2] = true, [0x5FB88540] = true, [0x6068DD7B] = true, [0x61FE913D] = true,
    [0x64D617B9] = true, [0x6A0EF0C7] = true, [0x6EC63D37] = true, [0x6F407B22] = true, [0x71A6B15A] = true, [0x7407354E] = true,
    [0x7C194572] = true, [0x7D5954EB] = true, [0x8211522F] = true, [0x84CDE3A0] = true, [0x8B4E776F] = true, [0x8C73A9E8] = true,
    [0x91E0D92F] = true, [0x9240483E] = true, [0x96178BE5] = true, [0x98AAF8F1] = true, [0x9B3E83BC] = true, [0xA972E0DC] = true,
    [0xAA5321E5] = true, [0xAF0A01D1] = true, [0xBC66CFB1] = true, [0xC019B5A0] = true, [0xC46F2C9B] = true, [0xC5E30281] = true,
    [0xCA966C14] = true, [0xD5593EFA] = true, [0xD62D0676] = true, [0xD787D2C8] = true, [0xD8DEFEFC] = true, [0xD9DAE922] = true,
    [0xDEEE9478] = true, [0xEBA27835] = true, [0xECB63007] = true, [0xEDC5FF44] = true, [0xF46E8C9D] = true, [0xFA7795E7] = true,
}

local MODEST_TOP_ITEMS: { [number]: boolean } = {
    [0x0008A1AE] = true, [0x00233EB5] = true, [0x006FCBCA] = true, [0x00CF3D69] = true, [0x00EB36E5] = true, [0x01054C8C] = true,
    [0x011D5983] = true, [0x011EBBEF] = true, [0x01400238] = true, [0x0156E932] = true, [0x016E4F77] = true, [0x0186221C] = true,
    [0x024FA33C] = true, [0x02A08F78] = true, [0x02C11CE8] = true, [0x0300020B] = true, [0x033B8480] = true, [0x03DAD378] = true,
    [0x03FBD3C6] = true, [0x04D80607] = true, [0x05040263] = true, [0x050829B5] = true, [0x055136C3] = true, [0x0574CEEE] = true,
    [0x0575767D] = true, [0x058AA8F3] = true, [0x058C8F69] = true, [0x05AAF38D] = true, [0x05BBF12E] = true, [0x05CE7A16] = true,
    [0x06C0C6D0] = true, [0x0803ACAE] = true, [0x0809993A] = true, [0x080C7449] = true, [0x0868019C] = true, [0x08D0E1F6] = true,
    [0x09965812] = true, [0x09B1F481] = true, [0x09D97B90] = true, [0x09E45B8F] = true, [0x0A007D16] = true, [0x0A4C9F6D] = true,
    [0x0A6BF24B] = true, [0x0A6CB888] = true, [0x0A6DD678] = true, [0x0A75B296] = true, [0x0A7953EE] = true, [0x0A7A4C11] = true,
    [0x0A829F75] = true, [0x0A9EB194] = true, [0x0AF746CD] = true, [0x0BB17D98] = true, [0x0C2BC926] = true, [0x0C66D974] = true,
    [0x0C6BC76F] = true, [0x0CCDF717] = true, [0x0CDBDA20] = true, [0x0CF83156] = true, [0x0DB60FAF] = true, [0x0DED0891] = true,
    [0x0DFE4090] = true, [0x0E0B3BD3] = true, [0x0E228790] = true, [0x0E328364] = true, [0x0F0D6B03] = true, [0x0F1BAA96] = true,
    [0x0F4A2747] = true, [0x0F4CC9F4] = true, [0x0F9D621F] = true, [0x10A729E2] = true, [0x111B203F] = true, [0x111BB2A0] = true,
    [0x111D6D1D] = true, [0x1157A267] = true, [0x11802D37] = true, [0x11873F77] = true, [0x11BD0BAD] = true, [0x11D90AA1] = true,
    [0x124BBC01] = true, [0x12C90D32] = true, [0x12CBEF05] = true, [0x132AA2AC] = true, [0x1469CB27] = true, [0x146DA4E6] = true,
    [0x1476347C] = true, [0x14D3075A] = true, [0x14F5B874] = true, [0x14F7633D] = true, [0x15BD7749] = true, [0x15DAD4DC] = true,
    [0x15E3FBDA] = true, [0x166CC942] = true, [0x1685F110] = true, [0x17334D03] = true, [0x17679A5D] = true, [0x17DBE602] = true,
    [0x18151EA3] = true, [0x1818B66F] = true, [0x195E9EEA] = true, [0x19D81D6C] = true, [0x1A0E602D] = true, [0x1A1EDD1C] = true,
    [0x1A403DA7] = true, [0x1A4CBFF0] = true, [0x1AA9A667] = true, [0x1AABC3E0] = true, [0x1AB4520F] = true, [0x1B36978A] = true,
    [0x1B8CFEE0] = true, [0x1BE2FD88] = true, [0x1BFC1CFF] = true, [0x1C23F412] = true, [0x1C2657F1] = true, [0x1CC379EF] = true,
    [0x1CFC20F7] = true, [0x1D4A0E4A] = true, [0x1DA98913] = true, [0x1DBA9C94] = true, [0x1E337955] = true, [0x1EA20D9C] = true,
    [0x1EA35B24] = true, [0x1F268495] = true, [0x1F6D5DEA] = true, [0x1FAAAC0C] = true, [0x1FC35272] = true, [0x1FC4E41D] = true,
    [0x201CA728] = true, [0x2037F9F4] = true, [0x20616232] = true, [0x20836C15] = true, [0x20A0DECA] = true, [0x20FDC5FF] = true,
    [0x212DA37A] = true, [0x2165E156] = true, [0x21D8CC45] = true, [0x21E7AD29] = true, [0x21F60984] = true, [0x21FC5E72] = true,
    [0x227AE72C] = true, [0x2338302C] = true, [0x233E9BB6] = true, [0x23509BD2] = true, [0x2399079E] = true, [0x23C0CDBF] = true,
    [0x23D49596] = true, [0x23F60CD1] = true, [0x245E3735] = true, [0x2468B0C7] = true, [0x2520B585] = true, [0x258B784E] = true,
    [0x259A2D05] = true, [0x25D5D997] = true, [0x25E56A67] = true, [0x264F9430] = true, [0x2662C789] = true, [0x26AB6FAA] = true,
    [0x2716B38D] = true, [0x2788DB88] = true, [0x27B29C32] = true, [0x27B2D984] = true, [0x27D19FC1] = true, [0x2815CFE3] = true,
    [0x285679DB] = true, [0x2861BC0E] = true, [0x2873F08C] = true, [0x2928C694] = true, [0x29CA12E2] = true, [0x2A8310C1] = true,
    [0x2A91A8D5] = true, [0x2B956389] = true, [0x2B98AAE7] = true, [0x2BCA6492] = true, [0x2BE2A939] = true, [0x2C4957B3] = true,
    [0x2C6A9BA7] = true, [0x2CF677CA] = true, [0x2D08F921] = true, [0x2D3ECB91] = true, [0x2D6CF66E] = true, [0x2D74AB41] = true,
    [0x2DAA75CE] = true, [0x2DF1FF92] = true, [0x2E6E0A66] = true, [0x2E954BA3] = true, [0x2ECBE6BE] = true, [0x2ED4A07B] = true,
    [0x2EE206EE] = true, [0x2EE664F4] = true, [0x2F393D64] = true, [0x2F617C6D] = true, [0x2F837714] = true, [0x2F892BB0] = true,
    [0x2FFDD329] = true, [0x3001EE8C] = true, [0x30512D97] = true, [0x307081A3] = true, [0x30AF5DB5] = true, [0x30DAED45] = true,
    [0x30FC4BB4] = true, [0x315C9C28] = true, [0x31757E39] = true, [0x31A8199E] = true, [0x31B04EAB] = true, [0x31C8DF10] = true,
    [0x31E6AF8F] = true, [0x31EAA8BA] = true, [0x31F47325] = true, [0x320F320B] = true, [0x321AA4AD] = true, [0x3245ED89] = true,
    [0x324745AD] = true, [0x324ECB8C] = true, [0x3317F41B] = true, [0x338F3C4F] = true, [0x33AE83CD] = true, [0x33B8AD09] = true,
    [0x33BA6DB2] = true, [0x33CC5326] = true, [0x34428AA7] = true, [0x349714E0] = true, [0x3542D200] = true, [0x3554529D] = true,
    [0x35AD9C54] = true, [0x35BF1458] = true, [0x35C41466] = true, [0x35C46B40] = true, [0x36F36229] = true, [0x36FB904A] = true,
    [0x371C0CC2] = true, [0x376B7F3F] = true, [0x37979FF0] = true, [0x37B17A36] = true, [0x37BB6F32] = true, [0x37F79225] = true,
    [0x38C17BF2] = true, [0x39AC33FE] = true, [0x39FEF31E] = true, [0x3A24D03B] = true, [0x3ACC2404] = true, [0x3AED8015] = true,
    [0x3B8E026D] = true, [0x3B93DDAF] = true, [0x3BE66317] = true, [0x3C0B95D5] = true, [0x3D3B3D5A] = true, [0x3E27A9D9] = true,
    [0x3E535ECB] = true, [0x3E985E4D] = true, [0x3E9A5265] = true, [0x3EC852C9] = true, [0x3ED7EC28] = true, [0x3FF8BCDF] = true,
    [0x4109C9D9] = true, [0x410C2B42] = true, [0x41258B75] = true, [0x412B3B5E] = true, [0x4200C295] = true, [0x4215264C] = true,
    [0x425DB06D] = true, [0x42A26C33] = true, [0x42A8120A] = true, [0x42FE94E8] = true, [0x432F8D36] = true, [0x436F51CC] = true,
    [0x43D0BDEF] = true, [0x43D9C341] = true, [0x43E838C9] = true, [0x43F5B0C5] = true, [0x4427EEBD] = true, [0x443751DB] = true,
    [0x446DA60C] = true, [0x4508D45D] = true, [0x457F5016] = true, [0x45B8D964] = true, [0x467C46A1] = true, [0x468E500C] = true,
    [0x46A7D952] = true, [0x46D51851] = true, [0x46F84A76] = true, [0x473DEC58] = true, [0x475AFCCE] = true, [0x47656280] = true,
    [0x47B41AF7] = true, [0x47F6F7E2] = true, [0x48575D4C] = true, [0x488790C6] = true, [0x48AE90F4] = true, [0x493A34C7] = true,
    [0x49457912] = true, [0x4960D909] = true, [0x49AD7EE8] = true, [0x49D5322E] = true, [0x4A4C9454] = true, [0x4A78036C] = true,
    [0x4A80B5DB] = true, [0x4B393B05] = true, [0x4B7E9F90] = true, [0x4BE7928E] = true, [0x4C22A5E7] = true, [0x4C3E5C80] = true,
    [0x4C5414FE] = true, [0x4CCBB1A8] = true, [0x4D3B8346] = true, [0x4D54EB06] = true, [0x4DFC5546] = true, [0x4E57BA3F] = true,
    [0x4E5807F7] = true, [0x4E68A001] = true, [0x4E880BB2] = true, [0x4F088647] = true, [0x4F319A6D] = true, [0x4F5E249B] = true,
    [0x4FC3E9D3] = true, [0x50266205] = true, [0x509DF674] = true, [0x50DBF6E8] = true, [0x51125BEA] = true, [0x521C70D6] = true,
    [0x522B554F] = true, [0x5254D233] = true, [0x5287E0D9] = true, [0x52C41B2B] = true, [0x531556EB] = true, [0x5344B15C] = true,
    [0x5353CFD1] = true, [0x539C9A66] = true, [0x53B59087] = true, [0x5446F75F] = true, [0x54B9F461] = true, [0x54DB90A5] = true,
    [0x54E3B8B2] = true, [0x54F5B27E] = true, [0x5555E524] = true, [0x555DEFA0] = true, [0x557FB7B9] = true, [0x5635B19E] = true,
    [0x565E666D] = true, [0x56606CEF] = true, [0x5669E5DB] = true, [0x566DB91D] = true, [0x572E507E] = true, [0x57A79A9A] = true,
    [0x57CDBA0E] = true, [0x580978F9] = true, [0x581509C4] = true, [0x5834F57D] = true, [0x5839F58B] = true, [0x5840BCFB] = true,
    [0x5842303F] = true, [0x5842515E] = true, [0x589E9CCE] = true, [0x5922EECB] = true, [0x59700496] = true, [0x5A0AD580] = true,
    [0x5A25A67E] = true, [0x5A38F743] = true, [0x5A5A98EC] = true, [0x5A5F98F2] = true, [0x5A86B163] = true, [0x5AE85358] = true,
    [0x5AF1F65F] = true, [0x5B76CE56] = true, [0x5B9B6240] = true, [0x5C0567D4] = true, [0x5C4EF1EB] = true, [0x5C60A408] = true,
    [0x5CB20601] = true, [0x5CC6A014] = true, [0x5CCAC468] = true, [0x5DC83A9B] = true, [0x5E0EFB27] = true, [0x5E35547B] = true,
    [0x5E662DA0] = true, [0x5F6B6A88] = true, [0x5F7F8536] = true, [0x5F8C4952] = true, [0x5FF8B2D8] = true, [0x6042DF35] = true,
    [0x607CF1F2] = true, [0x608A5F98] = true, [0x60DAA9EB] = true, [0x6135EB45] = true, [0x617B7080] = true, [0x61B23F6E] = true,
    [0x6237B79C] = true, [0x6239BF32] = true, [0x62AE0A73] = true, [0x62E73075] = true, [0x63A017A0] = true, [0x63D5D0D5] = true,
    [0x63D6128D] = true, [0x640DAD7A] = true, [0x641E50CF] = true, [0x6491111F] = true, [0x65578D9E] = true, [0x65AFD13E] = true,
    [0x65D86DD2] = true, [0x65DB34CE] = true, [0x65DFE328] = true, [0x661296B5] = true, [0x66593843] = true, [0x665C35D4] = true,
    [0x6684AF71] = true, [0x67131BE5] = true, [0x6728353E] = true, [0x672BA069] = true, [0x67EA713F] = true, [0x68012ED4] = true,
    [0x6829DD0D] = true, [0x684CDDEB] = true, [0x685B655E] = true, [0x6874DC78] = true, [0x6897B24D] = true, [0x692A9F4D] = true,
    [0x698FBD46] = true, [0x6A119907] = true, [0x6A6C0B25] = true, [0x6AC18EF1] = true, [0x6BA65356] = true, [0x6BCA4653] = true,
    [0x6BCB56A1] = true, [0x6C028F24] = true, [0x6C053C41] = true, [0x6C0E3C4F] = true, [0x6C548872] = true, [0x6C5AF73F] = true,
    [0x6C7B677E] = true, [0x6D2EF7E5] = true, [0x6D55C601] = true, [0x6DB097E6] = true, [0x6DBB65B0] = true, [0x6DD221DB] = true,
    [0x6E222490] = true, [0x6E728DA9] = true, [0x6E7F7BAE] = true, [0x70254E66] = true, [0x704182D5] = true, [0x70A2EC18] = true,
    [0x70B0E0A1] = true, [0x7137B2CF] = true, [0x7169E1FF] = true, [0x720809FA] = true, [0x72314C98] = true, [0x72879F57] = true,
    [0x72A6B902] = true, [0x72ACCBE0] = true, [0x72F93049] = true, [0x72FF89BD] = true, [0x736348F2] = true, [0x7372FDCE] = true,
    [0x73AA7BA5] = true, [0x742706D1] = true, [0x74522EEB] = true, [0x7486532F] = true, [0x755C3548] = true, [0x758B2DE7] = true,
    [0x758FB600] = true, [0x759F7468] = true, [0x75D39045] = true, [0x75D86806] = true, [0x76017954] = true, [0x76151F48] = true,
    [0x76A1F4B1] = true, [0x76B039FD] = true, [0x76D051D7] = true, [0x76D371B1] = true, [0x76D79B38] = true, [0x77825820] = true,
    [0x77ACF7EC] = true, [0x7829596A] = true, [0x782D8AD7] = true, [0x78EB0121] = true, [0x78F47EA2] = true, [0x79534065] = true,
    [0x79558761] = true, [0x797659DA] = true, [0x79FED639] = true, [0x7A7E3E68] = true, [0x7AA07ADB] = true, [0x7AC80209] = true,
    [0x7AED56F8] = true, [0x7B3A04FB] = true, [0x7B4B0B44] = true, [0x7B585C0F] = true, [0x7BD75639] = true, [0x7BDCC9CB] = true,
    [0x7BFEB245] = true, [0x7C4CC1B1] = true, [0x7C74AF36] = true, [0x7CDAE154] = true, [0x7D148782] = true, [0x7D39AB34] = true,
    [0x7D581CD1] = true, [0x7D7C408F] = true, [0x7DC09CEB] = true, [0x7DE7F7D9] = true, [0x7E208713] = true, [0x7E5EEAD9] = true,
    [0x7EAC439F] = true, [0x7ED04071] = true, [0x7F18C348] = true, [0x7F352454] = true, [0x7F6E9B4C] = true, [0x7FAA11A1] = true,
    [0x7FD2CA35] = true, [0x7FE44D8C] = true, [0x8043CA76] = true, [0x80D70ADB] = true, [0x8130866B] = true, [0x814ECF3A] = true,
    [0x815511F1] = true, [0x81A1656E] = true, [0x81F18CED] = true, [0x822F501F] = true, [0x822F6E81] = true, [0x82394761] = true,
    [0x825226F6] = true, [0x82EC9129] = true, [0x83380181] = true, [0x833EC767] = true, [0x83639DF0] = true, [0x83A994A4] = true,
    [0x83AF5914] = true, [0x83B2B803] = true, [0x84007036] = true, [0x84A12DB3] = true, [0x854A5AC4] = true, [0x85AFAB06] = true,
    [0x85CB7EC3] = true, [0x8608964A] = true, [0x86094201] = true, [0x861B3DD1] = true, [0x8662D892] = true, [0x86881786] = true,
    [0x868DDD7B] = true, [0x8761DA48] = true, [0x8788AFD2] = true, [0x87A8790B] = true, [0x882C7294] = true, [0x88BE361A] = true,
    [0x88DE2C38] = true, [0x89073F97] = true, [0x8941F6BA] = true, [0x899D52A8] = true, [0x8A3CFD91] = true, [0x8A74326F] = true,
    [0x8A8DE1B8] = true, [0x8AE42321] = true, [0x8B2CB87A] = true, [0x8B6E84F8] = true, [0x8B8334AB] = true, [0x8B833870] = true,
    [0x8B871C40] = true, [0x8BB119A8] = true, [0x8BF724A7] = true, [0x8C27D156] = true, [0x8CE4E010] = true, [0x8CFEDA23] = true,
    [0x8D0C7B36] = true, [0x8D98AFDF] = true, [0x8DA048B5] = true, [0x8E427039] = true, [0x8E63DEE7] = true, [0x8EA304E0] = true,
    [0x8EA89215] = true, [0x8EC10750] = true, [0x8F0D2890] = true, [0x8F35E402] = true, [0x8F74E088] = true, [0x8F771E19] = true,
    [0x8FC0EC78] = true, [0x8FD72E35] = true, [0x900C1F57] = true, [0x90990929] = true, [0x9105E4DC] = true, [0x9146AB1F] = true,
    [0x916767E5] = true, [0x9177303F] = true, [0x921A1D5D] = true, [0x9220D0A2] = true, [0x9282466E] = true, [0x92CE3FE4] = true,
    [0x93A2B68C] = true, [0x93BC8BAB] = true, [0x93F2210D] = true, [0x9406A31E] = true, [0x943732A7] = true, [0x9475D550] = true,
    [0x947F6BED] = true, [0x9519B992] = true, [0x95434B47] = true, [0x960AE562] = true, [0x9687D926] = true, [0x975B8FD2] = true,
    [0x975DF912] = true, [0x977B1694] = true, [0x97919758] = true, [0x97C1F723] = true, [0x97F597B8] = true, [0x98560E29] = true,
    [0x986198A2] = true, [0x98A3197B] = true, [0x99170D20] = true, [0x991D5DEB] = true, [0x992397A1] = true, [0x996C190F] = true,
    [0x99874F5F] = true, [0x999ECB4D] = true, [0x99A5B881] = true, [0x99B93ECB] = true, [0x9A1F432C] = true, [0x9AA9BC29] = true,
    [0x9ADB809B] = true, [0x9AEBA3F2] = true, [0x9AF1413B] = true, [0x9C3F71EC] = true, [0x9C48837D] = true, [0x9C6AA06F] = true,
    [0x9C906249] = true, [0x9CBD9BB6] = true, [0x9CD24E5A] = true, [0x9D56053B] = true, [0x9D75C1C1] = true, [0x9D875FA0] = true,
    [0x9DDD595F] = true, [0x9E1C09EA] = true, [0x9E368831] = true, [0x9E43009E] = true, [0x9E44BBC8] = true, [0x9E454943] = true,
    [0x9E508CF3] = true, [0x9E7E7A99] = true, [0x9EBEE37B] = true, [0x9F01C699] = true, [0x9F11FEA0] = true, [0x9F2B55C2] = true,
    [0x9F35101F] = true, [0x9F4B1FB3] = true, [0x9F697EF8] = true, [0x9F6FBF97] = true, [0xA06CDEB9] = true, [0xA08B8A82] = true,
    [0xA090EFBA] = true, [0xA0BB0395] = true, [0xA0C081AE] = true, [0xA0CD7BE2] = true, [0xA1102DB4] = true, [0xA13BE3E1] = true,
    [0xA14F843D] = true, [0xA15E8AE4] = true, [0xA17A453A] = true, [0xA1CAD9E1] = true, [0xA1D77013] = true, [0xA1DF87C5] = true,
    [0xA1EB6D94] = true, [0xA20A9626] = true, [0xA2866C52] = true, [0xA2E792B9] = true, [0xA366732D] = true, [0xA3E4AFC0] = true,
    [0xA3F3D2BD] = true, [0xA43BAEFC] = true, [0xA4A7C278] = true, [0xA4DD177D] = true, [0xA534B207] = true, [0xA5FFEE51] = true,
    [0xA60159EC] = true, [0xA714ABA6] = true, [0xA79763E4] = true, [0xA7D98DCB] = true, [0xA804D53B] = true, [0xA81036B8] = true,
    [0xA8B9A1D2] = true, [0xA8CD0D66] = true, [0xA8D13700] = true, [0xA92E5C95] = true, [0xA996BAFA] = true, [0xA99A72DB] = true,
    [0xA9EFB61A] = true, [0xAA2E5D6A] = true, [0xAA41DEF9] = true, [0xAAB7BDA4] = true, [0xAAD9108D] = true, [0xAB096E22] = true,
    [0xAB349E08] = true, [0xAB96D66C] = true, [0xABC18B9C] = true, [0xAC0C448A] = true, [0xAC3F730F] = true, [0xAC4AE783] = true,
    [0xAC5855F5] = true, [0xAC992416] = true, [0xACAED6BD] = true, [0xACB3A3F6] = true, [0xACBB6284] = true, [0xAD8BA80E] = true,
    [0xAD91FFC1] = true, [0xADBCEAC0] = true, [0xAE054D1C] = true, [0xAE266AD3] = true, [0xAE31274E] = true, [0xAE5BCAD2] = true,
    [0xAE615FE9] = true, [0xAE62F741] = true, [0xAE6E6572] = true, [0xAEA1FF64] = true, [0xAF37AC21] = true, [0xAF5C8269] = true,
    [0xAF6467F1] = true, [0xAFB23555] = true, [0xAFEC22C6] = true, [0xB005FDB0] = true, [0xB01B97A8] = true, [0xB02C20C2] = true,
    [0xB04C2D10] = true, [0xB06082E9] = true, [0xB0652C8E] = true, [0xB06E17EE] = true, [0xB0A1EDFC] = true, [0xB0BAB3F2] = true,
    [0xB0EE8E45] = true, [0xB16D4BF5] = true, [0xB190300A] = true, [0xB217020D] = true, [0xB221C9A1] = true, [0xB244E386] = true,
    [0xB2722511] = true, [0xB2DEB380] = true, [0xB309AA19] = true, [0xB3187C7C] = true, [0xB3D031DF] = true, [0xB3E1300D] = true,
    [0xB3EE0945] = true, [0xB40CD010] = true, [0xB4468639] = true, [0xB467F345] = true, [0xB4C876E1] = true, [0xB50E0DC4] = true,
    [0xB54B30F4] = true, [0xB5AB9437] = true, [0xB5AE7632] = true, [0xB6262A64] = true, [0xB66271FA] = true, [0xB6D766D7] = true,
    [0xB718D853] = true, [0xB74A17A3] = true, [0xB77C13BA] = true, [0xB7E3FBB9] = true, [0xB81A5005] = true, [0xB82D9C7D] = true,
    [0xB895D246] = true, [0xB8D6C42A] = true, [0xB8DFFBF8] = true, [0xB96F5915] = true, [0xB9DC5EFA] = true, [0xBA043BA7] = true,
    [0xBA1D2D8A] = true, [0xBAB6F894] = true, [0xBAD1B72D] = true, [0xBB515E6F] = true, [0xBB523B33] = true, [0xBBE0BCD3] = true,
    [0xBBEF3CC5] = true, [0xBBF8DF8F] = true, [0xBCD3AA44] = true, [0xBCF8E226] = true, [0xBD120A32] = true, [0xBD9D85B0] = true,
    [0xBE0ACC74] = true, [0xBE95D25E] = true, [0xBE9AEE47] = true, [0xBEA4C8D1] = true, [0xBEE5F599] = true, [0xBF7E9978] = true,
    [0xBFF49F8F] = true, [0xC04C0DEC] = true, [0xC06D0400] = true, [0xC09D3CCA] = true, [0xC0DEF5CB] = true, [0xC0E623F4] = true,
    [0xC0EAC5B3] = true, [0xC0ED168F] = true, [0xC106E63F] = true, [0xC19F9B4E] = true, [0xC2896A70] = true, [0xC2E3561C] = true,
    [0xC332A2BD] = true, [0xC35882A1] = true, [0xC370F539] = true, [0xC3A651DB] = true, [0xC3B33DB2] = true, [0xC3EF7320] = true,
    [0xC40C8399] = true, [0xC459682E] = true, [0xC46EAA46] = true, [0xC51AADE5] = true, [0xC5214BCC] = true, [0xC52F1A50] = true,
    [0xC5F64C56] = true, [0xC605D121] = true, [0xC73699C1] = true, [0xC7DD5CB8] = true, [0xC7F57A0C] = true, [0xC8615BA6] = true,
    [0xC9805FEA] = true, [0xC9B17B00] = true, [0xC9BF0B89] = true, [0xC9DB2102] = true, [0xC9DDCB2C] = true, [0xCA39A35C] = true,
    [0xCA93833D] = true, [0xCACA76AF] = true, [0xCAD9C458] = true, [0xCADB52C9] = true, [0xCB468507] = true, [0xCB5314AC] = true,
    [0xCB9DE185] = true, [0xCBC49EB2] = true, [0xCC156889] = true, [0xCC330494] = true, [0xCC3F2187] = true, [0xCC4C41A7] = true,
    [0xCC915034] = true, [0xCCF7DB8D] = true, [0xCD1606E4] = true, [0xCE54D6F0] = true, [0xCE737F21] = true, [0xCEDF9884] = true,
    [0xCF0AA21A] = true, [0xCF20CA53] = true, [0xCF26ABA1] = true, [0xCF2A4EF1] = true, [0xCF3984F8] = true, [0xCF822149] = true,
    [0xD0408702] = true, [0xD0A5C4F3] = true, [0xD180F357] = true, [0xD1D1E5C2] = true, [0xD1E9C114] = true, [0xD22F6A94] = true,
    [0xD231410A] = true, [0xD2970B64] = true, [0xD2B3E37F] = true, [0xD2BA9108] = true, [0xD2F83DFF] = true, [0xD31CC5DF] = true,
    [0xD39BB5C1] = true, [0xD4A25566] = true, [0xD4D7EA19] = true, [0xD5351B04] = true, [0xD5C22704] = true, [0xD5CE9FE1] = true,
    [0xD673EE71] = true, [0xD686FA0B] = true, [0xD6D7F89B] = true, [0xD6E9C994] = true, [0xD76CF918] = true, [0xD7BE3321] = true,
    [0xD7C83D79] = true, [0xD84EC107] = true, [0xD86F6DCE] = true, [0xD8D0AB2A] = true, [0xD8DD95A6] = true, [0xD8F9BC13] = true,
    [0xD94B7F92] = true, [0xD94CB09F] = true, [0xD9536343] = true, [0xD99F400F] = true, [0xDA233D76] = true, [0xDA23FF2B] = true,
    [0xDA5ADAB2] = true, [0xDAB21D5B] = true, [0xDAB7309A] = true, [0xDAD619DD] = true, [0xDAE4D010] = true, [0xDB0A3D3D] = true,
    [0xDB8D8308] = true, [0xDBCF0487] = true, [0xDC079929] = true, [0xDC3247AE] = true, [0xDC3AD621] = true, [0xDC60C336] = true,
    [0xDC6147AB] = true, [0xDCA0F654] = true, [0xDCF17B80] = true, [0xDD0039B9] = true, [0xDD10F442] = true, [0xDD1DE611] = true,
    [0xDD87277F] = true, [0xDDC86ADD] = true, [0xDE0CC522] = true, [0xDE0F229F] = true, [0xDE5AE5C4] = true, [0xDE6746EE] = true,
    [0xDEC97A83] = true, [0xDEFFFB2E] = true, [0xDF24C08E] = true, [0xDF5269A6] = true, [0xDF5CA0F3] = true, [0xDFC0035D] = true,
    [0xDFC59CFF] = true, [0xDFF45C40] = true, [0xDFFB9D73] = true, [0xE0282686] = true, [0xE035641A] = true, [0xE0A53C0F] = true,
    [0xE0E66172] = true, [0xE1390F0D] = true, [0xE1665156] = true, [0xE1D2868A] = true, [0xE1E565F2] = true, [0xE1EFADAC] = true,
    [0xE277629A] = true, [0xE2D6E4B6] = true, [0xE2F5EA88] = true, [0xE3625100] = true, [0xE3E1FF3C] = true, [0xE46FDD94] = true,
    [0xE487AF94] = true, [0xE4A0614F] = true, [0xE5569274] = true, [0xE556B28B] = true, [0xE56150DD] = true, [0xE57B4E08] = true,
    [0xE5D9CFBC] = true, [0xE5EBEF7F] = true, [0xE6205369] = true, [0xE630CA6B] = true, [0xE6AC4964] = true, [0xE6E13A7A] = true,
    [0xE6E379E8] = true, [0xE6EA0B02] = true, [0xE7671A9D] = true, [0xE7694A4A] = true, [0xE781F500] = true, [0xE7D313AB] = true,
    [0xE7D495E2] = true, [0xE7E65821] = true, [0xE8338D79] = true, [0xE83B098F] = true, [0xE84696DE] = true, [0xE9FBD290] = true,
    [0xEA0310B8] = true, [0xEA18A12E] = true, [0xEA6CA759] = true, [0xEA7FCAD7] = true, [0xEABA8BC0] = true, [0xEAC9A27C] = true,
    [0xEB882888] = true, [0xEB8B177F] = true, [0xEB9B07D6] = true, [0xEB9FDC74] = true, [0xEBA0436E] = true, [0xEBC361FB] = true,
    [0xEC263FE5] = true, [0xEC4D2487] = true, [0xECA38558] = true, [0xED802095] = true, [0xEDFE3970] = true, [0xEE016AEB] = true,
    [0xEE32F11A] = true, [0xEE4F4831] = true, [0xEE8FED89] = true, [0xEE9FE66F] = true, [0xEEB10641] = true, [0xEEB31F03] = true,
    [0xEED088B0] = true, [0xEEDF1EE6] = true, [0xEF39483F] = true, [0xF11C5D68] = true, [0xF1676513] = true, [0xF183CFBF] = true,
    [0xF19C7346] = true, [0xF1F4A7C6] = true, [0xF207AA60] = true, [0xF260240F] = true, [0xF327EF58] = true, [0xF32D1FA9] = true,
    [0xF34A664D] = true, [0xF3954DAF] = true, [0xF39ACEFC] = true, [0xF3C18693] = true, [0xF40FAB04] = true, [0xF49307C3] = true,
    [0xF4AFF404] = true, [0xF53A8C12] = true, [0xF58DD995] = true, [0xF5CA14C3] = true, [0xF5E1AE96] = true, [0xF5ED0224] = true,
    [0xF5F369F0] = true, [0xF61308CD] = true, [0xF622A7D4] = true, [0xF6418C28] = true, [0xF678B73A] = true, [0xF717560C] = true,
    [0xF72C361F] = true, [0xF7387CFA] = true, [0xF7590C90] = true, [0xF767B83D] = true, [0xF7D38711] = true, [0xF81CF70E] = true,
    [0xF820770B] = true, [0xF849DEA9] = true, [0xF8511DD0] = true, [0xF879328F] = true, [0xF91FBE0E] = true, [0xF948AFBF] = true,
    [0xF9A7EEC7] = true, [0xF9E6DB66] = true, [0xFA813907] = true, [0xFA8E0210] = true, [0xFB25E303] = true, [0xFB30238E] = true,
    [0xFB36335B] = true, [0xFBB41B17] = true, [0xFBC65500] = true, [0xFBF8DD4A] = true, [0xFC1455A4] = true, [0xFC5813FF] = true,
    [0xFC93C295] = true, [0xFCD5A28A] = true, [0xFD0FA52E] = true, [0xFD25F510] = true, [0xFD6F70EC] = true, [0xFDDAE7E3] = true,
    [0xFE0D83D7] = true, [0xFE5CE4AF] = true, [0xFEC167A3] = true, [0xFEE2A9D6] = true, [0xFEE3C0AC] = true, [0xFF263EB5] = true,
    [0xFF3009F0] = true, [0xFF56C990] = true, [0xFF90F365] = true, [0xFFCA0E80] = true,
}

local FEMALE_MODEST_BOT_ITEMS: { [number]: boolean } = {
    [0x008EB657] = true, [0x0161CA1E] = true, [0x01C54F24] = true, [0x03E1DF4B] = true, [0x0527B547] = true, [0x0595AD5A] = true,
    [0x076E3108] = true, [0x080C9F97] = true, [0x0862E299] = true, [0x0DCF56DA] = true, [0x0E60A265] = true, [0x0FB30FE7] = true,
    [0x10B0D58B] = true, [0x1540269A] = true, [0x16243BC6] = true, [0x16480369] = true, [0x17BB063B] = true, [0x1B12EA0B] = true,
    [0x1B95F267] = true, [0x1E015DBA] = true, [0x1E38A1BE] = true, [0x1F413023] = true, [0x2015500F] = true, [0x227BF921] = true,
    [0x2442B906] = true, [0x24DDA094] = true, [0x29F12AA7] = true, [0x2C0E1527] = true, [0x2C620EFA] = true, [0x2DFA5776] = true,
    [0x31605944] = true, [0x318DF299] = true, [0x31C01761] = true, [0x3265F4B0] = true, [0x378FA304] = true, [0x38400A78] = true,
    [0x386026F6] = true, [0x3A5F1675] = true, [0x3AFFCCC4] = true, [0x3B3F74BE] = true, [0x3C34F3EB] = true, [0x3C751572] = true,
    [0x3D35A9E8] = true, [0x3E4F39A9] = true, [0x40BC4CFD] = true, [0x4244B86A] = true, [0x4376966A] = true, [0x43BCF80B] = true,
    [0x448A2ACB] = true, [0x449E1924] = true, [0x46E927CA] = true, [0x47CBC3C0] = true, [0x48ED1019] = true, [0x4947D155] = true,
    [0x4A035119] = true, [0x4D784A6D] = true, [0x4DF48B49] = true, [0x4E9CE8BE] = true, [0x5463C2BF] = true, [0x555FBAA7] = true,
    [0x566D9D6C] = true, [0x56CECF54] = true, [0x5A0172C8] = true, [0x5D8591E7] = true, [0x5EB87151] = true, [0x5EE07AD3] = true,
    [0x5F1195A9] = true, [0x6118E2FA] = true, [0x6227B4D3] = true, [0x64A91192] = true, [0x68AAE0D2] = true, [0x6A51115D] = true,
    [0x6AB504EA] = true, [0x6CC7F38B] = true, [0x6E3733F4] = true, [0x71B642C8] = true, [0x725743F6] = true, [0x739B0546] = true,
    [0x777C2C02] = true, [0x78F3340E] = true, [0x7A9577BB] = true, [0x7AAF97D6] = true, [0x7B5294E5] = true, [0x7BD91A25] = true,
    [0x7C1E190C] = true, [0x7C2FE4B0] = true, [0x7D8EEBA1] = true, [0x7D92B7E0] = true, [0x7EAF3C23] = true, [0x7ECC178F] = true,
    [0x82ED5162] = true, [0x835E0C5E] = true, [0x83865E92] = true, [0x83E1E70B] = true, [0x855230C4] = true, [0x86530F36] = true,
    [0x898D03B9] = true, [0x8A9335F6] = true, [0x8B373824] = true, [0x8C4CB965] = true, [0x8DFEB5F4] = true, [0x8E22BEB8] = true,
    [0x8EC98E16] = true, [0x918AF9F1] = true, [0x91A745C1] = true, [0x91E61F50] = true, [0x95AEDF41] = true, [0x96B69F10] = true,
    [0x972905D7] = true, [0x97B29BB9] = true, [0x97D1D073] = true, [0x981DDFBB] = true, [0x9903A28A] = true, [0x99834301] = true,
    [0x9B3AA714] = true, [0x9BBD5171] = true, [0x9CAC189F] = true, [0x9D1B8272] = true, [0x9D37F3EF] = true, [0x9D8DDCD1] = true,
    [0x9D8F4B05] = true, [0xA0367D27] = true, [0xA0EAC6B2] = true, [0xA160F241] = true, [0xA27BB336] = true, [0xA5AC3CFB] = true,
    [0xA707BD6E] = true, [0xA86884D4] = true, [0xA8B2D707] = true, [0xAA7B6EED] = true, [0xAA9A3750] = true, [0xAD617CEC] = true,
    [0xAE5DBC02] = true, [0xAF0960A2] = true, [0xAF1C80AB] = true, [0xAF5A26EF] = true, [0xB0310297] = true, [0xB274EA8B] = true,
    [0xB2AE0785] = true, [0xB32752A2] = true, [0xB5F0DC80] = true, [0xB91CD180] = true, [0xBF692144] = true, [0xC0A6F1EC] = true,
    [0xC19824E1] = true, [0xC3F9BBD6] = true, [0xC7C09526] = true, [0xC8472009] = true, [0xC87C7D4C] = true, [0xCAFB753D] = true,
    [0xCB099454] = true, [0xCDAA0AAE] = true, [0xCF91278D] = true, [0xD222A6D4] = true, [0xD2D5481C] = true, [0xD2E1C774] = true,
    [0xD4FE0A26] = true, [0xD565A90C] = true, [0xD7476291] = true, [0xD88C531C] = true, [0xDAC1C4FE] = true, [0xDC5A043A] = true,
    [0xDF8DAE75] = true, [0xE088AD64] = true, [0xE1881F42] = true, [0xE1F5E620] = true, [0xE4176A57] = true, [0xE4E6EC3F] = true,
    [0xE4FF680D] = true, [0xE6174849] = true, [0xE75209B5] = true, [0xE7A3AE8D] = true, [0xEB17A1B5] = true, [0xEB4A5C39] = true,
    [0xEC767F0A] = true, [0xED458AEA] = true, [0xED590E98] = true, [0xF169C219] = true, [0xF1C856BD] = true, [0xF1E96213] = true,
    [0xF5231E70] = true, [0xF53B2587] = true, [0xFB1D6598] = true, [0xFC5FFE64] = true,
}

local MALE_MODEST_BOT_ITEMS: { [number]: boolean } = {
    [0x0100FAEF] = true, [0x01B8F8CF] = true, [0x0211D64C] = true, [0x042FC61B] = true, [0x05CA370E] = true, [0x0691474E] = true,
    [0x06D645B6] = true, [0x08E4B12C] = true, [0x0A2F89BC] = true, [0x0AA9F1B2] = true, [0x0B1BCE4D] = true, [0x0B740801] = true,
    [0x0D079399] = true, [0x0D3CB18A] = true, [0x0D7BED20] = true, [0x0DA64A05] = true, [0x0DC216EA] = true, [0x0E041161] = true,
    [0x0E0D0449] = true, [0x0E4CE3C3] = true, [0x0EF64932] = true, [0x10B22CAE] = true, [0x114EF938] = true, [0x14E7D4CD] = true,
    [0x15D89735] = true, [0x16F9C03A] = true, [0x183FFC97] = true, [0x1915B216] = true, [0x1B3B55D9] = true, [0x1BEE720D] = true,
    [0x1C90F137] = true, [0x1D82C0DF] = true, [0x1DECACF2] = true, [0x1ECE3726] = true, [0x1F69B4A3] = true, [0x20E529F9] = true,
    [0x21D291F8] = true, [0x22E2568E] = true, [0x23823288] = true, [0x239BE3CC] = true, [0x2546D5D7] = true, [0x25C540E7] = true,
    [0x2693040F] = true, [0x26C92478] = true, [0x2722F943] = true, [0x278B48A0] = true, [0x2BCE640E] = true, [0x2BDB9191] = true,
    [0x2D21146D] = true, [0x2DAAC14C] = true, [0x2E5B0923] = true, [0x2E8F4E37] = true, [0x2F4017A8] = true, [0x304B0C0F] = true,
    [0x310A1C54] = true, [0x31BD6365] = true, [0x3266B406] = true, [0x32C1CDB2] = true, [0x33E69689] = true, [0x3407BC52] = true,
    [0x34C437DB] = true, [0x386EB6C4] = true, [0x3A8AAEEF] = true, [0x3B4DB0C6] = true, [0x3B878951] = true, [0x3BEE6D39] = true,
    [0x3D05485D] = true, [0x3DF2B50D] = true, [0x3F1E7414] = true, [0x3F2A326A] = true, [0x3F303C49] = true, [0x3F4CB8D9] = true,
    [0x40A55083] = true, [0x436606B6] = true, [0x4476C8C8] = true, [0x44F21C2E] = true, [0x4518F260] = true, [0x452036AD] = true,
    [0x46B047A0] = true, [0x477948CC] = true, [0x47D51AF3] = true, [0x48508C06] = true, [0x4914FB38] = true, [0x4AB20B33] = true,
    [0x4B3BC2E4] = true, [0x4C5A3D1A] = true, [0x4C5E2AFE] = true, [0x4EE1300C] = true, [0x4F02560D] = true, [0x4F1FD997] = true,
    [0x4FDB59CF] = true, [0x516D93F7] = true, [0x5173DD12] = true, [0x51A9C1BE] = true, [0x51E161AB] = true, [0x55202A2A] = true,
    [0x553B6450] = true, [0x56557E79] = true, [0x56A86D2B] = true, [0x588726DD] = true, [0x59119DE3] = true, [0x5BE0C30A] = true,
    [0x5DDED85F] = true, [0x5EB98CAF] = true, [0x5FE979FD] = true, [0x6195EF98] = true, [0x61C03B50] = true, [0x620C3DEC] = true,
    [0x629B7D3F] = true, [0x62D46413] = true, [0x635F2675] = true, [0x64523428] = true, [0x64F1C9CD] = true, [0x665284BD] = true,
    [0x66C9F3DC] = true, [0x67D9CB18] = true, [0x68177494] = true, [0x683E9B0A] = true, [0x69A0931F] = true, [0x69B9934D] = true,
    [0x6D8E6665] = true, [0x6DCB9FCF] = true, [0x6DDA00E0] = true, [0x6DF8CFE7] = true, [0x6E5E2C0A] = true, [0x6F30C457] = true,
    [0x6FA72E98] = true, [0x70A2C3A5] = true, [0x70A8F865] = true, [0x70B3D736] = true, [0x70BBC12E] = true, [0x711EBC42] = true,
    [0x734B85F8] = true, [0x73D9DF83] = true, [0x74C337F0] = true, [0x761E546A] = true, [0x76BA5E90] = true, [0x778D2732] = true,
    [0x778E9A99] = true, [0x77F9610E] = true, [0x7972422E] = true, [0x7A3F6FE3] = true, [0x7BEB37B4] = true, [0x7C0437E2] = true,
    [0x7C4A60BE] = true, [0x7CAE5763] = true, [0x7CFBEFC6] = true, [0x7D064876] = true, [0x7DCFB6C3] = true, [0x7DE11499] = true,
    [0x7E50CBDD] = true, [0x7E9BB901] = true, [0x7F78BCDD] = true, [0x8073E6DD] = true, [0x820C4204] = true, [0x8243F047] = true,
    [0x84EE7E8B] = true, [0x873D47A2] = true, [0x87DDEF72] = true, [0x88F03659] = true, [0x89D3F1AE] = true, [0x8A3F0599] = true,
    [0x8B0EE567] = true, [0x8B58422C] = true, [0x8BB5B042] = true, [0x8BCE12E0] = true, [0x8C0ECB75] = true, [0x8D1213B0] = true,
    [0x8D415A60] = true, [0x8E52BB0F] = true, [0x8E75888E] = true, [0x8F1F172D] = true, [0x8F51ED0D] = true, [0x9050DA7A] = true,
    [0x9130B478] = true, [0x913E416B] = true, [0x918988BB] = true, [0x93ED5EC6] = true, [0x94D4BA75] = true, [0x955F61AA] = true,
    [0x95E123B5] = true, [0x981906CE] = true, [0x98200E46] = true, [0x9853E9DE] = true, [0x9982FF2F] = true, [0x99980199] = true,
    [0x9B155A8F] = true, [0x9D58B3A0] = true, [0x9D6273EB] = true, [0x9E0CBABD] = true, [0x9F06F7E6] = true, [0x9F58FE8F] = true,
    [0x9FC02B23] = true, [0xA3201269] = true, [0xA36BE5C6] = true, [0xA39C3BEA] = true, [0xA482045F] = true, [0xA4CF18E7] = true,
    [0xA55AA8BB] = true, [0xA5EAA271] = true, [0xA6F343B8] = true, [0xA6FB1D31] = true, [0xA7A8387D] = true, [0xA8CB0881] = true,
    [0xA90CDD65] = true, [0xAA5D5A8A] = true, [0xAA791C1D] = true, [0xAAE07AF0] = true, [0xAEB49580] = true, [0xAEB810C7] = true,
    [0xB08B8B4B] = true, [0xB0B330AF] = true, [0xB0C39BAB] = true, [0xB2C8256D] = true, [0xB39BC53D] = true, [0xB3D7869D] = true,
    [0xB540B9BC] = true, [0xB6DE39E5] = true, [0xB735A898] = true, [0xB74D29BD] = true, [0xB8C5B8B6] = true, [0xBA48AB7C] = true,
    [0xBB5AE258] = true, [0xBC71AD83] = true, [0xBC87E4CE] = true, [0xBE01B627] = true, [0xBED5C9D4] = true, [0xBEEC3933] = true,
    [0xBF94D965] = true, [0xC04B24AA] = true, [0xC07212FA] = true, [0xC0D193EB] = true, [0xC2087F54] = true, [0xC287D458] = true,
    [0xC44F43F9] = true, [0xC5995E5F] = true, [0xC5D05A09] = true, [0xC609AB01] = true, [0xC626853B] = true, [0xC6D127E8] = true,
    [0xC8EAFE73] = true, [0xCBC643EF] = true, [0xCC0ED340] = true, [0xCD46F4C9] = true, [0xCEAF2F74] = true, [0xCF50A47C] = true,
    [0xD0986D59] = true, [0xD2378A67] = true, [0xD2F61B4A] = true, [0xD320D998] = true, [0xD3D076E9] = true, [0xD46421B6] = true,
    [0xD54AFDC2] = true, [0xD637E7CA] = true, [0xD71652AC] = true, [0xD74B96C7] = true, [0xD78A2472] = true, [0xDA4980BF] = true,
    [0xDACE9EAD] = true, [0xDC70A1F1] = true, [0xDFF47C04] = true, [0xE0631296] = true, [0xE0BD1F7F] = true, [0xE25E5D92] = true,
    [0xE35658F4] = true, [0xE3908E4B] = true, [0xE46F7C35] = true, [0xE5BF859B] = true, [0xE733A197] = true, [0xE74CC9DC] = true,
    [0xE929A20B] = true, [0xE9AFBB8F] = true, [0xEC032432] = true, [0xECAE0CB1] = true, [0xECDC9233] = true, [0xEDD918F6] = true,
    [0xEDF4AB35] = true, [0xEE324574] = true, [0xEFCFAED9] = true, [0xF02BF92D] = true, [0xF06DC5BF] = true, [0xF1B3B1D3] = true,
    [0xF1C72AB8] = true, [0xF2038834] = true, [0xF2BA5E62] = true, [0xF30E2038] = true, [0xF3922468] = true, [0xF3C33AF1] = true,
    [0xF40D9395] = true, [0xF47BA101] = true, [0xF9DC2BCE] = true, [0xFA5E8704] = true, [0xFA7C816B] = true, [0xFBC0227E] = true,
    [0xFBD65FDC] = true, [0xFCA9407C] = true, [0xFD894A4C] = true, [0xFD8E278A] = true, [0xFE7D8845] = true, [0xFE95E8C4] = true,
    [0xFF131537] = true,
}

type OutfitJob = {
    ped: string,
    model: string,
    gender: string,
    top_hash: number,
    bot_hash: number,
    collection: number,
    elapsed: number,
}

type PedCandidate = {
    ped: string,
    dist_sq: number,
    is_male: boolean,
    model: string,
    rel: number,
    law_fac: number,
    outfit_hash: number,
}

local dressed_peds: { [string]: boolean } = {}
local skipped_peds: { [string]: boolean } = {}
local attempted_peds: { [string]: number } = {}
local next_try_at: { [string]: number } = {}
local active_peds: { [string]: boolean } = {}
local active_jobs: { OutfitJob } = {}
local pair_cache: { [number]: string } = {}
local valid_cache: { [number]: boolean } = {}
local logged_models: { [string]: boolean } = {}
local logged_model_count = 0

local scan_accum = 0.0
local total_time_s = 0.0
local world_ready_s = 0.0
local last_pool_log_s = -99.0
local revoked_on_boot = false
local was_cutscene = false
local shield_active = false
local shield_elapsed_s = 0.0
local last_decision_seen = 0

local dressed_f = 0
local dressed_m = 0
local fail_count = 0
local skip_animal = 0
local skip_law = 0
local skip_uniform = 0
local skip_modest = 0
local skip_male_casual = 0

local is_human_native_ok = true
local is_animal_native_ok = true
local law_faction_native_ok = true
local law_faction_disabled_reason = ""
local law_faction_samples: { [number]: number } = {}
local law_faction_total_seen = 0
local player_law_fac = 0
local player_law_checked = false
local rel_group_native_ok = true
local get_item_native_ok = true
local remove_tag_native_ok = true
local top_tag_entries: { { name: string, hash: number } }? = nil
local bot_tag_entries: { { name: string, hash: number } }? = nil
local male_short_tag_entries: { { name: string, hash: number } }? = nil
local logged_strip_models: { [string]: boolean } = {}
local logged_strip_count = 0
local logged_male_tag_models: { [string]: boolean } = {}
local logged_male_tag_count = 0

local function log(msg: string)
    vise.log("[HalalMod] " .. msg)
end

local function native_ok(): boolean
    return vise.native ~= nil and vise.native.available ~= nil and vise.native.available() == true
end

local function ncall(name: string, sig: string, ...: any): (boolean, any)
    return pcall(vise.native.call, name, sig, ...)
end

local function normalize_model_hex(v: any): string
    if type(v) == "string" and #v >= 3 then
        local up = string.upper(v)
        if string.sub(up, 1, 2) == "0X" then
            local hex = string.sub(up, 3)
            if #hex < 16 then
                hex = string.rep("0", 16 - #hex) .. hex
            end
            return "0x" .. hex
        end
        return v
    end
    return "unknown"
end

local function parse_item_hash32(pair_val: any): number?
    if type(pair_val) == "string" then
        local up = string.upper(pair_val)
        if string.sub(up, 1, 2) == "0X" then
            local hex = string.sub(up, 3)
            if #hex == 0 then return nil end
            local lo = if #hex > 8 then string.sub(hex, #hex - 7) else hex
            local n = tonumber(lo, 16)
            if n ~= nil and n ~= 0 then
                return n
            end
        end
    elseif type(pair_val) == "number" and pair_val ~= 0 then
        local n = pair_val % 4294967296
        if n ~= 0 then
            return n
        end
    end
    return nil
end

local function model_seed(mkey: string): number
    local acc = 0
    for i = 1, #mkey do
        acc = (acc * 31 + string.byte(mkey, i)) % 2147483647
    end
    return acc
end

local function resolve_item_pair(item_hash: number): (string?, boolean)
    if pair_cache[item_hash] ~= nil then
        return pair_cache[item_hash], valid_cache[item_hash] == true
    end
    local info = buffer.create(128)
    local ok_info, filled = ncall("ITEMDATABASE::ITEMDATABASE_FILLOUT_ITEM_INFO", "u32,buf->b", item_hash, info)
    if ok_info and filled == true then
        local kit = buffer.readu32(info, 0x18)
        if type(kit) == "number" and kit ~= 0 then
            local pair = string.format("0x%08X%08X", DEFAULT_OUTFIT_VARIANT, kit)
            pair_cache[item_hash] = pair
            valid_cache[item_hash] = true
            return pair, true
        end
    end
    pair_cache[item_hash] = ""
    valid_cache[item_hash] = false
    return nil, false
end

local function log_model_diag(
    tag: string,
    is_male: boolean,
    mkey: string,
    rel: number,
    law_fac: number,
    outfit_hash: number,
    items: { number }?
)
    local diag_key = tag .. ":" .. mkey
    if logged_models[diag_key] or logged_model_count >= 75 then
        return
    end
    logged_models[diag_key] = true
    logged_model_count += 1
    local item_str = ""
    if items ~= nil and #items > 0 then
        local parts: { string } = {}
        local lim = math.min(#items, 8)
        for i = 1, lim do
            table.insert(parts, string.format("0x%08X", items[i]))
        end
        item_str = string.format(" n=%d [%s%s]", #items, table.concat(parts, ","), if #items > lim then ",..." else "")
    end
    log(string.format(
        "SCAN [%s] %s model=%s rel=0x%08X law=0x%08X outfit=0x%08X%s",
        if is_male then "M" else "F", tag, mkey, rel, law_fac, outfit_hash, item_str
    ))
end

local function check_is_animal_or_non_human(ped: string, mkey: string): (boolean, string)
    if ANIMAL_MODELS[mkey] then
        return true, "animal_model"
    end
    if is_animal_native_ok then
        local ok_a, is_an = ncall("ENTITY::GET_IS_ANIMAL", "h->b", ped)
        if not ok_a then
            is_animal_native_ok = false
            log("Note: ENTITY::GET_IS_ANIMAL unavailable, using IS_PED_HUMAN + model set")
        elseif is_an == true then
            return true, "is_animal"
        end
    end
    if is_human_native_ok then
        local ok_h, is_hum = ncall("PED::IS_PED_HUMAN", "h->b", ped)
        if not ok_h then
            is_human_native_ok = false
            log("Note: PED::IS_PED_HUMAN unavailable, using GET_IS_ANIMAL + model set")
        elseif is_hum == false then
            return true, "not_human"
        end
    end
    return false, ""
end

local function query_rel_group(ped: string): number
    if not rel_group_native_ok then return 0 end
    local ok_r, rel = ncall("PED::GET_PED_RELATIONSHIP_GROUP_HASH", "h->u32", ped)
    if not ok_r then
        rel_group_native_ok = false
        return 0
    end
    if type(rel) == "number" then
        return rel
    end
    return 0
end

local function query_law_faction(ped: string): number
    if not law_faction_native_ok then return 0 end
    local ok_l, fac = ncall("LAW::_GET_LAW_FACTION_OF_PED", "h->u32", ped)
    if not ok_l then
        law_faction_native_ok = false
        law_faction_disabled_reason = "call_failed"
        return 0
    end
    if type(fac) ~= "number" or fac == 0 or fac == 0xFFFFFFFF then
        return 0
    end
    return fac
end

local function is_law_faction_active(fac: number): boolean
    if not law_faction_native_ok or fac == 0 or fac == 0xFFFFFFFF then
        return false
    end
    if fac == player_law_fac then
        return false
    end
    local c = law_faction_samples[fac] or 0
    if law_faction_total_seen >= 20 and c >= 15 and (c / law_faction_total_seen) > 0.75 then
        return false
    end
    return true
end

local function query_equipped_outfit(ped: string): number
    local ok_o, h = ncall("PED::_GET_EQUIPPED_OUTFIT_FOR_PED", "h->u32", ped)
    if ok_o and type(h) == "number" then
        return h
    end
    return 0
end

local function read_collection_items(c: number): { number }
    local items: { number } = {}
    if not get_item_native_ok then
        return items
    end
    for idx = 0, 63 do
        local ok_g, pair_val = ncall("VISE::_GET_OUTFIT_COLLECTION_ITEM", "i32,i32->u64", c, idx)
        if not ok_g then
            get_item_native_ok = false
            log("Note: VISE::_GET_OUTFIT_COLLECTION_ITEM unavailable, skipping item inspection")
            break
        end
        if pair_val == nil then
            break
        end
        local h = parse_item_hash32(pair_val)
        if h == nil then
            break
        end
        table.insert(items, h)
    end
    return items
end

local function ensure_tag_tables()
    if top_tag_entries ~= nil and bot_tag_entries ~= nil and male_short_tag_entries ~= nil then
        return
    end
    if vise.joaat == nil then
        remove_tag_native_ok = false
        return
    end
    local function build_list(names: { string }): { { name: string, hash: number } }
        local out: { { name: string, hash: number } } = {}
        for _, nm in ipairs(names) do
            local ok_h, h = pcall(vise.joaat, nm)
            if ok_h and type(h) == "number" and h ~= 0 then
                table.insert(out, { name = nm, hash = h })
            end
        end
        return out
    end
    top_tag_entries = build_list(TOP_TAG_NAMES)
    bot_tag_entries = build_list(BOTTOM_TAG_NAMES)
    male_short_tag_entries = build_list(MALE_TOO_SHORT_TAG_NAMES)
end

local function strip_tag_list(c: number, entries: { { name: string, hash: number } }, summary: { string }): number
    local total = 0
    for _, entry in ipairs(entries) do
        if not remove_tag_native_ok then break end
        local cnt = 0
        for _ = 1, 16 do
            local ok_r, hit = ncall("MISC::_REMOVE_OUTFIT_COLLECTION_ITEMS_WITH_TAG", "i32,u32->b", c, entry.hash)
            if not ok_r then
                remove_tag_native_ok = false
                log("Note: MISC::_REMOVE_OUTFIT_COLLECTION_ITEMS_WITH_TAG failed; disabling tag stripping")
                return total
            end
            if hit ~= true then
                break
            end
            cnt += 1
        end
        if cnt > 0 then
            total += cnt
            table.insert(summary, entry.name .. ":" .. tostring(cnt))
        end
    end
    return total
end

local function strip_clothing_by_tag(
    c: number,
    is_male: boolean,
    mkey: string,
    strip_tops: boolean,
    strip_bottoms: boolean,
    before_count: number
): boolean
    if not remove_tag_native_ok then
        return true
    end
    ensure_tag_tables()
    if not remove_tag_native_ok or top_tag_entries == nil or bot_tag_entries == nil then
        return true
    end
    local summary: { string } = {}
    local total = 0
    if strip_tops then
        total += strip_tag_list(c, top_tag_entries, summary)
    end
    if strip_bottoms then
        total += strip_tag_list(c, bot_tag_entries, summary)
    end
    local after_items = read_collection_items(c)
    local after_count = #after_items
    if not logged_strip_models[mkey] and logged_strip_count < 40 then
        logged_strip_models[mkey] = true
        logged_strip_count += 1
        log(string.format(
            "STRIP [%s] model=%s %d->%d total=%d tags=[%s]",
            if is_male then "M" else "F", mkey, before_count, after_count, total,
            if #summary > 0 then table.concat(summary, ",") else "none"
        ))
    end
    -- Safety guard: never apply if body/head/skin items were unexpectedly wiped!
    if before_count >= 10 and after_count < 4 then
        remove_tag_native_ok = false
        log(string.format(
            "SAFETY: aborted tag strip on %s (%d->%d items); disabling tag stripping to prevent missing body/head",
            mkey, before_count, after_count
        ))
        return false
    end
    return true
end

local function cancel_all_jobs()
    for _, job in ipairs(active_jobs) do
        ncall("MISC::_RELEASE_OUTFIT_COLLECTION", "u32->", job.collection)
    end
    table.clear(active_jobs)
    table.clear(active_peds)
end

local function copy_ped_into_collection(ped: string): (number?, { number })
    local ok_req, c = ncall("MISC::_REQUEST_OUTFIT_COLLECTION", "->u32")
    if not ok_req or type(c) ~= "number" or (c % 65536) == 65535 then
        return nil, {}
    end
    local ok_cp, copied = ncall("MISC::_COPY_PED_OUTFIT_TO_COLLECTION", "h,u32->b", ped, c)
    if ok_cp and copied == true then
        local worn = read_collection_items(c)
        if #worn > 0 then
            return c, worn
        end
        -- Fallback for club/unique/preset peds where COPY_PED_OUTFIT returned 0 items
        ncall("MISC::_RELEASE_OUTFIT_COLLECTION", "u32->", c)
        local ok_r2, c2 = ncall("MISC::_REQUEST_OUTFIT_COLLECTION", "->u32")
        if ok_r2 and type(c2) == "number" and (c2 % 65536) ~= 65535 then
            local ok_ca, ca_ok = ncall("MISC::_COPY_APPEARANCE_OF_PED_TO_OUTFIT_COLLECTION", "h,u32->b", ped, c2)
            if ok_ca and ca_ok == true then
                return c2, read_collection_items(c2)
            end
            ncall("MISC::_RELEASE_OUTFIT_COLLECTION", "u32->", c2)
        end
        -- Fall back to original copy if appearance copy wasn't available
        local ok_r3, c3 = ncall("MISC::_REQUEST_OUTFIT_COLLECTION", "->u32")
        if ok_r3 and type(c3) == "number" and (c3 % 65536) ~= 65535 then
            local ok_cp3, cp3 = ncall("MISC::_COPY_PED_OUTFIT_TO_COLLECTION", "h,u32->b", ped, c3)
            if ok_cp3 and cp3 == true then
                return c3, {}
            end
            ncall("MISC::_RELEASE_OUTFIT_COLLECTION", "u32->", c3)
        end
        return nil, {}
    end
    ncall("MISC::_RELEASE_OUTFIT_COLLECTION", "u32->", c)
    return nil, {}
end

local function start_modest_outfit(cand: PedCandidate, attempt_num: number): boolean
    local ped = cand.ped
    local mkey = cand.model
    local is_male = cand.is_male
    if #active_jobs >= 10 or active_peds[ped] then
        return false
    end

    local tops = if is_male then MALE_TOPS else FEMALE_TOPS
    local bots = if is_male then MALE_BOTTOMS else FEMALE_BOTTOMS
    local seed = model_seed(mkey) + (attempt_num * 3)
    local top_hash = tops[(seed % #tops) + 1]
    local bot_hash = bots[((math.floor(seed / 5)) % #bots) + 1]

    local c_opt, worn = copy_ped_into_collection(ped)
    if c_opt == nil then
        next_try_at[ped] = total_time_s + 3.0
        return false
    end
    local c = c_opt :: number
    local has_uniform = false
    local has_modest_top = false
    local has_modest_bot = false
    local has_rev_top = false
    local has_rev_bot = false
    local revealing_to_remove: { number } = {}

    for _, ih in ipairs(worn) do
        if UNIFORM_ITEMS[ih] then
            has_uniform = true
            break
        end
        if MODEST_TOP_ITEMS[ih] then
            has_modest_top = true
        end
        if is_male then
            if MALE_MODEST_BOT_ITEMS[ih] then
                has_modest_bot = true
            end
            if MALE_REVEALING_BOT_ITEMS[ih] then
                has_rev_bot = true
                table.insert(revealing_to_remove, ih)
            end
            if MALE_REVEALING_TOP_ITEMS[ih] then
                has_rev_top = true
                table.insert(revealing_to_remove, ih)
            end
        else
            if FEMALE_MODEST_BOT_ITEMS[ih] then
                has_modest_bot = true
            end
            if FEMALE_REVEALING_ITEMS[ih] then
                has_rev_top = true
                has_rev_bot = true
                table.insert(revealing_to_remove, ih)
            end
        end
    end

    if has_uniform then
        ncall("MISC::_RELEASE_OUTFIT_COLLECTION", "u32->", c)
        skipped_peds[ped] = true
        skip_uniform += 1
        log_model_diag("SKIP_UNIFORM", is_male, mkey, cand.rel, cand.law_fac, cand.outfit_hash, worn)
        return false
    end

    local need_top = true
    local need_bot = true

    if is_male then
        local is_casual_model = MALE_CASUAL_MODELS[mkey] == true
        local is_swim_model = MALE_SWIM_MODELS[mkey] == true
        local is_naked_model = MALE_NAKED_MODELS[mkey] == true

        -- Probe unnamed/swim males for Speedo/briefs/underwear/boxers/swimsuit/thong/towel tags!
        -- (Never probes "short"/"shorts"/"bottoms"/"pants", so normal shorts remain untouched.)
        local male_tag_hits: { string } = {}
        local male_tag_removed = 0
        if not is_casual_model and not has_rev_bot and not is_naked_model and remove_tag_native_ok then
            ensure_tag_tables()
            if remove_tag_native_ok and male_short_tag_entries ~= nil then
                male_tag_removed = strip_tag_list(c, male_short_tag_entries, male_tag_hits)
                if not logged_male_tag_models[mkey] and logged_male_tag_count < 30 then
                    logged_male_tag_models[mkey] = true
                    logged_male_tag_count += 1
                    if male_tag_removed > 0 then
                        log(string.format("M_TAG_HIT [M] model=%s removed=%d tags=[%s]", mkey, male_tag_removed, table.concat(male_tag_hits, ",")))
                    else
                        log(string.format("M_TAG_MISS [M] model=%s (swim=%s n=%d)", mkey, tostring(is_swim_model), #worn))
                    end
                end
            end
        end

        if has_rev_bot or is_naked_model or male_tag_removed > 0 then
            -- Speedo / briefs / boxers / towel / swimsuit / cutoffs / naked model -> hoodie + long pants!
            need_bot = true
            need_top = true
        elseif has_rev_top then
            -- Tank/crop/mesh top: add modest top ONLY, keep his shorts/pants!
            need_bot = false
            need_top = true
        elseif is_swim_model then
            -- Beach swimwear male model without Speedo/briefs tag: keep his swim shorts, cover bare torso only!
            need_bot = false
            need_top = not has_modest_top
        elseif has_modest_bot or is_casual_model then
            ncall("MISC::_RELEASE_OUTFIT_COLLECTION", "u32->", c)
            skipped_peds[ped] = true
            skip_male_casual += 1
            log_model_diag("SKIP_MALE_MODEST", true, mkey, cand.rel, cand.law_fac, cand.outfit_hash, worn)
            return false
        else
            -- Unnamed ambient male with no Speedo/briefs/swimsuit tag: keep his shorts & outfit untouched!
            ncall("MISC::_RELEASE_OUTFIT_COLLECTION", "u32->", c)
            skipped_peds[ped] = true
            skip_male_casual += 1
            log_model_diag("SKIP_MALE_DEFAULT", true, mkey, cand.rel, cand.law_fac, cand.outfit_hash, worn)
            return false
        end

        if not need_top and not need_bot then
            ncall("MISC::_RELEASE_OUTFIT_COLLECTION", "u32->", c)
            skipped_peds[ped] = true
            skip_modest += 1
            log_model_diag("SKIP_MODEST", true, mkey, cand.rel, cand.law_fac, cand.outfit_hash, worn)
            return false
        end
    else
        -- Female: unchanged strict full-coverage rule
        if not has_rev_top and not has_rev_bot and has_modest_top and has_modest_bot then
            ncall("MISC::_RELEASE_OUTFIT_COLLECTION", "u32->", c)
            skipped_peds[ped] = true
            skip_modest += 1
            log_model_diag("SKIP_MODEST", false, mkey, cand.rel, cand.law_fac, cand.outfit_hash, worn)
            return false
        end
    end

    -- Remove known revealing items cleanly (verified safe MISC::_REMOVE_OUTFIT_COLLECTION_ITEM)
    for _, rh in ipairs(revealing_to_remove) do
        ncall("MISC::_REMOVE_OUTFIT_COLLECTION_ITEM", "u32,u32->b", c, rh)
    end

    -- Replace (don't stack!) by stripping existing clothing items via verified outfit tags.
    -- Body/identity tags (head, hair, eyes, skin, teeth, stubble) and shoes/accessories stay untouched.
    if not strip_clothing_by_tag(c, is_male, mkey, need_top, need_bot, #worn) then
        ncall("MISC::_RELEASE_OUTFIT_COLLECTION", "u32->", c)
        return false
    end

    local diag_tag = if is_male and not need_bot then "DRESS_TOP" else "DRESS"
    log_model_diag(diag_tag, is_male, mkey, cand.rel, cand.law_fac, cand.outfit_hash, worn)

    local inserted_any = false
    local used_top = 0
    local used_bot = 0

    if need_top then
        local top_pair: string? = nil
        local top_ok = false
        if attempt_num >= 6 then
            local fb = if is_male then MALE_FALLBACK_TOP else FEMALE_FALLBACK_TOP
            top_pair, top_ok = resolve_item_pair(fb)
            if top_ok then top_hash = fb end
        else
            top_pair, top_ok = resolve_item_pair(top_hash)
            if not top_ok then
                for _, cand_t in ipairs(tops) do
                    local cp, cok = resolve_item_pair(cand_t)
                    if cok and cp ~= nil then top_pair = cp; top_ok = true; top_hash = cand_t; break end
                end
            end
        end
        if top_ok and top_pair ~= nil then
            local ok_it, ins = ncall("MISC::_INSERT_OUTFIT_COLLECTION_ITEM", "u32,u64->b", c, top_pair)
            if ok_it and ins == true then
                inserted_any = true
                used_top = top_hash
            end
        end
    end

    if need_bot and attempt_num < 6 then
        local bot_pair, bot_ok = resolve_item_pair(bot_hash)
        if not bot_ok then
            for _, cand_b in ipairs(bots) do
                local bp, bok = resolve_item_pair(cand_b)
                if bok and bp ~= nil then bot_pair = bp; bot_ok = true; bot_hash = cand_b; break end
            end
        end
        if bot_ok and bot_pair ~= nil then
            local ok_ib, ins_b = ncall("MISC::_INSERT_OUTFIT_COLLECTION_ITEM", "u32,u64->b", c, bot_pair)
            if ok_ib and ins_b == true then
                inserted_any = true
                used_bot = bot_hash
            end
        end
    end

    if not inserted_any then
        ncall("MISC::_RELEASE_OUTFIT_COLLECTION", "u32->", c)
        return false
    end

    local ok_ld, loaded = ncall("VISE::_LOAD_OUTFIT_COLLECTION", "u32->b", c)
    if not ok_ld or loaded ~= true then
        ncall("MISC::_RELEASE_OUTFIT_COLLECTION", "u32->", c)
        return false
    end

    active_peds[ped] = true
    table.insert(active_jobs, {
        ped = ped,
        model = mkey,
        gender = if is_male then "M" else "F",
        top_hash = used_top,
        bot_hash = used_bot,
        collection = c,
        elapsed = 0.0,
    })
    return true
end

local function tick_jobs(dt: number)
    local i = 1
    while i <= #active_jobs do
        local job = active_jobs[i]
        job.elapsed += dt
        local done = false

        local ok_app, req = ncall("MISC::_GET_APPEARANCE_OF_OUTFIT_COLLECTION", "u32->h", job.collection)
        if ok_app and req ~= nil and vise.native.handle_valid(req) then
            local ok_has, loaded = ncall("MISC::_HAS_OUTFIT_REQUEST_LOADED", "h->b", req)
            if ok_has and loaded == true then
                local ok_ap, applied = ncall("INVENTORY::_APPLY_INVENTORY_ITEM_TO_PED", "h,h,b->b", job.ped, req, false)
                ncall("MISC::_RELEASE_OUTFIT_COLLECTION", "u32->", job.collection)
                if ok_ap and applied ~= false then
                    dressed_peds[job.ped] = true
                    if job.gender == "M" then dressed_m += 1 else dressed_f += 1 end
                    if (dressed_f + dressed_m) <= 30 then
                        log(string.format(
                            "DRESSED [%s] model=%s top=0x%08X bot=0x%08X (F=%d M=%d skip_an=%d skip_law=%d skip_uni=%d skip_mod=%d skip_mc=%d)",
                            job.gender, job.model, job.top_hash, job.bot_hash,
                            dressed_f, dressed_m, skip_animal, skip_law, skip_uniform, skip_modest, skip_male_casual
                        ))
                    end
                else
                    fail_count += 1
                    local tries = attempted_peds[job.ped] or 0
                    next_try_at[job.ped] = total_time_s + (if tries < 4 then 2.5 else 10.0)
                    if fail_count <= 25 then
                        log(string.format(
                            "JOB_FAIL [%s] reason=apply_false ok=%s ret=%s model=%s try=%d",
                            job.gender, tostring(ok_ap), tostring(applied), job.model, tries
                        ))
                    end
                end
                done = true
            end
        end

        if not done and job.elapsed >= JOB_TIMEOUT_S then
            ncall("MISC::_RELEASE_OUTFIT_COLLECTION", "u32->", job.collection)
            fail_count += 1
            local tries = attempted_peds[job.ped] or 0
            next_try_at[job.ped] = total_time_s + (if tries < 4 then 3.0 else 10.0)
            if fail_count <= 25 then
                log(string.format("JOB_FAIL [%s] reason=timeout model=%s try=%d", job.gender, job.model, tries))
            end
            done = true
        end

        if done then
            active_peds[job.ped] = nil
            table.remove(active_jobs, i)
        else
            i += 1
        end
    end
end

local function restore_shield()
    if shield_active then
        shield_active = false
        shield_elapsed_s = 0.0
    end
    if native_ok() then
        ncall("CAMERA::_REVOKE_SCREEN_FADE_OUT", "->")
    end
end

local function apply_config(next_cfg: any)
    if type(next_cfg) ~= "table" then return end
    for k, v in pairs(next_cfg) do
        (cfg :: any)[k] = v
    end
    log(string.format(
        "Config synced: enabled=%s dry_run=%s modesty=%s (F=%s M=%s) r=%.0fm",
        tostring(cfg.enabled), tostring(cfg.dry_run),
        tostring(cfg.modesty_enabled), tostring(cfg.cover_females), tostring(cfg.cover_males),
        cfg.scan_radius_m or 60
    ))
    if not cfg.enabled or cfg.dry_run or cfg.mission_action == "log_only" then
        restore_shield()
    end
end

vise.events.on("halal_mod:config", apply_config)

local function is_player_in_world(): (boolean, string?, number, number, number)
    local ok_p, player_ped = ncall("PLAYER::PLAYER_PED_ID", "->h")
    if not ok_p or not vise.native.handle_valid(player_ped) then
        return false, nil, 0, 0, 0
    end
    local ok_pos, px, py, pz = ncall("ENTITY::GET_ENTITY_COORDS", "h,b->v3", player_ped, true)
    if not ok_pos or type(px) ~= "number" or type(py) ~= "number" or type(pz) ~= "number" then
        return false, nil, 0, 0, 0
    end
    if math.abs(px) < 1.0 and math.abs(py) < 1.0 then
        return false, nil, 0, 0, 0
    end
    return true, player_ped, px, py, pz
end

local function check_cutscenes(dt: number, in_world: boolean)
    if shield_active then
        shield_elapsed_s += dt
        if shield_elapsed_s >= 25.0 then restore_shield() end
    end
    if not in_world or world_ready_s < 5.0 then return end
    local ok_c, playing = ncall("ANIMSCENE::_IS_CUTSCENE_PLAYING", "->b")
    if not ok_c then return end
    local is_cut = (playing == true)
    if is_cut and not was_cutscene then
        was_cutscene = true
        if cfg.warn_enabled and cfg.warn_before_cutscenes and vise.subtitle and vise.subtitle.show then
            pcall(vise.subtitle.show, "[Halal Mod] Cutscene started  |  F11: Skip  •  F12: Dismiss", 5000)
        end
        if not cfg.dry_run and cfg.filter_music_haram then
            ncall("AUDIO::_TURN_LOCAL_PLAYER_RADIO_OFF", "->")
        end
        if not cfg.dry_run and (cfg.mission_action == "fade_and_mute" or cfg.warn_fade_during) then
            local ok_f = ncall("CAMERA::_INITIATE_SCREEN_FADE_OUT", "i32->", 200)
            if ok_f then shield_active = true; shield_elapsed_s = 0.0 end
        end
    elseif not is_cut and was_cutscene then
        was_cutscene = false
        restore_shield()
    end

    local dec = cfg.last_warning_decision or 0
    if dec ~= last_decision_seen then
        last_decision_seen = dec
        if dec == 2 and shield_active then restore_shield() end
    end
end

local function scan_peds(player_ped: string, px: number, py: number, pz: number)
    if not cfg.modesty_enabled or cfg.dry_run then return end
    if not cfg.cover_females and not cfg.cover_males then return end
    if not World.pool_available() then return end

    if not player_law_checked then
        player_law_checked = true
        player_law_fac = query_law_faction(player_ped)
        local prel = query_rel_group(player_ped)
        log(string.format("Player baseline: rel=0x%08X law=0x%08X (law_ok=%s)", prel, player_law_fac, tostring(law_faction_native_ok)))
    end

    local radius = cfg.scan_radius_m or 60.0
    local r2 = radius * radius
    -- Scan ALL live peds in the pool (not truncated at arbitrary slot 256!)
    local peds = World.get_all_peds(1024)
    local candidates: { PedCandidate } = {}
    local in_radius = 0

    for _, ped in ipairs(peds) do
        local tries = attempted_peds[ped] or 0
        local ready_retry = (next_try_at[ped] or 0.0) <= total_time_s
        if ped ~= player_ped and not dressed_peds[ped] and not skipped_peds[ped] and not active_peds[ped] and tries < MAX_ATTEMPTS and ready_retry then
            local ok_e, ex, ey, ez = ncall("ENTITY::GET_ENTITY_COORDS", "h,b->v3", ped, true)
            if ok_e and type(ex) == "number" then
                local dx, dy, dz = ex - px, ey - py, ez - pz
                local d2 = dx * dx + dy * dy + dz * dz
                if d2 <= r2 then
                    in_radius += 1
                    local ok_mod, model_raw = ncall("ENTITY::GET_ENTITY_MODEL", "h->u64", ped)
                    local mkey = if ok_mod then normalize_model_hex(model_raw) else "unknown"

                    -- 1. Exclude ALL animals & non-human peds
                    local is_an, an_reason = check_is_animal_or_non_human(ped, mkey)
                    if is_an then
                        skipped_peds[ped] = true
                        skip_animal += 1
                        log_model_diag("SKIP_" .. string.upper(an_reason), false, mkey, 0, 0, 0, nil)
                    elseif SERVICE_MODELS[mkey] then
                        -- 2. Exclude uniformed service/emergency models (EMTs, coast guard, security, rangers, etc.)
                        skipped_peds[ped] = true
                        skip_uniform += 1
                        log_model_diag("SKIP_SERVICE", false, mkey, 0, 0, 0, nil)
                    else
                        -- 3. Exclude law enforcement / emergency relationship groups & active law faction
                        local rel = query_rel_group(ped)
                        local law_fac = query_law_faction(ped)
                        if law_fac ~= 0 then
                            law_faction_total_seen += 1
                            law_faction_samples[law_fac] = (law_faction_samples[law_fac] or 0) + 1
                        end

                        if LAW_REL_GROUPS[rel] or is_law_faction_active(law_fac) then
                            skipped_peds[ped] = true
                            skip_law += 1
                            local outfit_h = query_equipped_outfit(ped)
                            log_model_diag("SKIP_LAW", false, mkey, rel, law_fac, outfit_h, nil)
                        else
                            local ok_m, is_male = ncall("PED::IS_PED_MALE", "h->b", ped)
                            if ok_m and type(is_male) == "boolean" then
                                local want = (is_male == false and cfg.cover_females) or (is_male == true and cfg.cover_males)
                                if want then
                                    local outfit_h = query_equipped_outfit(ped)
                                    table.insert(candidates, {
                                        ped = ped,
                                        dist_sq = d2,
                                        is_male = is_male,
                                        model = mkey,
                                        rel = rel,
                                        law_fac = law_fac,
                                        outfit_hash = outfit_h,
                                    })
                                end
                            end
                        end
                    end
                end
            end
        end
    end

    if (#peds > 256 or in_radius > 40) and (total_time_s - last_pool_log_s) >= 20.0 then
        last_pool_log_s = total_time_s
        log(string.format("POOL live=%d pending_in_radius=%d active_jobs=%d", #peds, in_radius, #active_jobs))
    end

    table.sort(candidates, function(a, b)
        return a.dist_sq < b.dist_sq
    end)

    -- Cap per-tick outfit inspections to avoid frame hitches on crowded beaches
    local started = 0
    for _, cand in ipairs(candidates) do
        if #active_jobs >= 10 or started >= MAX_STARTS_PER_SCAN then break end
        local attempt = attempted_peds[cand.ped] or 0
        if start_modest_outfit(cand, attempt) then
            attempted_peds[cand.ped] = attempt + 1
        end
        started += 1
    end
end

vise.on_tick(function(dt: number)
    total_time_s += dt
    if not native_ok() then return end
    if not revoked_on_boot then
        revoked_on_boot = true
        restore_shield()
    end

    local in_world, player_ped, px, py, pz = is_player_in_world()
    if in_world then world_ready_s += dt else world_ready_s = 0.0 end

    tick_jobs(dt)
    if not cfg.enabled then
        if shield_active then restore_shield() end
        return
    end
    if cfg.filter_music_haram and not cfg.dry_run and in_world then
        ncall("AUDIO::_TURN_LOCAL_PLAYER_RADIO_OFF", "->")
    end
    check_cutscenes(dt, in_world)

    if not in_world or world_ready_s < 5.0 or player_ped == nil then
        return
    end

    scan_accum += dt
    local interval = math.max(0.2, (cfg.scan_interval_ms or 350) / 1000.0)
    if scan_accum >= interval then
        scan_accum = 0.0
        scan_peds(player_ped, px, py, pz)
    end
end)

vise.on_unload(function(_reason: string)
    cancel_all_jobs()
    restore_shield()
    log(string.format(
        "Unloaded cleanly (F=%d M=%d fail=%d skip_an=%d skip_law=%d skip_uni=%d skip_mod=%d skip_mc=%d law_note=%s)",
        dressed_f, dressed_m, fail_count, skip_animal, skip_law, skip_uniform, skip_modest, skip_male_casual, law_faction_disabled_reason
    ))
end)

log("Halal Mod v0.7.7 started (full pool 1024, Speedo tag probe, cooldown retries, clean tag strip)")
