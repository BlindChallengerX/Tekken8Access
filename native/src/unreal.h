// UE 5.2 reflection for Tekken 8, read from inside the game process.
// Adapted from Sparking Instinct's unreal.h by Buu420 (github.com/buu420/sparking-instinct),
// used with permission. Changes: engine anchors come from signature scans (engine.cpp), classes
// are found by walking GUObjectArray instead of StaticFindObject, and FText is read through
// KismetTextLibrary.Conv_TextToString.
#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace t8 {

using Address = std::uintptr_t;

struct NameId {
    std::uint32_t index{};
    std::uint32_t number{};
    bool operator==(const NameId&) const = default;
};

struct ArrayHeader {
    Address data{};
    std::int32_t count{};
    std::int32_t capacity{};
};

struct ObjectHeader {
    Address vtable{};
    std::uint32_t flags{};
    std::int32_t index{};
    Address type{};
    NameId name{};
    Address outer{};
};

struct ObjectRef {
    Address address{};
    std::int32_t index{-1};
    std::int32_t serial{};
    explicit operator bool() const { return address != 0; }
    bool operator==(const ObjectRef&) const = default;
};

enum class Kind {
    Unknown, Object, Class, WeakObject, SoftObject, Bool, Byte, Int8, Int16,
    Int32, Int64, UInt16, UInt32, UInt64, Float, Double, Enum, Name, String,
    Text, Array, Struct
};

struct Field {
    Address address{};
    Address child{};
    Kind kind{};
    std::uint32_t offset{};
    std::uint32_t size{};
    std::uint32_t count{};
    std::uint64_t flags{};
    std::uint8_t byte_offset{};
    std::uint8_t byte_mask{};
    std::uint8_t mask{};
    NameId name{};
};

// Addresses found by engine.cpp. process_event is UObject::ProcessEvent; gmalloc is the
// address of the GMalloc pointer (FMalloc::Free is vtable slot 0x40 on this build).
struct EngineApi {
    Address object_array{};
    Address name_pool{};
    Address gmalloc{};
    Address code_begin{};
    Address code_end{};
    void (*process_event)(Address object, Address function, void* params){};
};

bool guarded_copy(void* destination, Address source, std::size_t bytes) noexcept;

template<class T> std::optional<T> read(Address address) noexcept
{
    T value{};
    if (!guarded_copy(&value, address, sizeof value)) return std::nullopt;
    return value;
}

std::string utf8(std::wstring_view value);
std::wstring wide(std::string_view value);

class Unreal {
public:
    explicit Unreal(EngineApi api) : api_(api) {}
    bool readable() const;
    bool faulted() const { return faulted_; }

    ObjectRef capture(Address address) const;
    ObjectRef weak(std::int32_t index, std::int32_t serial) const;
    bool live(ObjectRef object) const;
    std::optional<ObjectHeader> inspect(ObjectRef object) const;
    std::string name(NameId id);
    std::string name_of(ObjectRef object);
    std::string class_name(ObjectRef object);
    std::string path_of(ObjectRef object);
    ObjectRef outer(ObjectRef object);
    ObjectRef super(ObjectRef type);
    bool is_a(ObjectRef object, ObjectRef type) const;
    bool is_class(ObjectRef object) const;
    // Class by short name ("WBP_UI_MainMenu_Menu_List_C"). New object slots are indexed
    // incrementally, so a class that loads later is found on a later call.
    ObjectRef find_class(std::string_view name);
    // Default object (CDO) of a class, e.g. Default__KismetTextLibrary.
    ObjectRef default_object(ObjectRef type);
    // Live instances of type or a subclass (no default objects), by walking the object array.
    std::vector<ObjectRef> instances(ObjectRef type, std::size_t limit);

    std::optional<Field> describe(Address address);
    std::optional<Field> property(ObjectRef type, std::string_view name);
    std::vector<Field> fields(ObjectRef owner);
    ObjectRef function(ObjectRef type, std::string_view name);
    bool call(ObjectRef target, ObjectRef function, void* params);
    // Object stored in an ObjectProperty of object.
    ObjectRef object_field(ObjectRef object, std::string_view member);
    // FText stored at value as UTF-8 (KismetTextLibrary.Conv_TextToString).
    std::optional<std::string> text(Address value);
    // Text of an FText property of object.
    std::optional<std::string> text_field(ObjectRef object, std::string_view member);
    std::optional<std::string> string(Address value) const;
    void release(Address allocation) noexcept;
    bool is_code(Address address) const;
    std::size_t indexed_objects() const { return indexed_; }

private:
    struct ObjectArray {
        Address chunks{};
        Address preallocated{};
        std::int32_t capacity{};
        std::int32_t count{};
        std::int32_t chunk_capacity{};
        std::int32_t chunk_count{};
    };
    struct Slot {
        Address object{};
        std::uint32_t flags{};
        std::int32_t cluster{};
        std::int32_t serial{};
        std::int32_t padding{};
    };
    struct Layout {
        ObjectRef owner{};
        bool properties_ready{};
        bool functions_ready{};
        std::unordered_map<std::string, Field> properties;
        std::unordered_map<std::string, ObjectRef> functions;
    };

    std::optional<ObjectArray> array() const;
    std::optional<Slot> slot(std::int32_t index) const;
    Address meta_class() const;
    bool derives(Address from, Address target) const;
    Layout& layout(ObjectRef owner);
    Kind kind(Address field_class);
    void index_classes();

    EngineApi api_;
    bool faulted_{};
    mutable Address meta_{};
    std::int32_t indexed_{};
    std::unordered_map<std::uint32_t, std::string> names_;
    std::unordered_map<Address, Kind> kinds_;
    std::unordered_map<std::string, ObjectRef> classes_;
    std::unordered_map<Address, Layout> layouts_;
    ObjectRef text_library_{};
    ObjectRef text_to_string_{};
};

}
