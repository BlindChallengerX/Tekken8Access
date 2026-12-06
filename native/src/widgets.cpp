#include "widgets.h"
#include "text.h"

#include <algorithm>
#include <cstring>
#include <set>

namespace t8 {

std::optional<std::int64_t> read_int(const Field& field, Address base)
{
    const auto at = base + field.offset;
    switch (field.kind) {
    case Kind::Byte: case Kind::UInt16: case Kind::UInt32: case Kind::Enum:
        if (field.size == 1) if (auto v = t8::read<std::uint8_t>(at)) return *v;
        if (field.size == 2) if (auto v = t8::read<std::uint16_t>(at)) return *v;
        if (field.size == 4) if (auto v = t8::read<std::uint32_t>(at)) return *v;
        if (field.size == 8) if (auto v = t8::read<std::int64_t>(at)) return *v;
        return std::nullopt;
    case Kind::Int8: if (auto v = t8::read<std::int8_t>(at)) return *v; return std::nullopt;
    case Kind::Int16: if (auto v = t8::read<std::int16_t>(at)) return *v; return std::nullopt;
    case Kind::Int32: if (auto v = t8::read<std::int32_t>(at)) return *v; return std::nullopt;
    case Kind::Int64: case Kind::UInt64: if (auto v = t8::read<std::int64_t>(at)) return *v; return std::nullopt;
    default: return std::nullopt;
    }
}

std::optional<bool> read_bool(const Field& field, Address base)
{
    if (field.kind != Kind::Bool) return std::nullopt;
    const auto v = t8::read<std::uint8_t>(base + field.offset + field.byte_offset);
    if (!v) return std::nullopt;
    return (*v & field.byte_mask) != 0;
}

namespace {
ObjectRef class_of(Unreal& e, ObjectRef object)
{
    const auto header = e.inspect(object);
    return header ? e.capture(header->type) : ObjectRef{};
}
}

bool Widgets::visible(ObjectRef widget)
{
    const auto header = e_.inspect(widget);
    if (!header) return false;
    const auto field = e_.property(e_.capture(header->type), "Visibility");
    if (!field) return true;
    const auto v = read_int(*field, widget.address);
    return !v || *v == 0 || *v == 3 || *v == 4;
}

bool Widgets::shown(ObjectRef widget)
{
    auto current = widget;
    for (int depth = 0; current && depth < 40; ++depth) {
        if (!visible(current)) return false;
        const auto slot = e_.object_field(current, "Slot");
        ObjectRef parent = slot ? e_.object_field(slot, "Parent") : ObjectRef{};
        if (!parent) {
            // a tree's root: its outer is the WidgetTree, owned by the user widget
            const auto tree = e_.outer(current);
            if (tree && e_.class_name(tree) == "WidgetTree") parent = e_.outer(tree);
        }
        current = parent;
    }
    return true;
}

bool Widgets::is_text_widget(ObjectRef widget)
{
    if (!e_.live(text_block_)) {
        text_block_ = e_.find_class("TextBlock");
        rich_text_ = e_.find_class("RichTextBlock");
        editable_ = e_.find_class("EditableText");
        editable_box_ = e_.find_class("EditableTextBox");
        multiline_ = e_.find_class("MultiLineEditableText");
    }
    for (const auto& type : {text_block_, rich_text_, editable_, editable_box_, multiline_})
        if (type && e_.is_a(widget, type)) return true;
    return false;
}

std::optional<std::string> Widgets::text_of(ObjectRef widget)
{
    if (!is_text_widget(widget)) return std::nullopt;
    auto value = e_.text_field(widget, "Text");
    if (!value || value->empty()) return std::nullopt;
    return value;
}

std::string Widgets::member_text(ObjectRef owner, std::string_view member)
{
    const auto widget = e_.object_field(owner, member);
    const auto value = widget ? text_of(widget) : std::nullopt;
    return value ? text::clean(*value) : std::string{};
}

namespace {
std::vector<ObjectRef> slots_content(Unreal& e, ObjectRef panel)
{
    std::vector<ObjectRef> result;
    const auto header = e.inspect(panel);
    if (!header) return result;
    const auto field = e.property(e.capture(header->type), "Slots");
    if (!field || field->kind != Kind::Array) return result;
    const auto array = t8::read<ArrayHeader>(panel.address + field->offset);
    if (!array || array->count < 0 || array->count > 4096 || (array->count && !array->data)) return result;
    for (int i = 0; i < array->count; ++i) {
        const auto slot = e.capture(t8::read<Address>(array->data + i * sizeof(Address)).value_or(0));
        result.push_back(slot ? e.object_field(slot, "Content") : ObjectRef{});
    }
    return result;
}
}

std::vector<ObjectRef> Widgets::children(ObjectRef widget)
{
    if (!e_.live(user_widget_)) {
        user_widget_ = e_.find_class("UserWidget");
        panel_widget_ = e_.find_class("PanelWidget");
    }
    std::vector<ObjectRef> kids;
    if (user_widget_ && e_.is_a(widget, user_widget_)) {
        const auto tree = e_.object_field(widget, "WidgetTree");
        const auto root = tree ? e_.object_field(tree, "RootWidget") : ObjectRef{};
        if (root) kids.push_back(root);
        return kids;
    }
    if (panel_widget_ && e_.is_a(widget, panel_widget_)) {
        for (const auto& child : slots_content(e_, widget)) if (child) kids.push_back(child);
    }
    return kids;
}

ObjectRef Widgets::child_at(ObjectRef panel, int index)
{
    const auto all = slots_content(e_, panel);
    return index >= 0 && index < static_cast<int>(all.size()) ? all[index] : ObjectRef{};
}

int Widgets::child_count(ObjectRef panel)
{
    return static_cast<int>(slots_content(e_, panel).size());
}

void Widgets::collect_into(ObjectRef widget, std::vector<TextEntry>& out, int depth)
{
    if (depth > 16 || out.size() > 60 || !e_.live(widget) || !visible(widget)) return;
    if (auto value = text_of(widget)) out.push_back({e_.name_of(widget), std::move(*value)});
    for (const auto& child : children(widget)) collect_into(child, out, depth + 1);
}

std::vector<TextEntry> Widgets::collect(ObjectRef widget)
{
    std::vector<TextEntry> out;
    collect_into(widget, out, 0);
    return out;
}

std::string Widgets::label(const std::vector<TextEntry>& all, const Skip& skip)
{
    bool has_on = false;
    for (const auto& entry : all)
        if (text::contains(entry.name, "_ON") || text::ends_with(entry.name, "_On")) { has_on = true; break; }
    std::string result;
    std::set<std::string> seen;
    for (const auto& entry : all) {
        const bool off = text::contains(entry.name, "_OFF") || text::ends_with(entry.name, "_Off");
        if ((has_on && off) || (skip && skip(entry.name, entry.text))) continue;
        auto c = text::clean(entry.text);
        if (c.empty() || !seen.insert(c).second) continue;
        if (!result.empty()) result += ", ";
        result += c;
    }
    return result;
}

std::string Widgets::read(ObjectRef widget, const Skip& skip)
{
    return label(collect(widget), skip);
}

namespace {
ArrayHeader list_items(Unreal& e, ObjectRef list_view)
{
    const auto type = class_of(e, list_view);
    const auto field = type ? e.property(type, "ListItems") : std::nullopt;
    if (!field || field->kind != Kind::Array) return {};
    const auto array = t8::read<ArrayHeader>(list_view.address + field->offset);
    if (!array || array->count < 0 || array->count > 65536 || (array->count && !array->data)) return {};
    return *array;
}
}

int Widgets::list_count(ObjectRef list_view)
{
    return list_items(e_, list_view).count;
}

ObjectRef Widgets::list_item(ObjectRef list_view, int index)
{
    const auto items = list_items(e_, list_view);
    if (index < 0 || index >= items.count) return {};
    return e_.capture(t8::read<Address>(items.data + index * sizeof(Address)).value_or(0));
}

// GetLocalizeText(FString id) -> FText. The id is passed in a parameter block that points at
// our own buffer; the native thunk copies or reads it. The returned FText is converted and
// not released (a small leak per call; see native/README.md).
std::string Widgets::loc(const std::string& id)
{
    if (id.empty()) return {};
    if (!e_.live(loc_library_) || !e_.live(loc_function_)) {
        const auto type = e_.find_class("PolarisUMGFunctionLibrary");
        loc_library_ = type ? e_.default_object(type) : ObjectRef{};
        loc_function_ = type ? e_.function(type, "GetLocalizeText") : ObjectRef{};
        if (!loc_library_ || !loc_function_) return {};
    }
    const Field* input{};
    const Field* output{};
    std::uint32_t size{};
    const auto params = e_.fields(loc_function_);
    for (const auto& field : params) {
        const bool parm = (field.flags & 0x80) != 0, ret = (field.flags & 0x400) != 0;
        if (parm && ret) output = &field;
        else if (parm && !input) input = &field;
        size = std::max(size, field.offset + field.size * field.count);
    }
    if (!input || !output || input->kind != Kind::String || size > 0x100) return {};
    std::wstring buffer = wide(id);
    if (buffer.empty()) return {};
    buffer.push_back(L'\0');
    alignas(16) std::uint8_t block[0x100]{};
    const ArrayHeader argument{reinterpret_cast<Address>(buffer.data()),
                               static_cast<std::int32_t>(buffer.size()),
                               static_cast<std::int32_t>(buffer.size())};
    std::memcpy(block + input->offset, &argument, sizeof argument);
    if (!e_.call(loc_library_, loc_function_, block)) return {};
    const auto result_address = reinterpret_cast<Address>(block + output->offset);
    if (output->kind == Kind::Text) return e_.text(result_address).value_or("");
    if (output->kind == Kind::String) {
        auto value = e_.string(result_address).value_or("");
        e_.release(reinterpret_cast<ArrayHeader*>(result_address)->data);
        return value;
    }
    return {};
}

std::optional<std::string> Widgets::string_field(ObjectRef object, std::string_view member, bool localise)
{
    const auto type = class_of(e_, object);
    const auto field = type ? e_.property(type, member) : std::nullopt;
    if (!field) return std::nullopt;
    std::optional<std::string> value;
    const auto at = object.address + field->offset;
    if (field->kind == Kind::String) value = e_.string(at);
    else if (field->kind == Kind::Text) value = e_.text(at);
    else if (field->kind == Kind::Name) {
        if (const auto id = t8::read<NameId>(at)) value = e_.name(*id);
    }
    if (localise && value && text::starts_with(*value, "TEXT_")) value = loc(*value);
    return value;
}

std::optional<bool> Widgets::call_bool(ObjectRef target, ObjectRef function, ObjectRef argument)
{
    const Field* input{};
    const Field* output{};
    std::uint32_t size{};
    const auto params = e_.fields(function);
    for (const auto& field : params) {
        const bool parm = (field.flags & 0x80) != 0, ret = (field.flags & 0x400) != 0;
        if (parm && ret) output = &field;
        else if (parm && !input) input = &field;
        size = std::max(size, field.offset + field.size * field.count);
    }
    if (!output || output->kind != Kind::Bool || size > 0x40) return std::nullopt;
    if (argument && (!input || input->kind != Kind::Object)) return std::nullopt;
    if (!argument && input) return std::nullopt;
    alignas(16) std::uint8_t block[0x40]{};
    if (argument) std::memcpy(block + input->offset, &argument.address, sizeof(Address));
    if (!e_.call(target, function, block)) return std::nullopt;
    return read_bool(*output, reinterpret_cast<Address>(block));
}

bool Widgets::animation_playing(ObjectRef widget, std::string_view member)
{
    const auto animation = e_.object_field(widget, member);
    if (!animation) return false;
    if (!e_.live(anim_function_)) {
        const auto type = e_.find_class("UserWidget");
        anim_function_ = type ? e_.function(type, "IsAnimationPlaying") : ObjectRef{};
        if (!anim_function_) return false;
    }
    return call_bool(widget, anim_function_, animation).value_or(false);
}

bool Widgets::in_viewport(ObjectRef widget)
{
    if (!e_.live(viewport_function_)) {
        const auto type = e_.find_class("UserWidget");
        viewport_function_ = type ? e_.function(type, "IsInViewport") : ObjectRef{};
        if (!viewport_function_) return false;
    }
    return call_bool(widget, viewport_function_, {}).value_or(false);
}

std::optional<bool> Widgets::bool_field(ObjectRef object, std::string_view member)
{
    const auto type = class_of(e_, object);
    const auto field = type ? e_.property(type, member) : std::nullopt;
    return field && e_.live(object) ? read_bool(*field, object.address) : std::nullopt;
}

std::optional<std::int64_t> Widgets::int_field(ObjectRef object, std::string_view member)
{
    const auto type = class_of(e_, object);
    const auto field = type ? e_.property(type, member) : std::nullopt;
    return field && e_.live(object) ? read_int(*field, object.address) : std::nullopt;
}

std::vector<ObjectRef> Widgets::all_of(std::string_view class_name, std::size_t limit)
{
    const auto type = e_.find_class(class_name);
    return type ? e_.instances(type, limit) : std::vector<ObjectRef>{};
}

}
