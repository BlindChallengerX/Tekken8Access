// Menu reading from the game's own Blueprint events. Port of the Lua mod's menus.lua,
// options.lua and news.lua. choose() is asked once per Blueprint function the game runs and
// returns the reader for it, or nothing.
#pragma once

#include "reader.h"

#include <map>
#include <string>
#include <string_view>

namespace t8 {

class Menus {
public:
    explicit Menus(Reader& reader) : r_(reader) {}
    Handler choose(std::string_view cls, std::string_view fn, bool widget_class);
    void repeat_move();   // F7
    void read_screen();   // F9

private:
    Handler choose_menus(std::string_view cls, std::string_view fn);
    Handler choose_options(std::string_view cls, std::string_view fn);
    Handler choose_news(std::string_view cls, std::string_view fn);
    Handler choose_generic(std::string_view cls, std::string_view fn);

    // menus.lua
    void generic_hover(ObjectRef w);
    void info_bar(ObjectRef w);
    void practice_fallback();
    void on_name(Call& c);
    void on_info(Call& c);
    void on_decided();
    void on_stage(Call& c);
    void practice_cursor(int layer, Call& c);
    void practice_flush();
    void read_practice_row(ObjectRef menu, int column, int index);
    ObjectRef practice_list(ObjectRef menu, int column);
    std::string item_text(ObjectRef list_view, int index);
    void on_movelist_cursor(Call& c);
    std::string combo_challenge_text(ObjectRef menu);
    void on_combo_cursor(Call& c);
    void on_combo_decide();
    void cp_hook(const char* which, Call& c);
    void cp_flush();
    void cp_say_left(ObjectRef m, int i);
    void cp_say_right(ObjectRef m, int i);
    std::string cp_first(ObjectRef m);
    bool subscreen_open();
    void read_dialog(ObjectRef w);
    void result_cursor(Call& c);
    void speak_args(const std::string& label, bool interrupt, Call& c);
    void ball_slot_cursor(Call& c);
    void damage_cursor();
    void on_chapter(ObjectRef w);
    void on_episode_select(Call& c);

    // options.lua
    void say_row(const std::string& t);
    std::string setting_value(ObjectRef w);
    std::string pad_part(const std::string& rich);
    std::string key_part(ObjectRef w);
    std::string cs_button(ObjectRef w);
    bool hovering(ObjectRef w);

    // news.lua
    ObjectRef news_screen_of(ObjectRef w);
    std::string news_content(ObjectRef w);

    Reader& r_;
    std::optional<int> side_;          // 0 left, 1 right (side select)
    std::string generic_last_;
    double generic_t_ = -1;
    std::string main_row_;

    struct {
        std::string name, decided;
        double name_t = 0, decided_t = -10;
    } cs_;
    std::string stage_last_;

    ObjectRef practice_menu_{};
    std::map<int, int> pm_last_;
    std::map<int, int> pm_batch_;
    bool pm_batch_open_ = false;
    ObjectRef pm_menu_{};
    double pm_t_ = -10;
    double row_t_ = -10;

    struct {
        int count = -1;
    } ml_;
    struct Move {
        std::string name, cmd, note, dmg;
    };
    std::optional<Move> current_move_;
    struct {
        Address w = 0;
        int count = -1;
        int i = -1;
    } cc_;
    struct {
        std::string title;
        std::vector<std::string> steps;
        bool active = false;
    } ch_;

    struct {
        ObjectRef m{};
        std::string addr;
        bool batch_open = false;
        ObjectRef batch_m{};
        std::optional<int> left, right, layer;
        std::string last;
    } cp_;

    std::string dialog_last_;
    double dialog_t_ = -1;

    struct {
        std::string winner;
        std::vector<std::string> rows;
        bool have_rows = false;
        double t = -10;
    } result_;

    std::string args_last_;
    double args_t_ = -1;
    std::vector<ObjectRef> ball_panels_;
    std::string ball_info_;
    bool damage_first_ = true;
    std::string chapter_last_;
    std::string episode_info_;

    // options.lua
    std::string row_last_;
    double row_last_t_ = -10;
    std::string val_last_;
    double val_t_ = -10;
    double key_edit_t_ = -10;
    double cs_open_t_ = -10;

    // news.lua
    double news_open_t_ = -10;
    std::string notice_last_;
    double notice_t_ = -10;
};

}
