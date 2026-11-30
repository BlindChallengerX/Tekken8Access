--[[
  tutorial.lua - Arcade Quest battle tutorials (Max's menu: Run Tutorial,
  and the lessons of the Arcade Quest campaign).

  A tutorial is a practice fight with Max talking. Mapped 2026-11-30 in
  "[Action] Tell me again about the basic controls!":
    WBP_UI_TAM_TutorialTelop_C  title card: tb_title "TEKKEN 8 Battle Tutorial",
                                TB_text "Basic Controls / Rules", TB_icon (key
                                picture) + TB_Guide "OK". OnIn when it shows.
    WBP_UI_TAM_Task_C           the task: OnSetTaskText(index, text id) once,
                                OnSetNumText(index, "3/20") EVERY FRAME,
                                OnClear(index) when done, OnOut when it goes.
    WBP_UI_TAM_Demo_C           "DEMO PLAY": OnAnimIn / OnAnimOut.
    WBP_UI_Practice_S2_C        the command to input sits on the practice
                                HUD's command line (.WBP_UI_CommandList_Button
                                TB_name / TB_Command). SetCommandListButtonNameText
                                fires once per command; ...CommandText fires twice a
                                frame (dim / lit icons), so it is not hooked.
                                SetVisibilityCommandListButton(false) = gone.
    WBP_UI_TAM_Talk_C           Max's lines: OnSetTextId(text id).
    WBP_UI_TAM_BuddyMemo_C      a memo of moves (OnSetNameTextItem /
                                OnSetCommandTextItem (index, text)); not yet
                                seen in game, read the same way.
    WBP_UI_TAM_GREAT_C          "GREAT" after a task step (Max speaks too).
  None of these classes is loaded before the first tutorial, and the mod
  never searches for new screens in a fight, so tam.lua loads them when
  Arcade Quest starts (Tutorial.PRELOAD) and the hooks register then.

  Speech: Max's lines interrupt; the task is said with its count when it
  appears ("Task: Land an attack, 0 of 20"); each count step plays a
  rising note (combo challenge "step" tones, higher as the task nears its
  end), the last one the "clear" chime. Counts of 5 or fewer are also
  spoken. The command: "Demo. Directional input command: f+4." while the
  demo plays, "Your turn: f+4." when it ends. The demo loops until the
  player presses 3 (A / J): "A button when ready." F5 = task + command,
  F7 = the command again. Heat lessons put the command on the combo
  challenge panel instead ("Challenge 2: During Heat LB (or 2+3)").
]]
local Out = require("out")
local UI  = require("lib/ui")

local Tutorial = {}
local safe = UI.safe

local task = { text = nil, num = nil, done = 0, total = 0, t = -10 }
local cmd = { name = nil, text = nil, t = -10 }
local demo_on = false
local seen = false          -- a tutorial screen showed in this fight (normal
                            -- Practice uses the same command line: stays quiet)
local memo = { names = {}, cmds = {}, pending = false }

local function self_of(ctx) return safe(function() return ctx:get() end) end
local function arg(p)
    local v = safe(function() return p:get() end)
    if type(v) == "userdata" then v = safe(function() return v:ToString() end) end
    return v
end
local function text_arg(p)
    local v = arg(p)
    if type(v) ~= "string" or v == "" then return nil end
    if v:find("^TEXT_") then v = UI.loc(v) end
    return UI.clean(v)
end
local function defer(fn, d)
    local M = package.loaded["menus"]
    if M then M.defer(fn, d) else fn() end
end
-- the demo loops until the player presses 3 (A on a pad, J on the keyboard)
local function demo_hint()
    local Pad = require("lib/pad")
    return " " .. (Pad.style == "keyboard" and "J key" or Pad.tekken(3)) .. " when ready."
end
local function demo_say(line)
    if demo_on then Out.queue("Demo. " .. line .. demo_hint()) else Out.queue(line) end
end
local function fighting()
    local F = package.loaded["fight"]
    return F and F.active and F.active()
end

function Tutorial.active() return task.text ~= nil or cmd.text ~= nil end

-- "3/20" -> 3, 20
local function parse_num(s)
    local a, b = tostring(s or ""):match("(%d+)%s*/%s*(%d+)")
    return tonumber(a), tonumber(b)
end

local function count_words(n, total) return n .. " of " .. total end

local function task_line()
    if not task.text then return nil end
    local t = "Task: " .. task.text:gsub("[.!]$", "")
    if task.total > 0 then t = t .. ", " .. count_words(task.done, task.total) end
    return t
end

local function cmd_line()
    if not cmd.text then return nil end
    return (cmd.name and (cmd.name .. ": ") or "") .. cmd.text
end

-- F7 repeats it through Menus.repeat_move
local published = nil
local function publish_cmd()
    local M = package.loaded["menus"]
    if M and cmd.text then
        published = { name = cmd.name or "Command", cmd = cmd.text, note = "", dmg = "" }
        M.current_move = published
    end
end
local function forget_cmd()
    cmd.name, cmd.text = nil, nil
    local M = package.loaded["menus"]
    if M and published and M.current_move == published then M.current_move = nil end
    published = nil
end

-- ---------------------------------------------------------------- title card
local function on_telop_in(ctx)
    seen = true
    local w = self_of(ctx)
    defer(function()
        if not UI.valid(w) then return end
        -- TB_icon is not a variable of the widget: read the texts by name off the tree
        local by = {}
        for _, e in ipairs(UI.collect(w)) do by[e.name] = by[e.name] or e.text end
        local function txt(n) return UI.clean(by[n] or "") end
        local parts = {}
        for _, n in ipairs({ "tb_title", "TB_text" }) do
            local t = txt(n)
            if t and t ~= "" then parts[#parts + 1] = t end
        end
        local key, guide = txt("TB_icon"), txt("TB_Guide")
        if guide and guide ~= "" then parts[#parts + 1] = ((key and key ~= "") and (key .. ": ") or "") .. guide end
        if #parts > 0 then Out.say(table.concat(parts, ". "), true) end
    end, 0.1)
end

-- ---------------------------------------------------------------- task
local function on_task_text(ctx, index, text)
    local t = text_arg(text)
    if not t then return end
    seen = true
    -- the count (OnSetNumText "0/20") comes just before the text, in the
    -- same frame, and is not sent again until it changes: keep it
    task.text, task.t = t, os.clock()
    defer(function()
        local l = task_line()
        if l then Out.queue(l) end
    end, 0.15)
end

local function on_task_num(ctx, index, num)
    local s = arg(num)
    if s == task.num then return end            -- fires every frame
    task.num = s
    local n, total = parse_num(s)
    if not n then return end
    local before = task.done
    task.done, task.total = n, total
    if os.clock() - task.t < 0.15 then return end  -- first value: said with the task
    if n > before and n < total then
        local k = math.max(1, math.min(12, math.floor(n * 11 / math.max(total, 1)) + 1))
        Out.tone("step" .. k)
        -- Max praises the step in the same frame: after his line, not cut by it
        if total <= 5 then defer(function() Out.queue(count_words(n, total)) end, 0.25) end
    end
end

local function on_task_clear()
    Out.tone("clear")
    if task.total > 0 then task.done = task.total end
end

local function on_task_out()
    task.text, task.num, task.done, task.total = nil, nil, 0, 0
end

-- ---------------------------------------------------------------- command
local function read_cmd(w)
    local b = safe(function() return w.WBP_UI_CommandList_Button end)
    if not UI.valid(b) then return nil end
    local name = UI.clean(UI.text_of(safe(function() return b.TB_name end)) or "")
    local c = UI.clean(UI.text_of(safe(function() return b.TB_Command end)) or "")
    if not c or c == "" then return nil end
    return (name ~= "" and name or nil), c
end

local function on_cmd_name(ctx)
    if not seen then return end
    local w = self_of(ctx)
    defer(function()
        if not UI.valid(w) then return end
        local name, c = read_cmd(w)
        if not c then return end
        local same = (c == cmd.text and name == cmd.name and os.clock() - cmd.t < 20)
        cmd.name, cmd.text, cmd.t = name, c, os.clock()
        publish_cmd()
        if same then return end                  -- shown again (demo loop)
        demo_say(cmd_line() .. ".")
    end, 0.05)
end

local function on_cmd_visible(ctx, shown)
    if arg(shown) == false then forget_cmd() end
end

-- ---------------------------------------------------------------- challenge panel
-- Heat lessons show the combo challenge panel instead (Practice_S2
-- .WBP_UI_Practice_ComboChallenge: TB_Challenge "Challenge 2", rows
-- TB_Command_ON). AddComboChallengeCommand fires once per step with raw text
-- ("During Heat {gui_bank0_heat} (or {cmd_25})"); the panel holds it with the
-- button pictures of the device in use (kbd_024 / btn_RB), so the panel is read.
-- Normal Combo Challenges use the same calls: only in a tutorial (seen).
local ch_pending = false
local function read_challenge(w)
    ch_pending = false
    local p = UI.valid(w) and safe(function() return w.WBP_UI_Practice_ComboChallenge end)
    if not UI.valid(p) then return end
    local name, steps, have = nil, {}, {}
    for _, e in ipairs(UI.collect(p)) do
        if e.name == "TB_Challenge" and not name then name = UI.clean(e.text)
        elseif e.name == "TB_Command_ON" then
            local c = UI.clean(e.text)
            if c and c ~= "" and not have[c] then have[c] = true; steps[#steps + 1] = c end
        end
    end
    if #steps == 0 then return end
    local c = table.concat(steps, ", then ")
    if c == cmd.text and name == cmd.name and os.clock() - cmd.t < 20 then return end
    cmd.name, cmd.text, cmd.t = name, c, os.clock()
    publish_cmd()
    demo_say(cmd_line() .. ".")
end
local function on_challenge_add(ctx)
    if not seen or ch_pending then return end
    ch_pending = true
    local w = self_of(ctx)
    defer(function() read_challenge(w) end, 0.1)
end
local function on_challenge_clear() if seen then forget_cmd() end end

-- ---------------------------------------------------------------- demo
local function on_demo_in()
    seen = true
    demo_on = true
    -- the command usually comes in the same frame (said with "Demo." then)
    defer(function() if demo_on and not cmd.text then Out.queue("Demo." .. demo_hint()) end end, 0.2)
end

local function on_demo_out()
    demo_on = false
    -- Max's "Try inputting this command!" interrupts in the same frame: after it
    if cmd.text then
        local c = cmd.text
        defer(function() if not demo_on and cmd.text == c then Out.queue("Your turn: " .. c .. ".") end end, 0.3)
    end
end

-- ---------------------------------------------------------------- Max
-- Outside fights tam.lua reads this window by polling (with the speaker's
-- name); in the tutorial fight tam.lua is idle, so the hook speaks.
local last_talk, last_talk_t = nil, -10
local function on_talk(ctx, id)
    local TAM = package.loaded["tam"]
    if TAM and TAM.active() and not fighting() then return end
    local t = text_arg(id)
    if not t then return end
    seen = true
    -- Max repeats his hint ("Just hold b until...") every 2 s while you try
    if t == last_talk and os.clock() - last_talk_t < 8 then return end
    last_talk, last_talk_t = t, os.clock()
    Out.say(t, true)
end

-- ---------------------------------------------------------------- memo
local function memo_flush()
    memo.pending = false
    local parts = {}
    for i = 0, 15 do
        local n, c = memo.names[i], memo.cmds[i]
        if n or c then parts[#parts + 1] = (n or "") .. ((n and c) and ": " or "") .. (c or "") end
    end
    memo.names, memo.cmds = {}, {}
    if #parts > 0 then Out.queue("Memo. " .. table.concat(parts, ". ")) end
end
local function memo_item(field)
    return function(ctx, index, text)
        local i = tonumber(arg(index))
        local t = text_arg(text)
        Out.log("tutorial memo " .. field .. " " .. tostring(i) .. " " .. tostring(t))
        if not i or not t then return end
        memo[field][i] = t
        if not memo.pending then memo.pending = true; defer(memo_flush, 0.3) end
    end
end

-- ---------------------------------------------------------------- F5
function Tutorial.status()
    if not Tutorial.active() or not fighting() then return false end
    local parts = {}
    local l = task_line()
    if l then parts[#parts + 1] = l end
    local c = cmd_line()
    if c then parts[#parts + 1] = "Command: " .. c end
    Out.say(table.concat(parts, ". "), true)
    return true
end

-- fight over (back to the arcade, Quit): forget everything
function Tutorial.reset()
    task.text, task.num, task.done, task.total = nil, nil, 0, 0
    forget_cmd()
    demo_on = false
    seen = false
end

local T = "/Game/UI/Widget/TAM/"
local PS2 = "/Game/UI/Widget/Practice/S2/WBP_UI_Practice_S2.WBP_UI_Practice_S2_C:"
local function C(n) return T .. n .. "." .. n .. "_C:" end
Tutorial.HOOKS = {
    { C("WBP_UI_TAM_TutorialTelop") .. "OnIn", on_telop_in },
    { C("WBP_UI_TAM_Task") .. "OnSetTaskText", on_task_text },
    { C("WBP_UI_TAM_Task") .. "OnSetNumText", on_task_num },
    { C("WBP_UI_TAM_Task") .. "OnClear", on_task_clear },
    { C("WBP_UI_TAM_Task") .. "OnOut", on_task_out },
    { C("WBP_UI_TAM_Demo") .. "OnAnimIn", on_demo_in },
    { C("WBP_UI_TAM_Demo") .. "OnAnimOut", on_demo_out },
    { C("WBP_UI_TAM_Talk") .. "OnSetTextId", on_talk },
    { C("WBP_UI_TAM_BuddyMemo") .. "OnSetNameTextItem", memo_item("names") },
    { C("WBP_UI_TAM_BuddyMemo") .. "OnSetCommandTextItem", memo_item("cmds") },
    { PS2 .. "SetCommandListButtonNameText", on_cmd_name },
    { PS2 .. "SetVisibilityCommandListButton", on_cmd_visible },
    { PS2 .. "AddComboChallengeCommand", on_challenge_add },
    { PS2 .. "ClearComboChallengeCommand", on_challenge_clear },
}
-- loaded when Arcade Quest starts (tam.lua)
Tutorial.PRELOAD = {
    T .. "WBP_UI_TAM_TutorialTelop", T .. "WBP_UI_TAM_Task", T .. "WBP_UI_TAM_TaskList",
    T .. "WBP_UI_TAM_Demo", T .. "WBP_UI_TAM_Talk", T .. "WBP_UI_TAM_BuddyMemo",
    "/Game/UI/Widget/Practice/S2/WBP_UI_Practice_S2",
}
-- the generic screen scan must not hook these too (double speech)
Tutorial.OWN_CLASSES = { WBP_UI_TAM_TutorialTelop_C = true, WBP_UI_TAM_Task_C = true, WBP_UI_TAM_TaskList_C = true,
                         WBP_UI_TAM_Demo_C = true, WBP_UI_TAM_Talk_C = true, WBP_UI_TAM_BuddyMemo_C = true }

return Tutorial
