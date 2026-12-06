// Adapted from Sparking Instinct's unreal.cpp by Buu420 (github.com/buu420/sparking-instinct),
// used with permission. See unreal.h for what changed for Tekken 8.
#include "unreal.h"

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

#include <algorithm>
#include <cctype>
#include <climits>
#include <cstring>

namespace t8 {
namespace {
constexpr std::int32_t objects_per_chunk = 65536;
// FUObjectItem flags: Unreachable | PendingKill/Garbage | PendingConstruction ... (as Sparking Instinct)
constexpr std::uint32_t unavailable_slot = 0xbc200000;
// UObject flags: BeginDestroyed | FinishDestroyed | NeedLoad | WillBeLoaded | NewerVersionExists ...
constexpr std::uint32_t unavailable_object = 0x6001b400;
constexpr std::size_t max_classes = 65536;
constexpr std::size_t max_fields = 4096;
constexpr std::uint32_t freed_gmalloc_slot = 0x40;  // FMalloc::Free, see tools/find_engine2.py

template<class Function, class... Args>
bool guarded_call(Function function, Args... args) noexcept
{
    if (!function) return false;
    __try {
        function(args...);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

struct FieldHeader {
    Address vtable{};
    Address type{};
    Address owner{};
    std::uint64_t owner_flags{};
    Address next{};
    NameId name{};
    std::uint32_t object_flags{};
    std::uint32_t padding{};
    std::int32_t dimension{};
    std::int32_t size{};
    std::uint64_t flags{};
    std::uint16_t replication{};
    std::uint16_t replication_condition{};
    std::int32_t offset{};
};
static_assert(offsetof(FieldHeader, name) == 0x28);
static_assert(offsetof(FieldHeader, offset) == 0x4c);
static_assert(sizeof(ObjectHeader) == 0x28);
static_assert(sizeof(ArrayHeader) == 0x10);

constexpr std::pair<std::string_view, Kind> field_types[] = {
    {"ObjectProperty", Kind::Object}, {"ObjectPtrProperty", Kind::Object},
    {"ClassProperty", Kind::Class}, {"ClassPtrProperty", Kind::Class},
    {"WeakObjectProperty", Kind::WeakObject}, {"SoftObjectProperty", Kind::SoftObject},
    {"SoftClassProperty", Kind::SoftObject}, {"BoolProperty", Kind::Bool},
    {"ByteProperty", Kind::Byte}, {"Int8Property", Kind::Int8},
    {"Int16Property", Kind::Int16}, {"IntProperty", Kind::Int32},
    {"Int64Property", Kind::Int64}, {"UInt16Property", Kind::UInt16},
    {"UInt32Property", Kind::UInt32}, {"UInt64Property", Kind::UInt64},
    {"FloatProperty", Kind::Float}, {"DoubleProperty", Kind::Double},
    {"EnumProperty", Kind::Enum}, {"NameProperty", Kind::Name},
    {"StrProperty", Kind::String}, {"TextProperty", Kind::Text},
    {"ArrayProperty", Kind::Array}, {"StructProperty", Kind::Struct}
};
}

bool guarded_copy(void* destination, Address source, std::size_t bytes) noexcept
{
    if (!destination || source < 0x10000 || bytes > 8 * 1024 * 1024 ||
        source + bytes < source) return false;
    __try {
        std::memcpy(destination, reinterpret_cast<const void*>(source), bytes);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

std::string utf8(std::wstring_view value)
{
    if (value.empty() || value.size() > INT_MAX) return {};
    const auto count = static_cast<int>(value.size());
    const int bytes = WideCharToMultiByte(CP_UTF8, 0, value.data(), count, nullptr, 0, nullptr, nullptr);
    if (bytes <= 0) return {};
    std::string result(bytes, '\0');
    if (WideCharToMultiByte(CP_UTF8, 0, value.data(), count, result.data(), bytes,
                            nullptr, nullptr) != bytes) return {};
    return result;
}

std::wstring wide(std::string_view value)
{
    if (value.empty() || value.size() > INT_MAX) return {};
    const auto count = static_cast<int>(value.size());
    const int units = MultiByteToWideChar(CP_UTF8, 0, value.data(), count, nullptr, 0);
    if (units <= 0) return {};
    std::wstring result(units, L'\0');
    if (MultiByteToWideChar(CP_UTF8, 0, value.data(), count, result.data(), units) != units) return {};
    return result;
}

std::optional<Unreal::ObjectArray> Unreal::array() const
{
    const auto value = read<ObjectArray>(api_.object_array + 0x10);
    if (!value || !value->chunks || value->count <= 0 ||
        value->count > value->capacity || value->capacity > 16'777'216 ||
        value->chunk_count <= 0 || value->chunk_count > value->chunk_capacity ||
        value->chunk_capacity > 256 ||
        value->count > value->chunk_count * objects_per_chunk) return {};
    return value;
}

std::optional<Unreal::Slot> Unreal::slot(std::int32_t index) const
{
    static_assert(sizeof(Slot) == 0x18);
    const auto objects = array();
    if (!objects || index < 0 || index >= objects->count) return {};
    const auto chunk = read<Address>(objects->chunks + (index / objects_per_chunk) * sizeof(Address));
    if (!chunk || !*chunk) return {};
    return read<Slot>(*chunk + (index % objects_per_chunk) * sizeof(Slot));
}

bool Unreal::readable() const
{
    return !faulted_ && array().has_value() && meta_class() != 0;
}

// The class of every UClass is the UClass named "Class", and its own class is itself. Object 0
// is the CoreUObject package; its class (Package) is a UClass, so two hops reach "Class".
Address Unreal::meta_class() const
{
    if (meta_) return meta_;
    const auto first = slot(0);
    if (!first || !first->object) return 0;
    const auto package_class = read<Address>(first->object + 0x10).value_or(0);
    const auto meta = package_class ? read<Address>(package_class + 0x10).value_or(0) : 0;
    if (meta && read<Address>(meta + 0x10).value_or(0) == meta) meta_ = meta;
    return meta_;
}

ObjectRef Unreal::capture(Address address) const
{
    if (!address || (address & 7)) return {};
    const auto header = read<ObjectHeader>(address);
    if (!header || !header->type || (header->flags & unavailable_object)) return {};
    const auto item = slot(header->index);
    if (!item || item->object != address || (item->flags & unavailable_slot)) return {};
    return {address, header->index, item->serial};
}

// A serial of 0 means the engine never handed out a weak pointer to this slot; then the
// reference is checked by slot address only (a reused slot with the same address is rare).
ObjectRef Unreal::weak(std::int32_t index, std::int32_t serial) const
{
    if (serial < 0) return {};
    const auto item = slot(index);
    if (!item || item->serial != serial || !item->object ||
        (item->flags & unavailable_slot)) return {};
    const auto header = read<ObjectHeader>(item->object);
    if (!header || header->index != index || !header->type ||
        (header->flags & unavailable_object)) return {};
    return {item->object, index, serial};
}

bool Unreal::live(ObjectRef object) const
{
    return object && weak(object.index, object.serial) == object;
}

std::optional<ObjectHeader> Unreal::inspect(ObjectRef object) const
{
    return live(object) ? read<ObjectHeader>(object.address) : std::nullopt;
}

std::string Unreal::name(NameId id)
{
    auto found = names_.find(id.index);
    if (found == names_.end()) {
        const auto block_index = id.index >> 16;
        const auto offset = (id.index & 0xffff) * 2u;
        const auto current = read<std::uint32_t>(api_.name_pool + 8);
        const auto cursor = read<std::uint32_t>(api_.name_pool + 0x0c);
        constexpr std::uint32_t block_size = 0x20000;
        if (!current || !cursor || block_index > *current || block_index >= 8192) return {};
        const auto limit = block_index == *current ? *cursor : block_size;
        if (limit > block_size || offset + 2 > limit) return {};
        const auto block = read<Address>(api_.name_pool + 0x10 + block_index * 8);
        if (!block || !*block) return {};
        const auto entry = read<std::uint16_t>(*block + offset);
        if (!entry) return {};
        const auto length = *entry >> 6;
        const bool is_wide = (*entry & 1) != 0;
        if (!length || offset + 2 + length * (is_wide ? 2u : 1u) > limit) return {};

        std::string value;
        if (is_wide) {
            std::wstring characters(length, L'\0');
            if (!guarded_copy(characters.data(), *block + offset + 2, length * sizeof(wchar_t)))
                return {};
            value = utf8(characters);
        } else {
            value.resize(length);
            if (!guarded_copy(value.data(), *block + offset + 2, length)) return {};
            if (std::ranges::any_of(value, [](unsigned char ch) { return ch >= 0x80; })) {
                std::wstring characters;
                for (const unsigned char ch : value) characters.push_back(ch);
                value = utf8(characters);
            }
        }
        if (value.empty() || value.find('\0') != value.npos) return {};
        if (names_.size() >= 262144) names_.clear();
        found = names_.emplace(id.index, std::move(value)).first;
    }
    return id.number ? found->second + "_" + std::to_string(id.number - 1) : found->second;
}

std::string Unreal::name_of(ObjectRef object)
{
    const auto header = inspect(object);
    return header ? name(header->name) : std::string{};
}

std::string Unreal::class_name(ObjectRef object)
{
    const auto header = inspect(object);
    return header ? name_of(capture(header->type)) : std::string{};
}

std::string Unreal::path_of(ObjectRef object)
{
    std::vector<std::string> names;
    for (auto current = object; current && names.size() < 40;) {
        const auto header = inspect(current);
        if (!header) return {};
        auto segment = name(header->name);
        if (segment.empty()) return {};
        names.push_back(std::move(segment));
        if (!header->outer) {
            std::string path = names.back();
            for (auto i = names.size() - 1; i > 0; --i) {
                path += names.size() - i == 2 && path.starts_with('/') ? ':' : '.';
                path += names[i - 1];
            }
            return path;
        }
        current = capture(header->outer);
    }
    return {};
}

ObjectRef Unreal::outer(ObjectRef object)
{
    const auto header = inspect(object);
    return header ? capture(header->outer) : ObjectRef{};
}

bool Unreal::derives(Address from, Address target) const
{
    if (!target) return false;
    for (unsigned i = 0; from && i < 96; ++i) {
        if (from == target) return true;
        const auto parent = read<Address>(from + 0x40).value_or(0);
        if (parent == from) break;
        from = parent;
    }
    return false;
}

bool Unreal::is_a(ObjectRef object, ObjectRef type) const
{
    const auto header = inspect(object);
    return header && is_class(type) && derives(header->type, type.address);
}

bool Unreal::is_class(ObjectRef object) const
{
    const auto header = inspect(object);
    return header && derives(header->type, meta_class());
}

ObjectRef Unreal::super(ObjectRef type)
{
    if (!is_class(type)) return {};
    return capture(read<Address>(type.address + 0x40).value_or(0));
}

// Walk the object slots added since the last pass and remember every class and default
// object by name. Classes are rarely freed, so a slot pass is incremental; find_class falls
// back to a full pass (indexed_ = 0) when a name is still missing.
void Unreal::index_classes()
{
    const auto objects = array();
    const auto meta = meta_class();
    if (!objects || !meta) return;
    for (std::int32_t i = indexed_; i < objects->count; ++i) {
        const auto item = slot(i);
        if (!item || !item->object || (item->flags & unavailable_slot)) continue;
        const auto header = read<ObjectHeader>(item->object);
        if (!header || header->index != i || !header->type) continue;
        const bool is_class = derives(header->type, meta);
        if (!is_class && !(header->flags & 0x10)) continue;  // keep classes and RF_ClassDefaultObject
        auto key = name(header->name);
        if (key.empty()) continue;
        if (classes_.size() >= max_classes) classes_.clear();
        classes_.insert_or_assign(std::move(key), ObjectRef{item->object, i, item->serial});
    }
    indexed_ = objects->count;
}

ObjectRef Unreal::find_class(std::string_view short_name)
{
    const auto key = std::string(short_name);
    for (int pass = 0; pass < 2; ++pass) {
        const auto cached = classes_.find(key);
        if (cached != classes_.end() && live(cached->second) && is_class(cached->second))
            return cached->second;
        index_classes();
        const auto again = classes_.find(key);
        if (again != classes_.end() && live(again->second) && is_class(again->second))
            return again->second;
        indexed_ = 0;  // a freed slot may have been reused below the high-water mark
    }
    return {};
}

ObjectRef Unreal::default_object(ObjectRef type)
{
    const auto type_name = name_of(type);
    if (type_name.empty()) return {};
    const auto key = "Default__" + type_name;
    for (int pass = 0; pass < 2; ++pass) {
        const auto found = classes_.find(key);
        if (found != classes_.end() && live(found->second)) {
            const auto header = inspect(found->second);
            if (header && header->type == type.address) return found->second;
        }
        index_classes();
    }
    return {};
}

std::vector<ObjectRef> Unreal::instances(ObjectRef type, std::size_t limit)
{
    std::vector<ObjectRef> result;
    const auto objects = array();
    if (!objects || !is_class(type)) return result;
    for (std::int32_t i = 0; i < objects->count && result.size() < limit; ++i) {
        const auto item = slot(i);
        if (!item || !item->object || (item->flags & unavailable_slot)) continue;
        const auto header = read<ObjectHeader>(item->object);
        if (!header || header->index != i || (header->flags & (unavailable_object | 0x10))) continue;
        if (derives(header->type, type.address)) result.push_back({item->object, i, item->serial});
    }
    return result;
}

Kind Unreal::kind(Address field_class)
{
    const auto found = kinds_.find(field_class);
    if (found != kinds_.end()) return found->second;
    const auto id = read<NameId>(field_class);
    if (!id) return Kind::Unknown;
    const auto type = name(*id);
    const auto entry = std::ranges::find_if(field_types, [&](const auto& row) {
        return row.first == type;
    });
    const auto result = entry == std::end(field_types) ? Kind::Unknown : entry->second;
    if (result != Kind::Unknown) kinds_.emplace(field_class, result);
    return result;
}

std::optional<Field> Unreal::describe(Address address)
{
    const auto field = read<FieldHeader>(address);
    if (!field || !field->type || field->offset < 0 || field->offset > 0x100000 ||
        field->size <= 0 || field->size > 0x100000 ||
        field->dimension <= 0 || field->dimension > 4096) return {};
    Field result{address, 0, kind(field->type), static_cast<std::uint32_t>(field->offset),
                 static_cast<std::uint32_t>(field->size),
                 static_cast<std::uint32_t>(field->dimension), field->flags, 0, 0, 0, field->name};
    switch (result.kind) {
    case Kind::Array:
    case Kind::Struct:
    case Kind::Enum:
    case Kind::Object:
    case Kind::Class:
    case Kind::WeakObject:
    case Kind::SoftObject:
        result.child = read<Address>(address + 0x78).value_or(0);
        break;
    case Kind::Bool:
        result.byte_offset = read<std::uint8_t>(address + 0x79).value_or(0xff);
        result.byte_mask = read<std::uint8_t>(address + 0x7a).value_or(0);
        result.mask = read<std::uint8_t>(address + 0x7b).value_or(0);
        if (result.byte_offset >= result.size || !result.byte_mask ||
            (result.byte_mask & result.mask) != result.byte_mask) return {};
        break;
    default:
        break;
    }
    return result;
}

std::vector<Field> Unreal::fields(ObjectRef owner)
{
    std::vector<Field> result;
    if (!live(owner)) return result;
    auto current = read<Address>(owner.address + 0x50).value_or(0);
    const auto size = read<std::int32_t>(owner.address + 0x58).value_or(0);
    if (size < 0 || size > 0x100000) return result;
    for (std::size_t i = 0; current && i < max_fields; ++i) {
        const auto field = describe(current);
        if (field && field->offset + std::uint64_t(field->size) * field->count <=
                         static_cast<std::uint32_t>(size)) result.push_back(*field);
        const auto next = read<Address>(current + 0x20).value_or(0);
        if (next == current) break;
        current = next;
    }
    return result;
}

Unreal::Layout& Unreal::layout(ObjectRef owner)
{
    if (layouts_.size() >= 4096 && !layouts_.contains(owner.address)) layouts_.clear();
    auto& result = layouts_[owner.address];
    if (result.owner != owner) {
        result = {};
        result.owner = owner;
    }
    return result;
}

namespace {
// FName comparisons are case-insensitive in Unreal; the Lua mod's member names relied on that.
std::string lower(std::string_view value)
{
    std::string result(value);
    for (auto& ch : result) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
    return result;
}
}

std::optional<Field> Unreal::property(ObjectRef type, std::string_view member)
{
    const auto key = lower(member);
    for (unsigned depth = 0; type && depth < 96; ++depth) {
        auto& table = layout(type);
        if (!table.properties_ready) {
            for (const auto& field : fields(type)) {
                auto field_name = lower(name(field.name));
                if (!field_name.empty()) table.properties.try_emplace(std::move(field_name), field);
            }
            table.properties_ready = true;
        }
        const auto found = table.properties.find(key);
        if (found != table.properties.end()) return found->second;
        type = capture(read<Address>(type.address + 0x40).value_or(0));
    }
    return {};
}

ObjectRef Unreal::function(ObjectRef type, std::string_view member)
{
    const auto key = lower(member);
    for (unsigned depth = 0; type && depth < 96; ++depth) {
        auto& table = layout(type);
        if (!table.functions_ready) {
            auto child = read<Address>(type.address + 0x48).value_or(0);
            for (unsigned i = 0; child && i < max_fields; ++i) {
                auto value = capture(child);
                if (value && class_name(value) == "Function") {
                    auto child_name = lower(name_of(value));
                    if (!child_name.empty()) table.functions.try_emplace(std::move(child_name), value);
                }
                const auto next = read<Address>(child + 0x28).value_or(0);
                if (next == child) break;
                child = next;
            }
            table.functions_ready = true;
        }
        const auto found = table.functions.find(key);
        if (found != table.functions.end() && live(found->second)) return found->second;
        type = super(type);
    }
    return {};
}

bool Unreal::is_code(Address address) const
{
    return address >= api_.code_begin && address < api_.code_end;
}

bool Unreal::call(ObjectRef target, ObjectRef function, void* params)
{
    if (!readable() || !live(target) || !live(function) ||
        !is_code(read<Address>(function.address + 0xd8).value_or(0)) ||
        !is_a(target, outer(function))) return false;
    if (guarded_call(api_.process_event, target.address, function.address, params)) return true;
    faulted_ = true;
    return false;
}

ObjectRef Unreal::object_field(ObjectRef object, std::string_view member)
{
    const auto header = inspect(object);
    if (!header) return {};
    const auto field = property(capture(header->type), member);
    if (!field || field->kind != Kind::Object || field->size != sizeof(Address)) return {};
    return capture(read<Address>(object.address + field->offset).value_or(0));
}

std::optional<std::string> Unreal::text_field(ObjectRef object, std::string_view member)
{
    const auto header = inspect(object);
    if (!header) return {};
    const auto field = property(capture(header->type), member);
    if (!field || field->kind != Kind::Text) return {};
    return text(object.address + field->offset);
}

// FText -> FString through KismetTextLibrary.Conv_TextToString(InText). The FText bytes are
// copied into the parameter block without taking a reference; the native thunk only reads
// it, and the copy is never destroyed. The returned FString is freed through GMalloc.
std::optional<std::string> Unreal::text(Address value)
{
    if (!read<Address>(value).value_or(0)) return std::string{};
    if (!live(text_library_) || !live(text_to_string_)) {
        const auto type = find_class("KismetTextLibrary");
        text_library_ = default_object(type);
        text_to_string_ = function(type, "Conv_TextToString");
        if (!text_library_ || !text_to_string_) return {};
    }
    const auto params = fields(text_to_string_);
    const Field* input{};
    const Field* output{};
    std::uint32_t size{};
    for (const auto& field : params) {
        const auto field_name = name(field.name);
        if (field_name == "InText" && field.kind == Kind::Text) input = &field;
        if (field_name == "ReturnValue" && field.kind == Kind::String) output = &field;
        size = std::max(size, field.offset + field.size * field.count);
    }
    if (!input || !output || input->size != 0x18 || size > 0x100) return {};
    alignas(16) std::uint8_t block[0x100]{};
    if (!guarded_copy(block + input->offset, value, 0x18)) return {};
    if (!call(text_library_, text_to_string_, block)) return {};
    const auto address = reinterpret_cast<Address>(block + output->offset);
    auto result = string(address);
    release(reinterpret_cast<ArrayHeader*>(address)->data);
    return result;
}

std::optional<std::string> Unreal::string(Address value) const
{
    const auto array = read<ArrayHeader>(value);
    if (!array || array->count < 0 || array->count > 32768 ||
        array->capacity < array->count || (array->count && !array->data)) return {};
    if (!array->count) return std::string{};
    std::wstring text(array->count, L'\0');
    if (!guarded_copy(text.data(), array->data, array->count * sizeof(wchar_t)) ||
        text.back() != L'\0') return {};
    text.pop_back();
    if (text.find(L'\0') != text.npos) return {};
    auto result = utf8(text);
    if (!text.empty() && result.empty()) return {};
    return result;
}

void Unreal::release(Address allocation) noexcept
{
    if (!allocation) return;
    const auto malloc_object = read<Address>(api_.gmalloc).value_or(0);
    const auto vtable = malloc_object ? read<Address>(malloc_object).value_or(0) : 0;
    const auto free_function = vtable ? read<Address>(vtable + freed_gmalloc_slot).value_or(0) : 0;
    if (!is_code(free_function)) {
        faulted_ = true;
        return;
    }
    using Free = void (*)(Address, Address);
    if (!guarded_call(reinterpret_cast<Free>(free_function), malloc_object, allocation)) faulted_ = true;
}

}
