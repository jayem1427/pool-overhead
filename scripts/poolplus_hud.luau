--!strict
-- Pool+ HUD companion (install as <VISE folder>\scripts\poolplus_hud.luau). Until Pool+ 3.0 it was NineBall's
-- nineball_hud.luau; it serves Pool+'s 9-ball.
--
-- 1. The shot calls on screen. The Pool+ plugin cannot post the game's own notices: VISE gives those
--    (vise.gameui) to Luau scripts only. So the plugin writes each shot call into a small mailbox in a page of
--    its own memory, and this script reads it every tick (vise.memory.read is a checked read: nil when nothing
--    is there) and shows each new call with vise.gameui.notice.
-- 2. (NineBall 1.8.0) A Pool+ page in vise-menu (F4 / Insert, Extensions): the opponent's difficulty (easier / harder;
--    vise-menu gives scripts buttons and switches, no slider), the ball marker and the shot calls on or off. A
--    script can write no file but its own storage, so a change goes to vise.storage (scripts\.data\
--    poolplus_hud.json); the plugin reads that file, applies the change at once, saves it in PoolPlus.ini and
--    says so in the mailbox.
--
-- Mailbox (version 2, 512 bytes, at the first free one of the addresses below):
--   0 "POOLPLUS" (NineBall 1.8.0's said "NINEBALL")  8 u32 version  12 u32 seq  16 f32 seconds  20 u32 process id
--   24 kind[16]   40 title[32]   72 text[180]   252 u32 seq again
--   256 u32 stSeq  260 i32 difficulty  264 u32 flags (1 marker, 2 calls)  268 u32 applied  272 u32 stSeq again
-- seq / stSeq are odd while the plugin writes; a block is read when both copies are equal and even.
--
-- 1.8.0: a notice the game refuses (it does while its own camera shows the computer's shot) is tried again for a
-- few seconds and then dropped. 1.7.1 put it in the game's hint box instead: that is the big grey-purple panel
-- with "9-BALL" over it. The hint box is no longer used from here.

local CANDIDATES = { 0x4E4E42000000, 0x5E4E42000000, 0x6E4E42000000, 0x3E4E42000000 }
local KINDS = { "tip", "toast", "banner", "big", "card" }
local VALID: { [string]: boolean } = { tip = true, toast = true, banner = true, big = true, card = true, cycle = true }
local RETRY_EVERY = 0.5 -- seconds between tries of a refused notice
local RETRY_FOR = 6.0 -- seconds a refused notice is tried for

local box: number? = nil
local boxSize = 256
local boxPid = 0
local lastSeq = -1
local lookIn = 0.0
local current: number? = nil
local cycleAt = 0
local told: { [string]: boolean } = {}

-- a call waiting to be shown (refused so far)
type Pending = { kind: string, line: string, seconds: number, age: number, wait: number, tries: number, why: string }
local pending: Pending? = nil

local function once(key: string, message: string)
    if told[key] then
        return
    end
    told[key] = true
    vise.log("poolplus_hud: " .. message)
end

local function cstr(b: buffer, offset: number, count: number): string
    local s = buffer.readstring(b, offset, count)
    local z = string.find(s, "\0", 1, true)
    if z ~= nil then
        s = string.sub(s, 1, z - 1)
    end
    -- the game's text takes no control characters
    return (string.gsub(s, "%c", " "))
end

local function readBox(address: number): (buffer?, number)
    local ok, b = pcall(vise.memory.read, address, 512)
    if not ok or b == nil then
        -- a version 1 plugin's page may end sooner; try its 256 bytes
        ok, b = pcall(vise.memory.read, address, 256)
        if not ok or b == nil then
            return nil, 0
        end
    end
    local data = b :: buffer
    if buffer.readstring(data, 0, 8) ~= "POOLPLUS" then
        return nil, 0
    end
    local version = buffer.readu32(data, 8)
    if version == 2 and buffer.len(data) >= 512 then
        return data, 512
    elseif version == 1 then
        return data, 256
    end
    return nil, 0
end

-- ---- the shot calls ----------------------------------------------------------------------------------------

local function gameui(): any
    local g: any = (vise :: any).gameui
    if type(g) == "table" and type(g.notice) == "function" and type(g.available) == "function" and g.available() then
        return g
    end
    return nil
end

-- One try; true when the game took it.
local function tryNotice(p: Pending): boolean
    local g = gameui()
    if g == nil then
        p.why = "vise.gameui is not available"
        return false
    end
    if current ~= nil and type(g.cancel) == "function" then
        pcall(g.cancel, current)
        current = nil
    end
    local ok, id, why = pcall(g.notice, p.kind, "", p.line, nil, p.seconds)
    if ok and type(id) == "number" then
        current = id
        if p.tries > 0 then
            vise.log(string.format("poolplus_hud: shown as %s (notice %d) after %d refusal(s), %.1f s late: %s", p.kind, id, p.tries, p.age, p.line))
        else
            vise.log(string.format("poolplus_hud: shown as %s (notice %d): %s", p.kind, id, p.line))
        end
        return true
    end
    p.why = tostring(if ok then why else id)
    return false
end

local function show(kind: string, title: string, text: string, seconds: number)
    local line = if title ~= "" then title .. ": " .. text else text
    local use = kind
    if kind == "cycle" then
        cycleAt = cycleAt % #KINDS + 1
        use = KINDS[cycleAt]
        line = "[" .. use .. "] " .. line
    end
    if pending ~= nil then
        vise.log(string.format("poolplus_hud: a call never shown (refused %d time(s): %s), replaced by a newer one: %s", pending.tries, pending.why, pending.line))
        pending = nil
    end
    local p: Pending = { kind = use, line = line, seconds = seconds, age = 0, wait = RETRY_EVERY, tries = 0, why = "" }
    if not tryNotice(p) then
        p.tries = 1
        vise.log(string.format("poolplus_hud: the game's %s notice was refused (%s): trying again for %.0f s", use, p.why, RETRY_FOR))
        pending = p
    end
end

local function retryTick(dt: number)
    local p = pending
    if p == nil then
        return
    end
    p.age += dt
    p.wait -= dt
    if p.wait > 0 then
        return
    end
    p.wait = RETRY_EVERY
    if tryNotice(p) then
        pending = nil
        return
    end
    p.tries += 1
    if p.age >= RETRY_FOR then
        vise.log(string.format("poolplus_hud: not shown: the game refused the %s notice %d time(s) over %.1f s (%s); see vise.log for the call: %s", p.kind, p.tries, p.age, p.why, p.line))
        pending = nil
    end
end

-- ---- the vise-menu page ------------------------------------------------------------------------------------

local MenuBridge: any = nil
do
    local ok, m = pcall(require, "menu_bridge")
    if ok then
        MenuBridge = m
    else
        once("nobridge", "VISE's scripts\\lib\\menu_bridge.luau could not be loaded (" .. tostring(m) .. "): no Pool+ page in vise-menu; PoolPlus.ini still sets everything")
    end
end

local DEFAULT_DIFFICULTY = 35
local bridge: any = nil
local page: any = nil
local mySeq = 0 -- the number of the last change made here (kept in storage)
local difficulty = DEFAULT_DIFFICULTY
local marker = true
local calls = true
local known = false -- the plugin's settings have been read once
local stLast = -1
local lastCmd: string? = nil -- vise-menu's last command when the page was added: old news
local pollIn = 0.0

do
    local ok, st = pcall(vise.storage.get, "settings")
    if ok and type(st) == "table" and type(st.seq) == "number" then
        mySeq = st.seq
    end
end

local function describe(d: number): string
    if d <= 15 then
        return "a beginner"
    elseif d <= 45 then
        return "a casual player"
    elseif d <= 70 then
        return "a good club player"
    elseif d < 100 then
        return "a strong player"
    end
    return "near perfect"
end

local function refreshLabels()
    if page == nil then
        return
    end
    page:set_label("difficulty", string.format("Opponent difficulty: %d of 100 (%s)", difficulty, describe(difficulty)))
    page:set_toggle("marker", marker)
    page:set_toggle("calls", calls)
end

local function store()
    mySeq += 1
    local okc, res = pcall(vise.storage.set, "settings", { seq = mySeq, difficulty = difficulty, marker = marker, calls = calls })
    local ok = okc and res ~= false
    vise.log(string.format("poolplus_hud: menu: difficulty %d, ball marker %s, shot calls %s (change %d%s)", difficulty, tostring(marker), tostring(calls), mySeq,
        if ok then "; Pool+ applies it within a second" else "; could NOT be stored"))
    -- a small notice too, in case vise-menu shows the page's new label only after "Refresh Script Menus"
    show("toast", "", string.format("Pool+: opponent difficulty %d of 100 (%s)%s", difficulty, describe(difficulty),
        if ok then "" else " - could not be saved"), 2.5)
end

local function setDifficulty(d: number)
    d = math.clamp(math.floor(d + 0.5), 0, 100)
    if d == difficulty then
        return
    end
    difficulty = d
    refreshLabels()
    store()
end

local function buildMenu()
    if MenuBridge == nil or bridge ~= nil then
        return
    end
    local ok, err = pcall(function()
        bridge = MenuBridge.new()
        local okc, raw = pcall(vise.menu.poll_cmd)
        lastCmd = if okc and type(raw) == "string" then raw else nil
        page = bridge:add_menu("poolplus", "Pool+", "9-ball: the computer opponent's difficulty, the ball marker and the shot calls. Saved to PoolPlus.ini.")
        page:add_action("difficulty", "Opponent difficulty", "How well the computer plays 9-ball: 100 = near perfect (the 1.7.1 opponent), 35 = a fair casual player (the default). Press to set 35 again.", function()
            setDifficulty(DEFAULT_DIFFICULTY)
        end)
        page:add_action("harder", "Harder (+5)", "The computer misses fewer pots and fouls less.", function()
            setDifficulty(difficulty + 5)
        end)
        page:add_action("easier", "Easier (-5)", "The computer misses more pots and plays safe more often.", function()
            setDifficulty(difficulty - 5)
        end)
        page:add_toggle("marker", "Show the ball to hit", "On your turn a light pulses over the lowest ball for a few seconds.", marker, function(on: boolean)
            marker = on
            store()
        end)
        page:add_toggle("calls", "Shot calls on screen", "The call of every shot as a small notice (always in vise.log).", calls, function(on: boolean)
            calls = on
            store()
        end)
        refreshLabels()
        bridge:sync(true)
    end)
    if not ok then
        bridge = nil
        page = nil
        once("menufail", "the Pool+ page could not be added to vise-menu (" .. tostring(err) .. ")")
    else
        vise.log("poolplus_hud: Pool+ page added to vise-menu (Extensions)")
    end
end

-- The plugin's settings block; adopted when the plugin has taken our last change (or there was none).
local function readSettings(b: buffer)
    local s1 = buffer.readu32(b, 256)
    if s1 % 2 == 1 or buffer.readu32(b, 272) ~= s1 or s1 == stLast then
        return
    end
    stLast = s1
    local applied = buffer.readu32(b, 268)
    if applied ~= mySeq and known then
        return -- our change is on its way
    end
    local d = buffer.readi32(b, 260)
    local flags = buffer.readu32(b, 264)
    difficulty = math.clamp(d, 0, 100)
    marker = bit32.band(flags, 1) ~= 0
    calls = bit32.band(flags, 2) ~= 0
    if applied > mySeq then
        mySeq = applied
    end
    known = true
    buildMenu()
    refreshLabels()
end

-- ---- the tick ----------------------------------------------------------------------------------------------

vise.on_tick(function(dt: number)
    retryTick(dt)
    pollIn -= dt
    if bridge ~= nil and pollIn <= 0 then
        pollIn = 0.2 -- vise-menu's command file, five times a second
        pcall(function()
            -- vise-menu keeps its last command in a file; one not seen before is new (menu_bridge's own poll would
            -- also replay the last command of an earlier session)
            local okc, raw = pcall(vise.menu.poll_cmd)
            if okc and type(raw) == "string" and raw ~= lastCmd then
                lastCmd = raw
                local cmd = MenuBridge.parse_command(raw)
                if cmd ~= nil then
                    bridge._last_seq = cmd.seq - 1
                    bridge:dispatch_command_json(raw)
                end
            end
            if bridge:is_dirty() then
                bridge:sync()
            end
        end)
    end
    if box == nil then
        lookIn -= dt
        if lookIn > 0 then
            return
        end
        lookIn = 2.0
        for _, address in CANDIDATES do
            local b, size = readBox(address)
            if b ~= nil then
                box = address
                boxSize = size
                boxPid = buffer.readu32(b, 20)
                -- what is there already is old news
                lastSeq = buffer.readu32(b, 12)
                stLast = -1
                vise.log(string.format("poolplus_hud: Pool+'s mailbox found at 0x%X (version %d); calls are shown as the game's notices", address, buffer.readu32(b, 8)))
                break
            end
        end
        return
    end
    local b, size = readBox(box :: number)
    if b == nil then
        -- the plugin went away (or never comes back): look again from time to time
        box = nil
        lookIn = 2.0
        return
    end
    boxSize = size
    local pid = buffer.readu32(b, 20)
    if pid ~= boxPid then
        boxPid = pid
        lastSeq = -1
        stLast = -1
    end
    if boxSize >= 512 then
        readSettings(b)
    end
    local seq = buffer.readu32(b, 12)
    if seq == lastSeq or seq % 2 == 1 or buffer.readu32(b, 252) ~= seq then
        return
    end
    lastSeq = seq
    local seconds = buffer.readf32(b, 16)
    if not (seconds >= 0.5 and seconds <= 30) then
        seconds = 3.5
    end
    local kind = cstr(b, 24, 16)
    if not VALID[kind] then
        kind = "toast"
    end
    show(kind, cstr(b, 40, 32), cstr(b, 72, 180), seconds)
end)

vise.on_unload(function(_reason: string)
    local g: any = (vise :: any).gameui
    if current ~= nil and type(g) == "table" and type(g.cancel) == "function" then
        pcall(g.cancel, current)
    end
end)
