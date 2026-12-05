// Runs the cached name and type lookups against a small stand-in for the game's
// name pool and object table, and compares them with uncached reference versions.
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include "resonance/UnrealApi.hpp"
#include <array>
#include <cstddef>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <map>
#include <memory>
#include <string>
#include <vector>

using namespace resonance::unreal;

namespace {
constexpr std::uint64_t cast_class = 0x20, cast_package = 0x400000000;

void check(bool condition, const char* message) {
    if (!condition) {
        std::cerr << message << '\n';
        std::exit(1);
    }
}

// Name pool: entry 0 is None, as in the game. Numbered names print as Base_N.
std::vector<std::wstring> pool{L"None"};
unsigned native_finds{}, native_conversions{};

FName name(const std::wstring& text, std::uint32_t number = 0) {
    FName result;
    for (std::size_t i = 0; i < pool.size(); ++i) {
        if (pool[i] == text) result.ComparisonIndex = static_cast<std::uint32_t>(i);
    }
    if (!result.ComparisonIndex && text != L"None") {
        result.ComparisonIndex = static_cast<std::uint32_t>(pool.size());
        pool.push_back(text);
    }
    result.Number = number;
    return result;
}

std::wstring printed(FName value) {
    auto text = pool[value.ComparisonIndex];
    return value.Number ? text + L"_" + std::to_wstring(value.Number - 1) : text;
}

FName* find_name(FName* result, const wchar_t* text, int) {
    ++native_finds;
    // Like the game, store the number of "Base_N" even when Base is not in the pool.
    std::wstring base(text);
    *result = {};
    const auto split = base.find_last_of(L'_');
    if (split != std::wstring::npos && split + 1 < base.size() &&
        base.find_first_not_of(L"0123456789", split + 1) == std::wstring::npos) {
        result->Number = static_cast<std::uint32_t>(std::stoul(base.substr(split + 1))) + 1;
        base.resize(split);
    }
    for (std::size_t i = 1; i < pool.size(); ++i) {
        if (_wcsicmp(pool[i].c_str(), base.c_str()) == 0) result->ComparisonIndex = static_cast<std::uint32_t>(i);
    }
    return result;
}

struct NativeString { wchar_t* data; int count, capacity; };
NativeString* convert_name(const FName* value, NativeString* result) {
    ++native_conversions;
    const auto text = printed(*value);
    const auto count = text.size() + 1;
    result->data = static_cast<wchar_t*>(std::malloc(count * sizeof(wchar_t)));
    std::memcpy(result->data, text.c_str(), count * sizeof(wchar_t));
    result->count = result->capacity = static_cast<int>(count);
    return result;
}
void release(void*, void* pointer) { std::free(pointer); }

struct Object {
    alignas(16) std::array<std::byte, 0x100> data{};
    template<class T> T& at(std::size_t offset) { return *reinterpret_cast<T*>(data.data() + offset); }
    UObject* view() { return reinterpret_cast<UObject*>(data.data()); }
    UStruct* type() { return reinterpret_cast<UStruct*>(data.data()); }
};

struct Item { UObject* object; std::uint32_t flags; int cluster, serial, references; };
struct Chunks { Item** chunks; Item* preallocated; int capacity, count, chunk_capacity, chunk_count; };

std::array<Item, 4096> items{};
Item* chunk = items.data();
int object_count{};

void fill(Object& object, FName label, Object* type, Object* outer, std::uint64_t casts = 0) {
    object.at<FName>(0x18) = label;
    object.at<UObject*>(0x10) = type ? type->view() : nullptr;
    object.at<UObject*>(0x20) = outer ? outer->view() : nullptr;
    object.at<std::uint64_t>(0xd8) = casts;
}

std::vector<std::unique_ptr<Object>> storage;
Object& add(FName label, Object* type, Object* outer, std::uint64_t casts = 0) {
    auto& object = *storage.emplace_back(std::make_unique<Object>());
    fill(object, label, type, outer, casts);
    object.at<int>(0xc) = object_count;
    items[object_count] = {object.view(), 0, 0, object_count + 1, 0};
    ++object_count;
    return object;
}

void write_jump(std::uintptr_t address, void* target) {
    const auto page = reinterpret_cast<void*>(address);
    check(VirtualAlloc(page, 32, MEM_COMMIT, PAGE_EXECUTE_READWRITE) != nullptr, "commit stand-in function");
    std::array<unsigned char, 12> code{0x48, 0xb8, 0, 0, 0, 0, 0, 0, 0, 0, 0xff, 0xe0};
    std::memcpy(code.data() + 2, &target, sizeof target);
    std::memcpy(page, code.data(), code.size());
}

template<class T> T& image_data(std::uintptr_t address) {
    check(VirtualAlloc(reinterpret_cast<void*>(address), sizeof(T), MEM_COMMIT, PAGE_READWRITE) != nullptr,
        "commit stand-in data");
    return *reinterpret_cast<T*>(address);
}

// Uncached reference: the path rules without any reuse.
bool is_package(UObject* object) {
    if (!object || !object->GetClassPrivate()) return false;
    std::uint64_t casts{};
    std::memcpy(&casts, reinterpret_cast<std::byte*>(object->GetClassPrivate()) + 0xd8, sizeof casts);
    return (casts & cast_package) != 0;
}
std::wstring reference_path(UObject* object) {
    if (!object || !object->GetClassPrivate()) return {};
    std::wstring result = printed(object->GetNamePrivate());
    for (auto* outer = object->GetOuterPrivate(); outer; object = outer, outer = outer->GetOuterPrivate()) {
        const bool subobject = !is_package(outer) && is_package(outer->GetOuterPrivate());
        result = printed(outer->GetNamePrivate()) + (subobject ? L":" : L".") + result;
    }
    return result;
}

void same_path(Object& object, const char* message) {
    const auto expected = reference_path(object.view());
    // Twice, so that the second answer comes from the cache.
    for (int pass = 0; pass < 2; ++pass) {
        check(type_path(object.type()) == expected, message);
        check(object.view()->GetPathName() == expected, message);
        const auto full = object.view()->GetFullName();
        check(expected.empty() ? full.empty() : full.substr(full.find(L' ') + 1) == expected, message);
    }
}
}

int main() {
    Object loose;
    fill(loose, name(L"Loose"), &loose, nullptr);
    check(type_path(loose.type()).empty() && FName(L"Loose", FNAME_Find) == FName{},
        "look up nothing before the game image is bound");

    const auto image = reinterpret_cast<std::uintptr_t>(VirtualAlloc(nullptr, 0x9e00000, MEM_RESERVE, PAGE_READWRITE));
    check(image != 0, "reserve stand-in image");
    write_jump(image + 0x1371d00, reinterpret_cast<void*>(&find_name));
    write_jump(image + 0x1382f90, reinterpret_cast<void*>(&convert_name));
    std::array<void*, 10> allocator_slots{};
    allocator_slots[9] = reinterpret_cast<void*>(&release);
    void* allocator = allocator_slots.data();
    image_data<void*>(image + 0x9c95350) = &allocator;
    auto& table = image_data<Chunks>(image + 0x9d84dd0);
    table = {&chunk, nullptr, static_cast<int>(items.size()), 0, 1, 1};
    bind_exact_image(image);

    check(type_path(loose.type()) == L"Loose", "do not keep the empty path read before binding");
    check(type_path(nullptr).empty(), "a missing type has no path");

    auto& meta = add(name(L"Class"), nullptr, nullptr, cast_class);
    meta.at<UObject*>(0x10) = meta.view();
    auto& package_type = add(name(L"Package"), &meta, nullptr, cast_package);
    auto& function_type = add(name(L"Function"), &meta, nullptr, 0x80000);
    auto& engine = add(name(L"/Script/Engine"), &package_type, nullptr);
    auto& game = add(name(L"/Game/BP/Door"), &package_type, nullptr);
    meta.at<UObject*>(0x20) = engine.view();
    auto& actor = add(name(L"Actor"), &meta, &engine);
    auto& door = add(name(L"Door_C"), &meta, &game);
    auto& numbered = add(name(L"Door_C", 3), &meta, &game);
    door.at<UObject*>(0x40) = actor.view();
    numbered.at<UObject*>(0x40) = door.view();
    auto& open = add(name(L"Open"), &function_type, &door);
    auto& nested = add(name(L"Inner"), &meta, &open);

    same_path(engine, "package path");
    same_path(actor, "native class path");
    same_path(door, "Blueprint class path");
    same_path(numbered, "numbered Blueprint class path");
    same_path(open, "function path uses a colon");
    same_path(nested, "four-deep path is rebuilt but still exact");
    auto& other_package = add(name(L"/Game/BP/Other"), &package_type, nullptr);
    auto& other_door = add(name(L"Door_C"), &meta, &other_package);
    auto& other_open = add(name(L"Open"), &function_type, &other_door);
    auto& other_nested = add(name(L"Inner"), &meta, &other_open);
    same_path(other_nested, "four-deep paths with the same inner names stay distinct");
    check(type_path(door.type()) == L"/Game/BP/Door.Door_C", "expected Blueprint class text");
    check(type_path(open.type()) == L"/Game/BP/Door.Door_C:Open", "expected function text");
    check(&type_path(door.type()) == &type_path(door.type()), "second lookup reuses the text");

    // The same three names can need a different separator when the root is not a package.
    auto& plain_root = add(name(L"/Game/BP/Door"), &meta, nullptr);
    auto& plain_class = add(name(L"Door_C"), &meta, &plain_root);
    auto& plain_open = add(name(L"Open"), &function_type, &plain_class);
    same_path(plain_open, "separator follows the outer types");
    check(type_path(plain_open.type()) == L"/Game/BP/Door.Door_C.Open", "expected plain nested text");
    same_path(open, "separator is cached separately");

    // A type is unloaded and another one is built at the same address.
    fill(door, name(L"Chest_C"), &meta, &game);
    same_path(door, "address reused by another class");
    fill(door, name(L"Chest_C"), &meta, &engine);
    same_path(door, "address reused in another package");
    fill(door, name(L"Door_C"), nullptr, &game);
    same_path(door, "object without a class has no path");
    fill(door, name(L"Door_C"), &meta, &game);
    door.at<UObject*>(0x40) = actor.view();
    same_path(door, "original class again");
    fill(game, name(L"/Game/BP/Renamed"), &package_type, nullptr);
    same_path(door, "package renamed");
    same_path(open, "package renamed above a function");
    fill(game, name(L"/Game/BP/Door"), &package_type, nullptr);

    // A name that does not exist yet must be found once the game adds it.
    check(FName(L"Late", FNAME_Find) == FName{}, "unknown name");
    const auto late = name(L"Late");
    check(FName(L"Late", FNAME_Find) == late, "name added after a failed lookup");
    const auto finds = native_finds;
    check(FName(L"Late", FNAME_Find) == late && native_finds == finds, "known name is not searched again");
    check(FName(L"late", FNAME_Find) == late, "names ignore case, as in the game");
    check(late.ToString() == L"Late", "name text");

    // The same for a numbered object that is looked up before its level has loaded.
    table.count = object_count;
    const auto* sign_path = L"/Game/BP/Door.Sign_C_8";
    check(FName(L"Sign_C_8", FNAME_Find).ComparisonIndex == 0 &&
        !UObjectGlobals::StaticFindObject(sign_path), "numbered object is not loaded yet");
    auto& sign = add(name(L"Sign_C", 9), &door, &game);
    table.count = object_count;
    check(FName(L"Sign_C_8", FNAME_Find) == name(L"Sign_C", 9) &&
        UObjectGlobals::StaticFindObject(sign_path) == sign.view(), "find a numbered object once it has loaded");

    // Property addresses.
    Object field;
    field.at<int>(0x44) = 24;
    auto* property = reinterpret_cast<FProperty*>(field.data.data());
    check(sign.view()->GetValuePtr(property) == sign.data.data() + 24, "property address");
    field.at<int>(0x44) = -1;
    check(!sign.view()->GetValuePtr(property) && !sign.view()->GetValuePtr(nullptr), "reject an unusable property");
    const auto conversions = native_conversions;
    check(late.ToString() == L"Late" && native_conversions == conversions, "name text is converted once");

    // More names than the caches hold.
    for (int i = 0; i < 9000; ++i) {
        FName many = late;
        many.Number = static_cast<std::uint32_t>(i + 1);
        check(many.ToString() == L"Late_" + std::to_wstring(i), "name text past the cache limit");
    }
    same_path(door, "path after the name cache was emptied");
    for (int i = 0; i < 9000; ++i) {
        const auto text = L"Late_" + std::to_wstring(i);
        check(FName(text.c_str(), FNAME_Find).Number == static_cast<std::uint32_t>(i + 1), "name past the cache limit");
    }
    check(FName(L"Late", FNAME_Find) == late, "name after the lookup cache was emptied");

    // Object searches: subclasses, dead objects, order, and changes between frames.
    std::vector<UObject*> doors{sign.view()}, actors{sign.view()};
    for (int i = 0; i < 40; ++i) {
        auto& instance = add(name(L"Instance", static_cast<std::uint32_t>(i + 1)), i % 2 ? &door : i % 4 ? &numbered : &actor, &plain_root);
        if (i == 7) items[instance.at<int>(0xc)].flags = 0x20000000;
        else {
            actors.push_back(instance.view());
            if (i % 2 || i % 4) doors.push_back(instance.view());
        }
    }
    table.count = object_count;
    const auto found = [](const wchar_t* type) {
        std::vector<UObject*> result;
        UObjectGlobals::FindAllOf(type, result);
        return result;
    };
    {
        const ObjectFrame frame;
        check(found(L"Actor") == actors && found(L"Door_C") == doors, "find instances of a class and its subclasses");
        check(found(L"Actor") == actors && found(L"Door_C") == doors, "repeat searches in one frame");
        check(found(L"Missing").empty() && found(L"Function").empty(), "nothing to find");
        // An object destroyed after the frame's index was built is skipped.
        check(doors.back() == actors.back(), "the last instance is a door");
        items[object_count - 1].flags = 0x20000000;
        doors.pop_back();
        actors.pop_back();
        check(found(L"Actor") == actors && found(L"Door_C") == doors, "skip an object destroyed during the frame");
    }
    auto& added = add(name(L"Added"), &door, &plain_root);
    table.count = object_count;
    actors.push_back(added.view());
    doors.push_back(added.view());
    {
        const ObjectFrame frame;
        check(found(L"Door_C") == doors && found(L"Actor") == actors, "a new frame sees new objects");
    }
    door.at<UObject*>(0x40) = nullptr;
    check(found(L"Actor").size() < actors.size(), "class matches are not kept between frames");
    check(UObjectGlobals::StaticFindObject(L"/Game/BP/Door.Door_C") == door.view(), "find an object by path");
}
