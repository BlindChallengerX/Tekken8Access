// Port of the Lua mod's options.lua (Options and its sub-screens) and news.lua (the Information
// screen and notice pop-ups). See those files for how each screen was mapped.
#include "menus.h"
#include "text.h"

#include <cmath>

namespace t8 {
namespace {
using text::clean;
using text::contains;
using text::ends_with;
using text::starts_with;

bool ends_sentence(std::string_view s)
{
    return !s.empty() && (s.back() == '.' || s.back() == '!' || s.back() == '?');
}
}

// ================================================================ options.lua
Handler Menus::choose_options(std::string_view cls, std::string_view fn)
{
    const auto plain = [this](Call& c) { if (r_.e.live(c.self)) say_row(r_.w.read(c.self)); };
    if (cls == "WBP_UI_OP_List_Button_C" && fn == "OnSelect") return plain;
    if (cls == "WBP_UI_OP_Setting_Button_C") {
        if (fn == "OnSelect")
            return [this](Call& c) {
                const auto name = r_.w.member_text(c.self, "TB_Menu_ON");
                const auto v = setting_value(c.self);
                say_row(v.empty() ? name : name + ", " + v);
            };
        if (fn == "SetValueText" || fn == "UpdateVolume")
            return [this](Call& c) {
                const auto w = c.self;
                // the screen fills every row when it opens: only the highlighted row's change counts
                if (!r_.w.bool_field(w, "Selected").value_or(false)) return;
                r_.defer([this, w] {
                    if (!r_.e.live(w)) return;
                    const auto v = setting_value(w);
                    if (v.empty() || (v == val_last_ && now() - val_t_ < 0.1)) return;
                    val_last_ = v;
                    val_t_ = now();
                    r_.touch();
                    r_.out.say(v, true);
                });
            };
    }
    if (cls == "WBP_UI_OP_ButtonMapping_Menu_Button_C" && fn == "PlaySelect") return plain;
    if (cls == "WBP_UI_OP_ButtonMapping_Button_C") {
        if (fn == "PlayAnimSelect")
            return [this](Call& c) {
                const auto w = c.self;
                r_.defer([this, w] {
                    if (!r_.e.live(w)) return;
                    const auto button = r_.e.object_field(w, "TB_Button");
                    say_row(pad_part(button ? r_.w.text_of(button).value_or("") : "") + ": " + key_part(w));
                });
            };
        if (fn == "PlayAnimDecide") return [this](Call&) { key_edit_t_ = now(); };
        if (fn == "SetKeyText")
            return [this](Call& c) {
                const auto w = c.self;
                if (now() - key_edit_t_ > 30) return;  // not while the screen fills its rows
                r_.defer([this, w] {
                    if (!r_.e.live(w)) return;
                    r_.touch();
                    r_.out.say(key_part(w), true);
                }, 0.05);
            };
    }
    if (cls == "WBP_UI_OP_ButtonMapping_Button2_C" && fn == "PlayAnimSelect") return plain;
    if (cls == "WBP_UI_OP_CS_Menu_Btn_Editable_C") {
        if (fn == "Select")
            return [this](Call& c) {
                const auto w = c.self;
                r_.defer([this, w] {
                    if (!r_.e.live(w)) return;
                    const auto name = r_.w.member_text(w, "TB_title_commnd_ON");
                    if (name.empty() || starts_with(name, "err(")) return;
                    say_row(name + ": " + cs_button(w));
                });
            };
        if (fn == "SetValue")
            return [this](Call& c) {
                const auto w = c.self;
                r_.defer([this, w] {
                    // SetValue runs for every row when the screen opens: only the highlighted one
                    if (!r_.e.live(w) || !hovering(w)) return;
                    r_.touch();
                    r_.out.say(cs_button(w), true);
                }, 0.05);
            };
    }
    if (cls == "WBP_UI_OP_CS_Menu_Btn_Command_C" && fn == "Select") return plain;
    if ((cls == "WBP_UI_OP_CS_Menu_Btn_Move_C" || cls == "WBP_UI_OP_CS_Menu_Btn_Asist_C") && fn == "Select")
        return [this](Call& c) {
            const auto w = c.self;
            r_.defer([this, w] {
                if (!r_.e.live(w)) return;
                auto t = r_.w.read(w);
                const auto move = r_.w.member_text(w, "TB_title_ON");
                if (!move.empty()) {
                    const auto a = r_.e.object_field(w, "TB_Btn_1peace_1");
                    const auto b = r_.e.object_field(w, "TB_Btn_1peace_2");
                    t = move + ": " + pad_part(a ? r_.w.text_of(a).value_or("") : "") + " and " +
                        pad_part(b ? r_.w.text_of(b).value_or("") : "");
                } else if (const auto v = r_.w.member_text(w, "TB_value_ON"); !v.empty()) {
                    t = "Button layout: " + v;
                }
                say_row(t);
            });
        };
    if (cls == "WBP_UI_OP_CS_Menu_Btn_Asist_C" && (fn == "OnArrowLeft" || fn == "OnArrowRight"))
        return [this](Call& c) {
            const auto w = c.self;
            r_.defer([this, w] {
                if (!r_.e.live(w)) return;
                const auto v = r_.w.member_text(w, "TB_value_ON");
                if (v.empty()) return;
                r_.touch();
                r_.out.say(v, true);
            }, 0.05);
        };
    if (cls == "WBP_UI_OP_CS_List_C" && fn == "OnPlayFrameInAnimation")
        return [this](Call&) {
            if (now() - cs_open_t_ < 2) return;
            cs_open_t_ = now();
            r_.touch();
            // after the first row, which is spoken as the screen opens and would cut this off
            r_.defer([this] {
                r_.out.queue("Careful: any button you press here is set for the highlighted row. Up and down move. "
                             "Leave with Confirm and Exit at the bottom, or Restore Previous Settings first to undo.");
            }, 0.4);
        };
    if (cls == "WBP_UI_StartUp_Agreement_C" && fn == "OnPlayAnimIn")
        return [this](Call& c) {
            const auto w = c.self;
            r_.defer([this, w] {
                if (!r_.e.live(w)) return;
                const auto tb = r_.e.object_field(w, "tb_title");
                const auto body = tb ? r_.w.text_of(tb).value_or("") : std::string{};
                // about the first 600 characters, cut at a line end
                auto first = body.substr(0, 600);
                if (body.size() > 600) {
                    const auto cut = first.rfind('\n');
                    if (cut != first.npos) first = first.substr(0, cut);
                }
                for (auto& ch : first) if (ch == '\r' || ch == '\n') ch = ' ';
                first = clean(first);
                r_.touch();
                r_.out.say(first + (body.size() > first.size() + 20 ? " ... F9 reads the whole text." : ""), true);
            }, 0.2);
        };
    return {};
}

void Menus::say_row(const std::string& t)
{
    if (t.empty()) return;
    if (t == row_last_ && now() - row_last_t_ < 0.15) return;  // the same event twice
    row_last_ = t;
    row_last_t_ = now();
    r_.touch();
    r_.out.say(t);
}

// volume rows show a bar (VolumeValue 0..10); their hidden value text says "VALUE"
std::string Menus::setting_value(ObjectRef w)
{
    const auto box = r_.e.object_field(w, "HorizontalBox_Volume");
    if (box && r_.w.visible(box)) {
        const auto header = r_.e.inspect(w);
        const auto field = header ? r_.e.property(r_.e.capture(header->type), "VolumeValue") : std::nullopt;
        if (field) {
            double n{};
            bool have = false;
            if (field->kind == Kind::Float) { if (auto v = read<float>(w.address + field->offset)) { n = *v; have = true; } }
            else if (field->kind == Kind::Double) { if (auto v = read<double>(w.address + field->offset)) { n = *v; have = true; } }
            else if (auto v = read_int(*field, w.address)) { n = static_cast<double>(*v); have = true; }
            if (have) return std::to_string(static_cast<long long>(std::floor(n + 0.5))) + " of 10";
        }
    }
    const auto tb = r_.e.object_field(w, "TB_value_ON");
    if (!tb || !r_.w.visible(tb)) return {};
    const auto v = clean(r_.w.text_of(tb).value_or(""));
    return v == "VALUE" ? std::string{} : v;
}

// TB_Button: the pad button (btn_X_xsx) or a stick direction (btn_LS_xsx + cmd_04/06/07/09)
std::string Menus::pad_part(const std::string& rich)
{
    if (rich.empty()) return {};
    const auto picture = [](const std::string& s, std::size_t from, std::string& key, std::size_t& end) {
        const auto at = s.find("btn_", from);
        if (at == s.npos) return false;
        const auto quote = s.find('"', at);
        if (quote == s.npos) return false;
        const auto body = s.substr(at + 4, quote - at - 4);  // LB_xsx
        const auto cut = body.rfind('_');
        if (cut == body.npos) return false;
        key = body.substr(0, cut);
        end = quote;
        return true;
    };
    std::string key;
    std::size_t end{};
    if (!picture(rich, 0, key, end)) return clean(rich);
    std::string upper = key;
    for (auto& ch : upper) ch = static_cast<char>(std::toupper(static_cast<unsigned char>(ch)));
    auto name = text::pad_picture("XSX_" + upper);
    if (name.empty()) {
        name = key;
        for (auto& ch : name) if (ch == '_') ch = ' ';
    }
    const auto dir_at = rich.find("<img id=\"cmd_", end);
    if (dir_at != rich.npos && rich.compare(end, 2, "\"/") == 0 && dir_at <= end + 4) {
        const auto code = rich.substr(dir_at + 13, 2);
        const char* dir = code == "04" ? "down" : code == "06" ? "left" : code == "07" ? "right" : code == "09" ? "up" : "";
        return name + " " + dir;
    }
    return name;
}

std::string Menus::key_part(ObjectRef w)
{
    std::string raw;
    for (const char* member : {"TB_Rich_ON", "TB_Rich_OFF"}) {
        const auto tb = r_.e.object_field(w, member);
        if (tb) raw = r_.w.text_of(tb).value_or("");
        if (!raw.empty()) break;
    }
    if (raw.empty() || raw == "--") return "no key";
    const auto at = raw.find("kbd_");
    if (at != raw.npos) {
        int sc = 0;
        for (auto p = at + 4; p < raw.size() && std::isdigit(static_cast<unsigned char>(raw[p])); ++p) sc = sc * 10 + (raw[p] - '0');
        return text::key_name(sc);
    }
    const auto c = clean(raw);
    return c.empty() ? "no key" : c;
}

std::string Menus::cs_button(ObjectRef w)
{
    const auto tb = r_.e.object_field(w, "TB_Btn");
    const auto raw = tb ? r_.w.text_of(tb) : std::nullopt;
    return raw ? pad_part(*raw) : std::string{};
}

bool Menus::hovering(ObjectRef w)
{
    return r_.w.animation_playing(w, "Anim_Hover");
}

// ================================================================ news.lua
Handler Menus::choose_news(std::string_view cls, std::string_view fn)
{
    if (cls == "WBP_UI_News_C" && fn == "OnInitialized")
        return [this](Call&) {
            news_open_t_ = now();
            r_.touch();
            r_.out.say("Information. News.", true);
        };
    if (cls == "WBP_UI_News_Banner_C" && fn == "SetAnim_Select")
        return [this](Call& c) {
            const auto w = c.self;
            r_.touch();
            r_.defer([this, w] {
                if (!r_.e.live(w)) return;
                auto t = r_.w.member_text(w, "TBR_category");
                if (t.empty()) return;
                const auto badge = r_.e.object_field(w, "WBP_UI_Icon_NewBadge");
                if (badge && r_.w.visible(badge)) t += ", new";
                const auto screen = news_screen_of(w);
                const auto num = screen ? r_.w.member_text(screen, "TB_num") : std::string{};
                const auto slash = num.find('/');
                if (slash != num.npos) {
                    const auto a = text::trim(num.substr(0, slash)), b = text::trim(num.substr(slash + 1));
                    if (!a.empty() && !b.empty()) t += ", " + a + " of " + b;
                }
                if (now() - news_open_t_ < 1.5) r_.out.queue(t);
                else r_.out.say(t);
            }, 0.03);
        };
    if (cls == "WBP_UI_News_Tab_Item_C" && fn == "SetAnim_Select")
        return [this](Call& c) {
            const auto w = c.self;
            if (now() - news_open_t_ < 1.5) return;  // the open line says the tab
            r_.touch();
            const auto t = r_.w.member_text(w, "tb_title");
            if (t.empty()) return;
            r_.out.say(t);
            // an empty log shows a single line instead of rows
            const auto screen = news_screen_of(w);
            r_.defer([this, screen] {
                // the Log page stays "visible" behind the News tab: go by the tab index
                if (!r_.e.live(screen) || r_.w.int_field(screen, "TabIndex") != 1) return;
                const auto log = r_.e.object_field(screen, "WBP_UI_News_Log");
                const auto none = log ? r_.e.object_field(log, "CanvasNon") : ObjectRef{};
                if (none && r_.w.visible(none)) {
                    const auto msg = r_.w.read(none);
                    if (!msg.empty()) r_.out.queue(msg);
                }
            }, 0.4);
        };
    if (cls == "WBP_UI_News_Content_C" && fn == "Open_WBP_UI_News_Content")
        return [this](Call& c) {
            const auto w = c.self;
            r_.touch();
            r_.defer([this, w] {
                if (!r_.e.live(w)) return;
                const auto t = news_content(w);
                if (!t.empty()) r_.out.say(t, true);
            }, 0.1);
        };
    if (cls == "WBP_UI_News_Log_List_C" && fn == "BP_OnItemSelectionChanged")
        return [this](Call& c) {
            const auto w = c.self;
            if (c.bool_arg(0) == false) return;
            r_.touch();
            r_.defer([this, w] {
                if (!r_.e.live(w)) return;
                const auto t = r_.w.read(w);
                if (!t.empty()) r_.out.say(t);
            }, 0.03);
        };
    if (cls == "WBP_UI_Notice_C" && fn == "FrameIn")
        return [this](Call& c) {
            const auto w = c.self;
            r_.defer([this, w] {
                if (!r_.e.live(w)) return;
                std::vector<std::string> parts;
                for (const char* member : {"TB_Message", "TB_SubMessage", "TB_ID"}) {
                    const auto f = r_.e.object_field(w, member);
                    if (!f || !r_.w.visible(f)) continue;
                    auto t = clean(r_.w.text_of(f).value_or(""));
                    if (!t.empty()) parts.push_back(std::move(t));
                }
                std::string msg;
                for (const auto& part : parts) msg += (msg.empty() ? "" : ". ") + part;
                if (msg.empty() || (msg == notice_last_ && now() - notice_t_ < 3)) return;
                notice_last_ = msg;
                notice_t_ = now();
                r_.out.queue(msg);
            }, 0.05);
        };
    return {};
}

// the Information screen a widget belongs to (banner -> WidgetTree -> News)
ObjectRef Menus::news_screen_of(ObjectRef w)
{
    auto o = w;
    for (int i = 0; i < 4; ++i) {
        o = r_.e.outer(o);
        if (!o) return {};
        if (r_.e.class_name(o) == "WBP_UI_News_C") return o;
    }
    return {};
}

// the opened article: headline, whole body, then its buttons ("Y button: Store")
std::string Menus::news_content(ObjectRef w)
{
    auto t = r_.w.member_text(w, "tb_title");
    const auto body_widget = r_.e.object_field(w, "TB_text");
    auto raw = body_widget ? r_.w.text_of(body_widget).value_or("") : std::string{};
    std::string body;
    std::size_t start = 0;
    raw += '\n';
    for (auto nl = raw.find('\n'); nl != raw.npos; start = nl + 1, nl = raw.find('\n', start)) {
        auto line = raw.substr(start, nl - start);
        if (!line.empty() && line.back() == '\r') line.pop_back();
        auto c = clean(line);
        if (c.empty()) continue;
        const char last = c.back();
        if (!(last == '.' || last == '!' || last == '?' || last == ':' || last == ';' || last == ','))
            c += ".";
        body += (body.empty() ? "" : " ") + c;
    }
    std::vector<std::string> parts;
    std::string icon;
    for (const auto& e : r_.w.collect(w)) {
        const auto c = clean(e.text);
        if (starts_with(e.name, "TB_icon_")) icon = c;
        else if (starts_with(e.name, "TB_text_") && !c.empty()) {
            parts.push_back((icon.empty() ? "" : icon + ": ") + c);
            icon.clear();
        }
    }
    if (!body.empty()) t += (ends_sentence(t) ? " " : ". ") + body;
    if (!parts.empty()) {
        std::string guides;
        for (const auto& p : parts) guides += (guides.empty() ? "" : ", ") + p;
        t += (ends_sentence(t) ? " " : ". ") + guides + ".";
    }
    return t;
}

}
