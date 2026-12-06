// Port of the Lua mod's menus.lua (see the Lua file for how each screen was mapped).
#include "menus.h"
#include "text.h"

#include <algorithm>
#include <cmath>
#include <set>

namespace t8 {
namespace {
using text::clean;
using text::contains;
using text::starts_with;

// Fighter and stage ids (data.lua, read off the select screens on 2026-10-16, game ver. 3.02.02).
std::string fighter(std::int64_t id)
{
    static const std::map<std::int64_t, const char*> names = {
        {0, "Paul"}, {1, "Law"}, {2, "King"}, {3, "Yoshimitsu"}, {4, "Hwoarang"}, {5, "Xiaoyu"},
        {6, "Jin"}, {7, "Bryan"}, {8, "Kazuya"}, {9, "Steve"}, {10, "Jack-8"}, {11, "Asuka"},
        {12, "Devil Jin"}, {13, "Feng"}, {14, "Lili"}, {15, "Dragunov"}, {16, "Leo"}, {17, "Lars"},
        {18, "Alisa"}, {19, "Claudio"}, {20, "Shaheen"}, {21, "Nina"}, {22, "Lee"}, {23, "Kuma"},
        {24, "Panda"}, {25, "Zafina"}, {26, "Leroy"}, {27, "Jun"}, {28, "Reina"}, {29, "Azucena"},
        {30, "Victor"}, {31, "Raven"}, {33, "Eddy"}, {34, "Lidia"}, {35, "Heihachi"}, {36, "Clive"},
        {37, "Anna"}, {38, "Fahkumram"}, {39, "Armor King"}, {40, "Miary Zo"}, {41, "Kunimitsu"},
        {42, "Bob"}};
    const auto found = names.find(id);
    return found != names.end() ? found->second : "fighter " + std::to_string(id);
}

std::string stage(std::int64_t id)
{
    static const std::map<std::int64_t, const char*> names = {
        {0, "Arena"}, {1, "Arena, Underground"}, {4, "Urban Square, Evening"}, {7, "Yakushima"},
        {9, "Coliseum of Fate"}, {11, "Rebel Hangar"}, {13, "Fallen Destiny"},
        {21, "Descent into Subconscious"}, {23, "Sanctum"}, {25, "Into the Stratosphere"},
        {27, "Ortiz Farm"}, {28, "Celebration on the Seine"}, {29, "Secluded Training Ground"},
        {30, "Elegant Palace"}, {31, "Midnight Siege"}, {33, "Seaside Resort"}, {34, "Genmaji Temple"},
        {45, "Phoenix Gate"}, {46, "Pac-Pixels"}, {47, "Baobab Horizon"}};
    const auto found = names.find(id);
    return found != names.end() ? found->second : "stage " + std::to_string(id);
}

// "(or <keyboard key picture>)" after a pad input: the keyboard alternative, not readable
std::string drop_keyboard_alternative(std::string raw)
{
    for (std::size_t at = raw.find("(or"); at != raw.npos; at = raw.find("(or", at + 1)) {
        auto p = at + 3;
        while (p < raw.size() && raw[p] == ' ') ++p;
        if (raw.compare(p, 13, "<img id=\"kbd_") != 0) continue;
        const auto close = raw.find("/>", p);
        if (close == raw.npos) break;
        auto q = close + 2;
        while (q < raw.size() && raw[q] == ' ') ++q;
        if (q < raw.size() && raw[q] == ')') raw.erase(at, q + 1 - at);
    }
    return raw;
}

std::string join(const std::vector<std::string>& parts, std::string_view separator)
{
    std::string out;
    for (const auto& part : parts) {
        if (part.empty()) continue;
        if (!out.empty()) out += separator;
        out += part;
    }
    return out;
}

bool is_one_of(std::string_view value, std::initializer_list<std::string_view> list)
{
    return std::find(list.begin(), list.end(), value) != list.end();
}
}

// ---------------------------------------------------------------- dispatch
Handler Menus::choose(std::string_view cls, std::string_view fn, bool widget_class)
{
    if (auto h = choose_menus(cls, fn)) return h;
    if (auto h = choose_options(cls, fn)) return h;
    if (auto h = choose_news(cls, fn)) return h;
    if (widget_class) return choose_generic(cls, fn);
    return {};
}

Handler Menus::choose_menus(std::string_view cls, std::string_view fn)
{
    if (cls == "WBP_UI_CharSelect_C") {
        if (fn == "OnSetCurrentName") return [this](Call& c) { on_name(c); };
        if (fn == "OnSetCurrentFighterInfo") return [this](Call& c) { on_info(c); };
        if (fn == "OnDecided1P" || fn == "OnDecided2P") return [this](Call&) { on_decided(); };
    }
    if (cls == "WBP_UI_StageSelect_C" && fn == "_SetSelectedStageID") return [this](Call& c) { on_stage(c); };
    if (cls == "WBP_UI_SideSelect_C") {
        // the side chosen here decides which fighter the beacon treats as "me"
        if (fn == "OnSelectLeftSide") return [this](Call&) { r_.touch(); side_ = 0; r_.out.say("Left side"); };
        if (fn == "OnSelectRightSide") return [this](Call&) { r_.touch(); side_ = 1; r_.out.say("Right side"); };
        // it opens silently: no side event until the cursor moves
        if (fn == "FrameIn") return [this](Call&) { r_.touch(); r_.out.say("Choose play side: left or right.", true); };
    }
    if (cls == "WBP_UI_MainMenu_Menu_List_C" && fn == "play_hover")
        return [this](Call& c) {
            side_.reset();
            main_row_ = r_.w.member_text(c.self, "TB_title_ON");
            generic_hover(c.self);
        };
    if (cls == "WBP_UI_Pause_MenuButton_C" && fn == "Select") return [this](Call& c) { generic_hover(c.self); };
    if (cls == "WBP_UI_TB_BallSlot_C") {
        if (fn == "OnCursorMoveUMG") return [this](Call& c) { ball_slot_cursor(c); };
        // arrives in the same frame as the cursor event, before the name is read
        if (fn == "OnSetInfoUMG") return [this](Call& c) { ball_info_ = c.text_arg(0).value_or(""); };
    }
    if (cls == "WBP_UI_TB_DamageSet_C" && fn == "OnCursorMoveUMG") return [this](Call&) { damage_cursor(); };
    if (cls == "WBP_UI_DifficultySelect_MenuButton_C" && fn == "Select") return [this](Call& c) { generic_hover(c.self); };
    if (cls == "WBP_UI_Story_ChapterSelect_C" && fn == "SetChapterTitleText") return [this](Call& c) { on_chapter(c.self); };
    if (cls == "WBP_UI_Story_CharaEpisode_C") {
        // SetBgInfo(_, name, style, origin, height, weight) comes just before SelectEpisode(index)
        if (fn == "SetBgInfo")
            return [this](Call& c) {
                std::vector<std::string> parts;
                for (std::size_t i = 1; i <= 5; ++i) parts.push_back(c.text_arg(i).value_or(""));
                episode_info_ = join(parts, ", ");
            };
        if (fn == "SelectEpisode") return [this](Call& c) { on_episode_select(c); };
    }
    // dialogs: read the whole dialog when it opens
    if ((is_one_of(cls, {"WBP_UI_Dialog_C", "WBP_UI_Dialog_Menu_C", "WBP_UI_Dialog_LR_Menu_C"}) && fn == "PlayAnimIn") ||
        (cls == "WBP_UI_Dialog_LR_C" && fn == "OpenDialog"))
        return [this](Call& c) { read_dialog(c.self); };
    // dialog buttons (Yes / No / OK); the LR variant inherits Select
    if (cls == "WBP_UI_Dialog_TextButton_C" && fn == "Select") return [this](Call& c) { generic_hover(c.self); };
    if (cls == "WBP_UI_Result_S3_C") {
        if (fn == "OnSetFighterName")
            return [this](Call& c) {
                auto n = c.text_arg(0).value_or("");
                // names come in capitals ("KING"): say them as names
                if (text::all_upper(n)) n = text::title_case(n);
                result_.winner = n;
            };
        if (fn == "OnPlayAnimIn")
            return [this](Call&) {
                result_.have_rows = false;
                result_.t = now();
                r_.touch();
                r_.out.say(result_.winner.empty() ? "Result." : result_.winner + " wins.", true);
            };
        if (fn == "OnSetSelectMenuCursor") return [this](Call& c) { result_cursor(c); };
    }
    // the information bar explains the highlighted item
    if (cls == "WBP_UI_InformationBar_C" && fn == "OnSetMessage") return [this](Call& c) { info_bar(c.self); };
    if (cls == "WBP_UI_PracticeMenu_C") {
        for (int layer = 1; layer <= 4; ++layer)
            if (fn == "SetCursorButton" + std::to_string(layer))
                return [this, layer](Call& c) { practice_cursor(layer, c); };
    }
    if (cls == "WBP_UI_CommandList_C" && fn == "SetCursorIndex") return [this](Call& c) { on_movelist_cursor(c); };
    if (cls == "WBP_UI_CounterPractice_C") {
        if (fn == "SetCurrentTab") return [this](Call& c) { cp_hook("left", c); };
        if (fn == "SetCursorIndex") return [this](Call& c) { cp_hook("right", c); };
        if (fn == "SetActiveLayer") return [this](Call& c) { cp_hook("layer", c); };
    }
    if (cls == "WBP_UI_ComboChallenge_C") {
        if (fn == "SetCursorIndex") return [this](Call& c) { on_combo_cursor(c); };
        if (fn == "PlayAnimDecide") return [this](Call&) { on_combo_decide(); };
    }
    return {};
}

// Any widget class with a typical hover function gets the generic reader, as the Lua mod's
// scan_classes did. Classes with their own readers above, the screens other modules own, and
// banners / whole menu tables (they animate on every move without being the cursor) are left out.
Handler Menus::choose_generic(std::string_view cls, std::string_view fn)
{
    static const std::set<std::string, std::less<>> own = {
        // story.lua, options.lua, news.lua, tutorial.lua
        "WBP_UI_Story_TwoChoices_C", "WBP_UI_Story_TwoChoices_SelectItem_C", "WBP_UI_HelpDialog_C",
        "WBP_UI_Story_STE_C", "WBP_UI_Story_STE_Menu_C",
        "WBP_UI_OP_List_Button_C", "WBP_UI_OP_Setting_Button_C", "WBP_UI_OP_ButtonMapping_Menu_Button_C",
        "WBP_UI_OP_ButtonMapping_Button_C", "WBP_UI_OP_ButtonMapping_Button2_C",
        "WBP_UI_OP_CS_Menu_Btn_Editable_C", "WBP_UI_OP_CS_Menu_Btn_Command_C",
        "WBP_UI_OP_CS_Menu_Btn_Move_C", "WBP_UI_OP_CS_Menu_Btn_Asist_C",
        "WBP_UI_News_C", "WBP_UI_News_Banner_C", "WBP_UI_News_Tab_Item_C", "WBP_UI_News_Tab_C",
        "WBP_UI_News_Content_C", "WBP_UI_News_ContentButton_C", "WBP_UI_News_Log_C",
        "WBP_UI_News_Log_List_C", "WBP_UI_Notice_C",
        "WBP_UI_TAM_TutorialTelop_C", "WBP_UI_TAM_Task_C", "WBP_UI_TAM_TaskList_C", "WBP_UI_TAM_Demo_C",
        "WBP_UI_TAM_Talk_C", "WBP_UI_TAM_BuddyMemo_C",
        // classes with their own readers (DYN in menus.lua)
        "WBP_UI_PracticeMenu_C", "WBP_UI_CommandList_C", "WBP_UI_CounterPractice_C", "WBP_UI_ComboChallenge_C",
        "WBP_UI_MainMenu_Menu_List_C"};
    if (own.contains(cls) || contains(cls, "BlackPen") || contains(cls, "Banner") || contains(cls, "Menu_Table"))
        return {};
    const bool hover = is_one_of(fn, {"play_hover", "PlayAnimHover", "PlayHover", "OnHover", "PlayAnimSelect",
                                      "PlayAnimFocus", "play_focus"}) ||
                       (fn == "Select" && contains(cls, "Button"));
    if (hover) return [this](Call& c) { generic_hover(c.self); };
    const bool dialog = contains(cls, "Dialog") && !contains(cls, "Button");
    if (dialog && is_one_of(fn, {"PlayAnimIn", "OpenDialog", "Open"})) return [this](Call& c) { read_dialog(c.self); };
    // functions handed the text they display (Arcade Quest talk, tutorial captions)
    if (is_one_of(fn, {"OnSetTextId", "OnSetTelopTextId", "OnSetTitleTextId", "OnSetInfoUMG"})) {
        const auto label = std::string(cls) + ":" + std::string(fn);
        return [this, label](Call& c) { speak_args(label, true, c); };
    }
    // cursor events with number arguments: logged, to map them
    if (is_one_of(fn, {"OnCursorMoveUMG", "CallSelectSlotCallback"})) {
        const auto label = std::string(cls) + ":" + std::string(fn);
        return [this, label](Call& c) { speak_args(label, false, c); };
    }
    return {};
}

// ---------------------------------------------------------------- generic
void Menus::generic_hover(ObjectRef w)
{
    if (!r_.e.live(w)) return;
    // a Practice sub-screen (Throw Escape / Punishment Training) is open over the pause menu:
    // its row replays its hover when the sub-screen changes columns; not a move of the user's
    if (subscreen_open() && contains(r_.e.class_name(w), "PracticeMenu_Button")) return;
    cp_.addr.clear();  // back on a menu: the next sub-screen open says its title
    const auto t = r_.w.read(w);
    if (t.empty() || (t == generic_last_ && now() - r_.last_menu_t < 0.15)) return;
    generic_last_ = t;
    generic_t_ = now();
    r_.touch();
    r_.out.say(t);
}

void Menus::info_bar(ObjectRef w)
{
    r_.last_menu_t = now();
    const auto t = r_.w.read(w);
    if (!t.empty()) r_.out.help(t);
    r_.defer([this] { practice_fallback(); }, 0.12);  // the highlight flag updates a little later
}

// ---------------------------------------------------------------- char select
void Menus::on_name(Call& c)
{
    const auto id = c.int_arg(1);
    if (!id) return;
    const auto t = now();
    if (t - cs_.decided_t < 0.4) return;  // right after a pick the game re-sends both sides' names
    r_.touch();
    const auto name = fighter(*id);
    cs_.name_t = t;
    cs_.name = name;
    // the cursor on the other side (practice/versus opponent) is marked
    const auto is_left = c.bool_arg(0);
    const bool mine_left = side_ != 1;
    if (is_left && *is_left != mine_left) r_.out.say("Opponent: " + name);
    else r_.out.say(name);
}

void Menus::on_info(Call& c)
{
    if (now() - cs_.name_t > 0.3) return;  // only right after a cursor move
    std::vector<std::string> parts;
    for (const char* key : {"style", "Origin", "Height", "Weight"}) {
        auto v = c.struct_text(1, key).value_or("");
        if (!v.empty() && v != "Unknown" && v != "99") parts.push_back(v);
    }
    if (!parts.empty()) r_.out.help(join(parts, ", "));
}

void Menus::on_decided()
{
    r_.touch();
    if (cs_.name.empty()) return;
    r_.out.say(cs_.name + " selected");
    cs_.decided = cs_.name;
    cs_.decided_t = now();
}

// fires every frame, and on Random it cycles through preview ids: speak only on a change
void Menus::on_stage(Call& c)
{
    const auto id = c.int_arg(0);
    if (!id) return;
    const auto random = r_.e.object_field(c.self, "WBP_UI_StageSelect_RandomBG");
    const auto name = random && r_.w.visible(random) ? std::string("Random") : stage(*id);
    if (name == stage_last_) return;
    stage_last_ = name;
    r_.touch();
    r_.out.say(name);
}

// ---------------------------------------------------------------- practice / pause menu
ObjectRef Menus::practice_list(ObjectRef m, int column)
{
    switch (column) {
    case 1: return r_.e.object_field(m, "ListView_1");
    case 2: return r_.e.object_field(m, "ListView_2");
    case 3: {
        const auto sub = r_.e.object_field(m, "WBP_UI_PracticeMenu_Menu_3");
        return sub ? r_.e.object_field(sub, "ListView_3") : ObjectRef{};
    }
    case 4: return r_.e.object_field(m, "ListView_4");
    default: return {};
    }
}

// the item's own text ids, for rows whose widget is not built yet
std::string Menus::item_text(ObjectRef lv, int index)
{
    const auto item = r_.w.list_item(lv, index);
    if (!item) return {};
    std::vector<std::string> parts;
    for (const char* key : {"Text", "text2"})
        if (auto s = r_.w.string_field(item, key)) parts.push_back(clean(*s));
    return join(parts, ", ");
}

void Menus::read_practice_row(ObjectRef m, int column, int index)
{
    const auto lv = practice_list(m, column);
    const auto item = lv ? r_.w.list_item(lv, index) : ObjectRef{};
    const auto row = item ? r_.e.object_field(item, "Widget") : ObjectRef{};
    auto t = row ? r_.w.read(row, [](const std::string& n, const std::string&) {
        return contains(n, "TB_Rate") || contains(n, "TB_Button") || contains(n, "_OFF");
    }) : std::string{};
    if (t.empty()) t = item_text(lv, index);
    if (t.empty()) return;
    r_.touch();
    row_t_ = now();
    r_.out.say(t);
}

// Every column's cursor is re-sent on each move (and the next column's as a preview): the
// calls of one tick are collected and only the column whose index changed is spoken.
void Menus::practice_flush()
{
    auto batch = std::move(pm_batch_);
    pm_batch_.clear();
    pm_batch_open_ = false;
    if (batch.empty() || !r_.e.live(pm_menu_)) return;
    const bool opened = now() - pm_t_ > 2;
    pm_t_ = now();
    int pick = 0;
    if (batch.contains(1) && (opened || batch[1] != pm_last_[1])) pick = 1;
    else {
        for (const int l : {3, 4, 2})
            if (batch.contains(l) && (!pm_last_.contains(l) || batch[l] != pm_last_[l])) { pick = l; break; }
    }
    for (const auto& [l, i] : batch) pm_last_[l] = i;
    if (pick) read_practice_row(pm_menu_, pick, batch[pick]);
}

void Menus::practice_cursor(int layer, Call& c)
{
    const auto i = c.int_arg(0);
    if (!c.self || !i) return;
    practice_menu_ = c.self;
    if (subscreen_open()) return;  // Throw Escape / Punishment Training open over it
    if (!pm_batch_open_) {
        pm_batch_open_ = true;
        r_.defer([this] { practice_flush(); });
    }
    pm_batch_[layer] = static_cast<int>(*i);
    pm_menu_ = c.self;
}

// Enter and Esc between columns do not always move a cursor: when the help line changes and
// no row was spoken, read the focused column's row (is_active marks the open column's parent).
void Menus::practice_fallback()
{
    if (now() - row_t_ < 0.4) return;
    const auto m = practice_menu_;
    if (!r_.e.live(m) || !r_.w.shown(m) || subscreen_open()) return;
    const auto any_active = [this](ObjectRef lv) {
        const int n = r_.w.list_count(lv);
        for (int i = 0; i < n; ++i) {
            const auto item = r_.w.list_item(lv, i);
            const auto widget = item ? r_.e.object_field(item, "Widget") : ObjectRef{};
            if (widget && r_.w.bool_field(widget, "is_active").value_or(false)) return true;
        }
        return false;
    };
    if (any_active(r_.e.object_field(m, "ListView_2"))) return;
    const int col = any_active(r_.e.object_field(m, "ListView_1")) ? 2 : 1;
    if (pm_last_.contains(col)) read_practice_row(m, col, pm_last_[col]);
}

// ---------------------------------------------------------------- move list
void Menus::on_movelist_cursor(Call& c)
{
    const auto i = c.int_arg(0);
    if (!c.self || !i) return;
    const auto win = r_.e.object_field(c.self, "WBP_UI_CommandList_Win");
    const auto lv = win ? r_.e.object_field(win, "ListView_1") : ObjectRef{};
    if (!lv) return;
    const auto it = r_.w.list_item(lv, static_cast<int>(*i));
    const int count = r_.w.list_count(lv);
    if (!it) return;
    r_.touch();
    const auto raw = [&](const char* field) { return r_.w.string_field(it, field, false).value_or(""); };
    const bool raw_name = r_.w.bool_field(it, "isRawNameText").value_or(false);
    const auto name = clean(raw_name ? raw("nameText") : r_.w.loc(raw("nameText")));
    const auto cmd = clean(r_.w.loc(raw("commandText")));
    const auto note = clean(r_.w.loc(raw("noteText")));
    auto dmg = raw("damageText");
    if (!dmg.empty()) {
        const auto localised = clean(r_.w.loc(dmg));
        if (!localised.empty()) dmg = localised;
    }
    std::string spoken;
    if (r_.w.bool_field(it, "isHeading").value_or(false)) {
        spoken = name + ", heading";
    } else {
        const auto no = r_.w.int_field(it, "no").value_or(0);
        const bool numbered = !name.empty() && std::isdigit(static_cast<unsigned char>(name[0])) &&
                              name.find('.') != name.npos && name.find('.') < 4;
        spoken = (no > 0 && !numbered ? std::to_string(no) + ". " : "") + name;
        if (!cmd.empty()) spoken += ". " + cmd;
    }
    if (count != ml_.count) {
        if (ml_.count >= 0) spoken = std::to_string(count) + " moves. " + spoken;
        ml_.count = count;
    }
    r_.out.say(spoken);
    const auto extra = join({note, dmg}, ". ");
    if (!extra.empty()) r_.out.help(extra);
    current_move_ = Move{name, cmd, note, dmg};
}

// ---------------------------------------------------------------- combo challenges
std::string Menus::combo_challenge_text(ObjectRef m)
{
    const auto win = r_.e.object_field(m, "WBP_UI_ComboChallenge_Win");
    if (!win) return {};
    std::vector<std::string> steps;
    const auto vb = r_.e.object_field(win, "VerticalBox_Command");
    for (const auto& row : r_.w.children(vb)) {
        if (!r_.w.visible(row)) continue;
        const auto tb = r_.e.object_field(row, "TB_Command");
        const auto raw = tb ? r_.w.text_of(tb).value_or("") : std::string{};
        auto t = clean(drop_keyboard_alternative(raw));
        if (!t.empty()) steps.push_back(t);
    }
    int difficulty = 0;
    for (int k = 1; k <= 5; ++k) {
        const auto pic = r_.e.object_field(win, "T_UI_PL_Difficulty_" + std::to_string(k));
        if (pic && r_.w.visible(pic)) difficulty = k;
    }
    const auto dmg = r_.w.member_text(win, "TB_Damage_2");
    const auto note = r_.w.member_text(win, "TB_Note");
    std::vector<std::string> parts;
    if (!steps.empty()) parts.push_back(join(steps, ", then "));
    if (difficulty) parts.push_back("Difficulty " + std::to_string(difficulty) + " of 5");
    if (!dmg.empty()) parts.push_back(dmg + " damage");
    if (!note.empty()) parts.push_back(note);
    return join(parts, ". ");
}

void Menus::on_combo_cursor(Call& c)
{
    const auto i = c.int_arg(0);
    if (!c.self || !i) return;
    const auto m = c.self;
    const auto win = r_.e.object_field(m, "WBP_UI_ComboChallenge_Win");
    const auto lv = win ? r_.e.object_field(win, "ListView_Challenge") : ObjectRef{};
    const auto it = lv ? r_.w.list_item(lv, static_cast<int>(*i)) : ObjectRef{};
    if (!it) return;
    r_.touch();
    auto name = clean(r_.w.loc(r_.w.string_field(it, "Text", false).value_or("")));
    if (name.empty()) name = "Challenge " + std::to_string(*i + 1);
    if (r_.w.bool_field(it, "checked").value_or(false)) name += ", cleared";
    const auto bare = name;
    const int count = r_.w.list_count(lv);
    if (m.address != cc_.w) { cc_.w = m.address; cc_.count = -1; }  // screen (re)opened
    if (count != cc_.count) {
        name = "Combo challenges, " + std::to_string(count) + ". " + name;
        cc_.count = count;
    }
    r_.out.say(name);
    cc_.i = static_cast<int>(*i);
    const int index = cc_.i;
    // the steps are filled after the cursor moves: read them a moment later
    r_.defer([this, m, index, bare] {
        if (cc_.i != index || !r_.e.live(m)) return;
        const auto t = combo_challenge_text(m);
        if (t.empty()) return;
        r_.out.queue(t);
        current_move_ = Move{bare, t, "", ""};
    }, 0.1);
}

// the list's PlayAnimDecide: a challenge starts; find its panel once it is up
void Menus::on_combo_decide()
{
    r_.touch();
    auto look = std::make_shared<std::function<void(int)>>();
    *look = [this, look](int tries) {
        for (const auto& p : r_.w.all_of("WBP_UI_Practice_ComboChallenge_C", 16)) {
            if (!r_.w.visible(p)) continue;
            ch_.steps.clear();
            const auto vb = r_.e.object_field(p, "VerticalBox_Command");
            for (const auto& row : r_.w.children(vb)) {
                if (!r_.w.visible(row)) continue;
                const auto tb = r_.e.object_field(row, "TB_Command_ON");
                ch_.steps.push_back(clean(drop_keyboard_alternative(tb ? r_.w.text_of(tb).value_or("") : "")));
            }
            ch_.title = r_.w.member_text(p, "TB_Challenge");
            if (ch_.title.empty()) ch_.title = "Challenge";
            ch_.active = true;
            r_.out.say(ch_.title + ". " + join(ch_.steps, ", then "));
            return;
        }
        if (tries < 6) r_.defer([look, tries] { (*look)(tries + 1); }, 0.5);
    };
    r_.defer([look] { (*look)(1); }, 0.5);
}

// ---------------------------------------------------------------- throw escape / punishment
bool Menus::subscreen_open()
{
    return cp_.m && r_.e.live(cp_.m) && r_.w.shown(cp_.m);
}

std::string Menus::cp_first(ObjectRef m)
{
    const auto addr = r_.e.path_of(m);
    if (addr == cp_.addr) return {};
    cp_.addr = addr;
    const auto win = r_.e.object_field(m, "WBP_UI_CounterPractice_Win");
    const auto head = win ? r_.w.member_text(win, "TB_Head_List") : std::string{};
    return head.empty() ? std::string{} : head + ". ";
}

void Menus::cp_say_left(ObjectRef m, int i)
{
    const auto win = r_.e.object_field(m, "WBP_UI_CounterPractice_Win");
    const auto box = win ? r_.e.object_field(win, "VerticalBox_DifficultyButton") : ObjectRef{};
    const auto button = box ? r_.w.child_at(box, i) : ObjectRef{};
    const auto t = button ? r_.w.member_text(button, "TB_Menu_ON") : std::string{};
    if (!t.empty()) r_.out.say(cp_first(m) + "Difficulty " + t);
}

void Menus::cp_say_right(ObjectRef m, int i)
{
    const auto win = r_.e.object_field(m, "WBP_UI_CounterPractice_Win");
    const auto box = win ? r_.e.object_field(win, "ScrollBox_Command") : ObjectRef{};
    const auto row = box ? r_.w.child_at(box, i) : ObjectRef{};
    if (!row) return;
    const auto head = r_.w.member_text(win, "TB_Head_List");
    const auto no = r_.w.member_text(row, "TB_Number");
    const auto name = r_.w.member_text(row, "TB_name");
    const auto cmd = r_.w.member_text(row, "TB_Command");
    std::string t, extra;
    if (name.empty()) {
        t = r_.w.member_text(row, "TB_Heading");  // a heading row
        if (t.empty()) t = r_.w.read(row);
    } else {
        t = (no.empty() ? "" : no + ". ") + name + (cmd.empty() ? "" : ". " + cmd);
        if (head == "Throws") {
            const auto mark = r_.e.object_field(row, "T_UI_CheckMark");
            const auto vis = mark ? r_.w.int_field(mark, "Visibility") : std::nullopt;
            t += vis && (*vis == 1 || *vis == 2) ? ", off" : ", on";
        }
        std::vector<std::string> parts;
        parts.push_back(r_.w.member_text(row, "TB_Damage"));
        const auto msg = r_.w.member_text(row, "TB_Message");
        if (!starts_with(msg, "There are no recommended")) parts.push_back(msg);
        const auto note = r_.w.member_text(row, "TB_Note");
        if (!contains(note, "1234567890")) parts.push_back(note);
        extra = join(parts, ". ");
    }
    if (t.empty()) return;
    r_.out.say(cp_first(m) + t);
    if (!extra.empty()) r_.out.help(extra);
    current_move_ = Move{t, "", extra, ""};
}

// opening the screen fires all three at once: one reading per tick
void Menus::cp_flush()
{
    cp_.batch_open = false;
    const auto m = cp_.batch_m;
    const auto left = cp_.left, right = cp_.right, layer = cp_.layer;
    const auto last = cp_.last;
    cp_.left.reset(); cp_.right.reset(); cp_.layer.reset(); cp_.last.clear();
    if (!r_.e.live(m)) return;
    if (layer) {
        if (*layer == 0) cp_say_left(m, static_cast<int>(r_.w.int_field(m, "tab_index").value_or(0)));
        else cp_say_right(m, static_cast<int>(r_.w.int_field(m, "cursor_index").value_or(0)));
    } else if (last == "left" && left) {
        cp_say_left(m, *left);
    } else if (right) {
        cp_say_right(m, *right);
    }
}

void Menus::cp_hook(const char* which, Call& c)
{
    const auto i = c.int_arg(0);
    if (!c.self || !i) return;
    cp_.m = c.self;
    r_.touch();
    // the rows are refilled in the same call: read them a tick later
    if (!cp_.batch_open) {
        cp_.batch_open = true;
        r_.defer([this] { cp_flush(); }, 0.03);
    }
    cp_.batch_m = c.self;
    const std::string_view kind = which;
    if (kind == "left") cp_.left = static_cast<int>(*i);
    else if (kind == "right") cp_.right = static_cast<int>(*i);
    else cp_.layer = static_cast<int>(*i);
    if (kind != "layer") cp_.last = which;
}

// ---------------------------------------------------------------- dialogs
// A dialog is drawn by two widgets (frame + menu); the second repeats the question, so text
// already inside the line just spoken is skipped. Some dialogs replay their open animation
// every second: while the same text keeps firing, it is not repeated.
void Menus::read_dialog(ObjectRef w)
{
    if (!r_.e.live(w)) return;
    const auto t = r_.w.read(w);
    if (t.empty()) return;
    if (now() - dialog_t_ < 1.5 && contains(dialog_last_, t)) { dialog_t_ = now(); return; }
    dialog_last_ = t;
    dialog_t_ = now();
    r_.touch();
    // the default button is selected just before the dialog animates in: question first, then it
    const auto button = now() - generic_t_ < 0.8 ? generic_last_ : std::string{};
    // a menu with no question (the ghost battle machine): the choices, highlighted one first
    if (!button.empty() && starts_with(t, button + ", ")) {
        std::size_t commas = 0;
        for (std::size_t at = t.find(", "); at != t.npos; at = t.find(", ", at + 2)) ++commas;
        r_.out.say(button + ", " + std::to_string(commas + 1) + " choices", true);
        return;
    }
    r_.out.say(t, true);
    if (!button.empty() && button != t) r_.out.queue(button);
}

// ---------------------------------------------------------------- fight result
void Menus::result_cursor(Call& c)
{
    const auto i = c.int_arg(0);
    if (!c.self || !i) return;
    r_.touch();
    if (!result_.have_rows) {
        result_.rows.clear();
        for (const auto& entry : r_.w.collect(c.self)) {
            if (entry.name != "TB_title_ON") continue;
            auto t = clean(entry.text);
            if (!t.empty()) result_.rows.push_back(t);
        }
        result_.have_rows = true;
    }
    if (*i < 0 || *i >= static_cast<std::int64_t>(result_.rows.size())) return;
    const auto& t = result_.rows[*i];
    if (now() - result_.t < 4) r_.out.queue(t);
    else r_.out.say(t);
}

// ---------------------------------------------------------------- text events
void Menus::speak_args(const std::string& label, bool interrupt, Call& c)
{
    std::vector<std::string> parts;
    for (std::size_t i = 0; i < c.params.size(); ++i)
        if (auto t = c.text_arg(i)) parts.push_back(*t);
    r_.log(label + "(" + c.describe_args() + ")");
    if (parts.empty()) return;
    const auto t = join(parts, ". ");
    if (t == args_last_ && now() - args_t_ < 1) return;
    args_last_ = t;
    args_t_ = now();
    r_.touch();
    if (interrupt) r_.out.say(t, true);
    else r_.out.queue(t);
}

// ---------------------------------------------------------------- Tekken Ball select
void Menus::ball_slot_cursor(Call& c)
{
    const auto i = c.int_arg(1);
    if (!c.self || !i) return;
    const auto side = r_.w.int_field(c.self, "side").value_or(0);
    r_.touch();
    const auto index = *i;
    r_.defer([this, index, side] {
        // the panels are searched once per visit
        if (ball_panels_.empty() || !r_.e.live(ball_panels_.front()))
            ball_panels_ = r_.w.all_of("WBP_UI_TB_BallSlot_Panel_C");
        for (const auto& p : ball_panels_) {
            if (!r_.e.live(p) || r_.w.int_field(p, "SlotNum") != index || r_.w.int_field(p, "side") != side ||
                !r_.w.visible(p)) continue;
            auto name = r_.w.member_text(p, "TB_name_" + std::to_string(side + 1) + "P");
            if (name.empty() || starts_with(name, "Preset")) continue;
            if (r_.w.bool_field(p, "IsLocked").value_or(false)) name += ", locked";
            r_.out.say(name);
            if (!ball_info_.empty()) r_.out.help(ball_info_);
            return;
        }
    });
}

void Menus::damage_cursor()
{
    r_.touch();
    r_.defer([this] {
        const int side = side_.value_or(0);
        for (const auto& win : r_.w.all_of("WBP_UI_TB_DamageSet_Window_C", 16)) {
            if (r_.w.int_field(win, "side") != side || !r_.w.visible(win)) continue;
            const auto n = r_.w.member_text(win, "TB_num");
            if (!n.empty()) {
                r_.out.say((damage_first_ ? "Ball damage, " : "") + n + " percent");
                damage_first_ = false;
            }
            return;
        }
    });
}

// ---------------------------------------------------------------- story chapters, episodes
void Menus::on_chapter(ObjectRef w)
{
    r_.touch();
    r_.defer([this, w] {
        if (!r_.e.live(w)) return;
        const auto main = r_.w.member_text(w, "TB_ChapterName_Main");
        const auto sub = r_.w.member_text(w, "TB_ChapterName_Sub");
        const auto t = main + (sub.empty() ? "" : ", " + sub);
        if (!t.empty() && t != chapter_last_) {
            chapter_last_ = t;
            r_.out.say(t);
        }
    });
}

void Menus::on_episode_select(Call& c)
{
    const auto i = c.int_arg(0);
    if (!c.self || !i) return;
    r_.touch();
    const auto list = r_.e.object_field(c.self, "ScrollBox_List");
    const auto row = list ? r_.w.child_at(list, static_cast<int>(*i)) : ObjectRef{};
    const auto name = row ? r_.w.member_text(row, "TB_text_ON") : std::string{};
    if (name.empty()) return;
    auto t = text::title_case(name);
    if (r_.w.bool_field(row, "Locked").value_or(false)) t += ", locked";
    else if (const auto clear = r_.e.object_field(row, "img_Clear"); clear && r_.w.int_field(clear, "Visibility") == 0)
        t += ", cleared";
    r_.out.say(t);
    if (!episode_info_.empty()) r_.out.help(episode_info_);
}

// ---------------------------------------------------------------- keys
void Menus::repeat_move()
{
    if (ch_.active) {
        r_.out.say(ch_.title + ". " + join(ch_.steps, ", then "), true);
        return;
    }
    if (!current_move_) {
        r_.out.say("No move selected.");
        return;
    }
    const auto& m = *current_move_;
    r_.out.say(join({m.name, m.cmd, m.note, m.dmg}, ". "), true);
}

// every user widget added to the screen, as the Lua mod's F9 (UI.shown: IsInViewport and visible)
void Menus::read_screen()
{
    std::vector<std::string> parts;
    std::set<std::string> seen;
    for (const auto& w : r_.w.all_of("UserWidget", 4096)) {
        if (!r_.w.in_viewport(w) || !r_.w.visible(w)) continue;
        auto t = r_.w.read(w);
        if (!t.empty() && seen.insert(t).second) parts.push_back(std::move(t));
    }
    std::string all;
    for (const auto& part : parts) {
        if (!all.empty()) all += all.back() == '.' || all.back() == '!' || all.back() == '?' ? " " : ". ";
        all += part;
    }
    r_.out.say(parts.empty() ? "No text on screen." : all, true);
}

}
