--!strict
-- NineBall HUD companion (install as <VISE folder>\scripts\nineball_hud.luau).
--
-- The NineBall plugin (hud_style = luau, the default since 1.4.0) cannot post the game's own notices:
-- VISE gives those (vise.gameui) to Luau scripts only. So the plugin writes each shot call into a small
-- mailbox in a page of its own memory, and this script reads it every tick (vise.memory.read is a
-- checked read: nil when nothing is there) and shows each new call with vise.gameui.notice.
--
-- Mailbox (256 bytes, at the first free one of the addresses below):
--   0 "NINEBALL"  8 u32 version (1)  12 u32 seq  16 f32 seconds  20 u32 process id
--   24 kind[16]   40 title[32]   72 text[180]   252 u32 seq again
-- seq is odd while the plugin writes; a call is read when both copies of seq are equal and even.
--
-- kind (NineBall.ini hud_kind): tip, toast, banner, big, card, or cycle (each call the next kind,
-- its name in front, to find the one that sits at the bottom of the screen).
-- If vise.gameui is not there, the call goes to the game's hint box instead.

local CANDIDATES = { 0x4E4E42000000, 0x5E4E42000000, 0x6E4E42000000, 0x3E4E42000000 }
local SIZE = 256
local KINDS = { "tip", "toast", "banner", "big", "card" }
local VALID: { [string]: boolean } = { tip = true, toast = true, banner = true, big = true, card = true, cycle = true }

local box: number? = nil
local boxPid = 0
local lastSeq = -1
local lookIn = 0.0
local current: number? = nil
local cycleAt = 0
local told: { [string]: boolean } = {}

local function once(key: string, message: string)
    if told[key] then
        return
    end
    told[key] = true
    vise.log("nineball_hud: " .. message)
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

local function readBox(address: number): buffer?
    local ok, b = pcall(vise.memory.read, address, SIZE)
    if not ok or b == nil then
        return nil
    end
    local data = b :: buffer
    if buffer.readstring(data, 0, 8) ~= "NINEBALL" or buffer.readu32(data, 8) ~= 1 then
        return nil
    end
    return data
end

local function hintBox(title: string, text: string, seconds: number): boolean
    if not vise.native.available() then
        return false
    end
    local function buf(words: string): buffer
        local b = buffer.create(#words + 1)
        buffer.writestring(b, 0, words)
        return b
    end
    local ok, id = pcall(vise.native.call, "VISE::_SHOW_HINT", "buf,buf,f32,u32,u32,u32,u32->i32", buf(title), buf(text), seconds, 0, 0, 0, 0)
    return ok and type(id) == "number" and id ~= 0
end

local function show(kind: string, title: string, text: string, seconds: number)
    local g: any = (vise :: any).gameui
    local line = if title ~= "" then title .. ": " .. text else text
    if type(g) == "table" and type(g.notice) == "function" and type(g.available) == "function" and g.available() then
        if current ~= nil and type(g.cancel) == "function" then
            pcall(g.cancel, current)
            current = nil
        end
        local use = kind
        if kind == "cycle" then
            cycleAt = cycleAt % #KINDS + 1
            use = KINDS[cycleAt]
            line = "[" .. use .. "] " .. line
        end
        local ok, id, why = pcall(g.notice, use, "", line, nil, seconds)
        if ok and type(id) == "number" then
            current = id
            vise.log(string.format("nineball_hud: shown as %s (notice %d): %s", use, id, line))
            return
        end
        once("refused_" .. use, string.format("the game's %s notice was refused (%s): the hint box shows the calls", use, tostring(if ok then why else id)))
    else
        once("nogameui", "vise.gameui is not available in this VISE: the hint box shows the calls")
    end
    if not hintBox(title ~= "" and title or "POOL", text, seconds) then
        once("nohint", "the hint box could not be shown either")
    end
end

vise.on_tick(function(dt: number)
    if box == nil then
        lookIn -= dt
        if lookIn > 0 then
            return
        end
        lookIn = 2.0
        for _, address in CANDIDATES do
            local b = readBox(address)
            if b ~= nil then
                box = address
                boxPid = buffer.readu32(b, 20)
                -- what is there already is old news
                lastSeq = buffer.readu32(b, 12)
                vise.log(string.format("nineball_hud: NineBall's mailbox found at 0x%X; calls are shown as the game's notices", address))
                break
            end
        end
        return
    end
    local b = readBox(box :: number)
    if b == nil then
        -- the plugin went away (or never comes back): look again from time to time
        box = nil
        lookIn = 2.0
        return
    end
    local pid = buffer.readu32(b, 20)
    if pid ~= boxPid then
        boxPid = pid
        lastSeq = -1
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
        kind = "tip"
    end
    show(kind, cstr(b, 40, 32), cstr(b, 72, 180), seconds)
end)

vise.on_unload(function(_reason: string)
    local g: any = (vise :: any).gameui
    if current ~= nil and type(g) == "table" and type(g.cancel) == "function" then
        pcall(g.cancel, current)
    end
end)
