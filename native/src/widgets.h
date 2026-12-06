// Reading UMG widgets by reflection. Port of the Lua mod's lib/ui.lua.
#pragma once

#include "unreal.h"

#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace t8 {

struct TextEntry {
    std::string name;  // text widget's object name (TB_title_ON ...)
    std::string text;  // raw text
};

class Widgets {
public:
    explicit Widgets(Unreal& engine) : e_(engine) {}

    Unreal& engine() { return e_; }

    // Visibility property is Visible / HitTestInvisible / SelfHitTestInvisible.
    bool visible(ObjectRef widget);
    // The widget and every parent up to the root are visible.
    bool shown(ObjectRef widget);
    // Text of a TextBlock / RichTextBlock / EditableText; nullopt for other widgets or empty text.
    std::optional<std::string> text_of(ObjectRef widget);
    // Text of the text widget held in member (w.TB_title_ON), cleaned; "" if none.
    std::string member_text(ObjectRef owner, std::string_view member);
    std::vector<ObjectRef> children(ObjectRef widget);
    ObjectRef child_at(ObjectRef panel, int index);
    int child_count(ObjectRef panel);
    // All visible texts under widget, in tree order (UI.collect).
    std::vector<TextEntry> collect(ObjectRef widget);
    // Row label: ON texts if any, else everything, cleaned, no repeats (UI.read).
    using Skip = std::function<bool(const std::string& name, const std::string& text)>;
    std::string read(ObjectRef widget, const Skip& skip = {});
    std::string label(const std::vector<TextEntry>& all, const Skip& skip = {});

    // ListView items (ListItems array).
    int list_count(ObjectRef list_view);
    ObjectRef list_item(ObjectRef list_view, int index);

    // Localised string for a text id (PolarisUMGFunctionLibrary.GetLocalizeText).
    std::string loc(const std::string& id);
    // Value of a string-like property (FString / FText / FName) as text; ids localised.
    std::optional<std::string> string_field(ObjectRef object, std::string_view member, bool localise = true);
    // UserWidget.IsAnimationPlaying(the animation held in member).
    bool animation_playing(ObjectRef widget, std::string_view member);
    // UserWidget.IsInViewport(): added to the screen (top-level user widgets only).
    bool in_viewport(ObjectRef widget);
    std::optional<bool> bool_field(ObjectRef object, std::string_view member);
    std::optional<std::int64_t> int_field(ObjectRef object, std::string_view member);
    // Every live object of a class (exact or derived), by walking the object array.
    std::vector<ObjectRef> all_of(std::string_view class_name, std::size_t limit = 256);

private:
    bool is_text_widget(ObjectRef widget);
    void collect_into(ObjectRef widget, std::vector<TextEntry>& out, int depth);

    Unreal& e_;
    ObjectRef text_block_{}, rich_text_{}, editable_{}, editable_box_{}, multiline_{};
    ObjectRef user_widget_{}, panel_widget_{};
    ObjectRef loc_library_{}, loc_function_{};
    ObjectRef anim_function_{};
    ObjectRef viewport_function_{};
    // Call a UFunction that returns bool, with no argument or one object argument.
    std::optional<bool> call_bool(ObjectRef target, ObjectRef function, ObjectRef argument);
};

// Value of a property stored at base + field.offset, by its kind.
std::optional<std::int64_t> read_int(const Field& field, Address base);
std::optional<bool> read_bool(const Field& field, Address base);

}
