#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include "resonance/EquipmentInput.hpp"
#include "resonance/EquipmentSpeech.hpp"
#include "resonance/Localization.hpp"
#include "resonance/Speech.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <span>
#include <string>
#include <utility>
#include <vector>

namespace resonance {
namespace {
using namespace unreal;

constexpr auto equipment_scene = L"/Game/UI/MainMenu/ActionEquip/WBP_ActionEquipmentLayout.WBP_ActionEquipmentLayout_C";
constexpr auto equipped_list = L"/Game/UI/MainMenu/ActionEquip/Widget/Equipped/WBP_UnitEquippedList.WBP_UnitEquippedList_C";
constexpr auto slot_root = L"/Game/UI/MainMenu/ActionEquip/Widget/Equipped/WBP_UnitEquippedActionEntryRoot.WBP_UnitEquippedActionEntryRoot_C";
constexpr auto item_entry = L"/Game/UI/MainMenu/ActionEquip/Widget/Equipped/WBP_UnitEquippedItemEntry.WBP_UnitEquippedItemEntry_C";
constexpr auto item_row = L"/Game/UI/MainMenu/ActionEquip/Widget/Equipped/WBP_UnitEquippedItem.WBP_UnitEquippedItem_C";
constexpr auto vision_row = L"/Game/UI/MainMenu/ActionEquip/Widget/Equipped/WBP_UnitEquippedVision.WBP_UnitEquippedVision_C";
constexpr auto skill_row = L"/Game/UI/MainMenu/ActionEquip/Widget/Equipped/WBP_UnitEquippedSkillEntry.WBP_UnitEquippedSkillEntry_C";
constexpr auto item_candidate = L"/Game/UI/MainMenu/ActionEquip/Widget/Equippable/WBP_UnitEquippableItemEntry.WBP_UnitEquippableItemEntry_C";
constexpr auto skill_candidate = L"/Game/UI/MainMenu/ActionEquip/Widget/Equippable/WBP_UnitEquippableSkillEntry.WBP_UnitEquippableSkillEntry_C";
constexpr auto vision_candidate = L"/Game/UI/MainMenu/ActionEquip/Widget/Equippable/WBP_UnitEquippableVisionEntry.WBP_UnitEquippableVisionEntry_C";
// The "E" mark (ST_UI_EquipMenu EquipEquippedMark) is painted by this overlay
// when the native candidate model reports IsEquipped.
constexpr auto equipped_overlay = L"/Game/UI/MainMenu/Equipment/Common/WBP_EquippedIconOverlay.WBP_EquippedIconOverlay_C";
// The unit status window compares the focused candidate: each stat row shows
// the value after equipping with an arrow image, and the HP/MP gauges show a
// previous/next pair.
constexpr auto unit_window = L"/Game/UI/Unit/Window/WBP_UnitWindow.WBP_UnitWindow_C";
constexpr auto stat_row = L"/Game/UI/Common/Info/Unit/SystemStatus/Detail/WBP_UnitParam_DetailEntry.WBP_UnitParam_DetailEntry_C";
constexpr auto stat_title = L"/Game/UI/Common/Info/Common/WBP_DetailStateEntry.WBP_DetailStateEntry_C";
constexpr auto vital_gauges = L"/Game/UI/Common/Unit/Status/WBP_FriendlyUnit_HPMPGauge.WBP_FriendlyUnit_HPMPGauge_C";
constexpr auto point_gauge = L"/Game/UI/Common/Info/Unit/SystemStatus/WBP_SystemUnitStatus_PointGauge.WBP_SystemUnitStatus_PointGauge_C";
constexpr auto current_max = L"/Game/UI/Common/Info/Unit/SystemStatus/WBP_StatusCurrentMax.WBP_StatusCurrentMax_C";
constexpr auto item_slot = L"/Script/mucha.CPP_VM_UnitEquippedItemSlot";
constexpr auto skill_slot = L"/Script/mucha.CPP_VM_UnitEquippedSkillSlot";
constexpr auto candidate_model = L"/Script/mucha.CPP_VM_UnitEquippableAction";
constexpr auto layout_model = L"/Script/mucha.CPP_VM_ActionEquipment";
constexpr auto unit_model = L"/Script/mucha.CPP_VM_UnitParam";
constexpr auto param_point = L"/Script/mucha.CPP_VM_UnitParamPoint";
constexpr auto unit_parameter = L"/Script/mucha.CPP_UnitParameter";
constexpr auto unit_library = L"/Script/mucha.Default__CPP_BFL_Unit";
constexpr auto button_path = L"/Script/EnhancedUI.CPP_WBP_ButtonPath";
constexpr auto text_block = L"/Script/UMG.TextBlock";
constexpr int max_slots = 64;

enum class EquipmentType : unsigned char { None, Weapon, Armor, Accessory, Vision };
enum class ActionCategory : unsigned char { None, Skill, Item };
struct ActionKey { unsigned char category; int id; };
static_assert(sizeof(ActionKey) == 8 && offsetof(ActionKey, id) == 4);
struct InventoryActionData { ActionKey key; int num; int owner; };
static_assert(sizeof(InventoryActionData) == 16 && offsetof(InventoryActionData, owner) == 12);
template<class T> struct NativeArray { T* data; int count, capacity; };
static_assert(sizeof(NativeArray<UObject*>) == 16);

std::wstring path(const UObject* object) {
    return object ? object->GetPathName() : std::wstring{};
}

std::string utf8(std::wstring_view text) {
    if (text.empty()) return {};
    const int length = static_cast<int>(text.size());
    const int bytes = WideCharToMultiByte(CP_UTF8, 0, text.data(), length, nullptr, 0, nullptr, nullptr);
    if (bytes <= 0) return {};
    std::string result(static_cast<std::size_t>(bytes), '\0');
    if (!WideCharToMultiByte(CP_UTF8, 0, text.data(), length, result.data(), bytes, nullptr, nullptr)) return {};
    return result;
}

bool live(UObject* object) { return UObjectGlobals::IsValidObjectForFindXOf(object); }

bool is(UObject* object, std::wstring_view expected) {
    if (!live(object)) return false;
    for (auto* type = static_cast<UStruct*>(object->GetClassPrivate()); type; type = type->GetSuperStruct())
        if (type_path(type) == expected) return true;
    return false;
}

FProperty* field(UStruct* type, const wchar_t* name, const wchar_t* kind, int size, int offset = -1) {
    auto* property = type->FindProperty(FName(name, FNAME_Find));
    if (!property || property->GetSize() != size || !property->field_class() ||
        property->field_class()->GetName() != kind) return nullptr;
    const auto found = property->GetOffset_Internal();
    if (found < 0 || found + size > type->GetPropertiesSize() || (offset >= 0 && found != offset)) return nullptr;
    return property;
}

template<class T>
std::optional<T> read(UObject* object, const wchar_t* name, const wchar_t* kind, int offset = -1) {
    if (!live(object)) return {};
    auto* p = field(object->GetClassPrivate(), name, kind, sizeof(T), offset);
    if (!p) return {};
    T out{};
    std::memcpy(&out, reinterpret_cast<const std::byte*>(object) + p->GetOffset_Internal(), sizeof(T));
    return out;
}

UObject* object(UObject* owner, const wchar_t* name, int offset = -1) {
    auto result = read<UObject*>(owner, name, L"ObjectProperty", offset);
    return result && live(*result) ? *result : nullptr;
}

bool visible(UObject* widget) {
    const auto visibility = read<unsigned char>(widget, L"Visibility", L"EnumProperty", 0xdc);
    const auto opacity = read<float>(widget, L"RenderOpacity", L"FloatProperty", 0xe0);
    return visibility && (*visibility == 0 || *visibility == 3 || *visibility == 4) &&
        opacity && *opacity > .01f;
}

// Visible text of a native text block, or nothing when the block is hidden.
std::optional<std::wstring> text_of(UObject* widget) {
    if (!visible(widget) || !is(widget, text_block)) return {};
    auto* text = field(widget->GetClassPrivate(), L"Text", L"TextProperty", 16);
    if (!text) return {};
    return reinterpret_cast<const FText*>(reinterpret_cast<const std::byte*>(widget) +
        text->GetOffset_Internal())->ToString();
}

std::optional<bool> get_bool(UObject* target, const wchar_t* function) {
    if (!live(target)) return {};
    auto* fn = target->GetFunctionByNameInChain(function);
    if (!fn || fn->GetParmsSize() != 1 || fn->GetPropertiesSize() < 1 || fn->GetPropertiesSize() > 512) return {};
    auto* result = field(fn, L"ReturnValue", L"BoolProperty", 1, 0);
    if (!result || result != fn->GetReturnProperty()) return {};
    alignas(16) std::array<std::byte, 512> storage{};
    target->ProcessEvent(fn, storage.data());
    return storage.front() != std::byte{};
}

// Argument-free native getters returning int, such as GetCompareDisplayPoint,
// which reads the point for the model's compare role (Ghidra 145238740).
std::optional<int> get_int(UObject* target, const wchar_t* function) {
    if (!live(target)) return {};
    auto* fn = target->GetFunctionByNameInChain(function);
    if (!fn || fn->GetParmsSize() != 4 || fn->GetPropertiesSize() < 4 || fn->GetPropertiesSize() > 512) return {};
    auto* result = field(fn, L"ReturnValue", L"IntProperty", 4, 0);
    if (!result || result != fn->GetReturnProperty()) return {};
    alignas(16) std::array<std::byte, 512> storage{};
    target->ProcessEvent(fn, storage.data());
    int value{};
    std::memcpy(&value, storage.data(), sizeof value);
    return value;
}

// CPP_BFL_Unit::GetUnitParameterAfterEquipped is the pure lookup the status
// window itself calls for each compared stat (Ghidra 14523fb00: base value plus
// the candidate's bonus minus the currently worn item's bonus, clamped).
std::optional<int> parameter_after_equip(int unit, unsigned char type, int item, int slot) {
    auto* library = UObjectGlobals::StaticFindObject(unit_library);
    if (!live(library) || path(library) != unit_library ||
        !(static_cast<std::uint32_t>(library->GetObjectFlags()) & 0x10u)) return {};
    auto* fn = library->GetFunctionByNameInChain(L"GetUnitParameterAfterEquipped");
    if (!fn || !fn->HasAnyFunctionFlags(static_cast<EFunctionFlags>(0x2000)) || fn->GetParmsSize() != 20 ||
        fn->GetPropertiesSize() < 20 || fn->GetPropertiesSize() > 512) return {};
    if (!field(fn, L"UnitId", L"IntProperty", 4, 0) || !field(fn, L"parameterType", L"EnumProperty", 1, 4) ||
        !field(fn, L"ItemId", L"IntProperty", 4, 8) || !field(fn, L"slotIdx", L"IntProperty", 4, 12)) return {};
    auto* result = field(fn, L"ReturnValue", L"IntProperty", 4, 16);
    if (!result || result != fn->GetReturnProperty()) return {};
    alignas(16) std::array<std::byte, 512> storage{};
    std::memcpy(storage.data(), &unit, sizeof unit);
    storage[4] = std::byte{type};
    std::memcpy(storage.data() + 8, &item, sizeof item);
    std::memcpy(storage.data() + 12, &slot, sizeof slot);
    library->ProcessEvent(fn, storage.data());
    int value{};
    std::memcpy(&value, storage.data() + 16, sizeof value);
    return value;
}

bool presented(const EquipmentReader& reader, UObject* root, UObject* target) {
    if (!reader.walk || !target) return false;
    bool found = false;
    reader.walk(root, [&](UObject* widget) { found = found || widget == target; });
    return found;
}

bool usable_entry(UObject* row) {
    return visible(row) && get_bool(row, L"GetIsEnabled").value_or(false) &&
        !get_bool(row, L"GetIsInvalid").value_or(false);
}

std::span<UObject* const> equipped_entries(UObject* menu, UObject* row, int index, int count) {
    auto* prop = field(menu->GetClassPrivate(), L"EntryList", L"ArrayProperty", 16);
    if (!prop) return {};
    auto* inner = static_cast<FArrayProperty*>(prop)->GetInner();
    if (!inner || !inner->field_class() || inner->field_class()->GetName() != L"ObjectProperty" ||
        inner->GetSize() != sizeof(UObject*)) return {};
    const auto list = read<NativeArray<UObject*>>(menu, L"EntryList", L"ArrayProperty");
    if (!list || !list->data || list->count != count || list->capacity < count || list->data[index] != row)
        return {};
    return {list->data, static_cast<std::size_t>(list->count)};
}

UObject* path_button(UObject* row) {
    return is(row, button_path) ? object(row, L"PathButton", 0x4a0) : nullptr;
}

UObject* slot_content(UObject* row) {
    return is(row, slot_root) ? path_button(row) : row;
}

std::optional<EquipmentType> item_slot_type(UObject* row) {
    if (!is(row, item_entry) && !is(row, item_row) && !is(row, vision_row)) return {};
    auto* vm = object(row, L"VM_UnitEquippedItemSlot");
    if (!is(vm, item_slot)) return {};
    return read<EquipmentType>(vm, L"EquipmentType", L"EnumProperty", 0x100);
}

std::optional<int> displayed_subslot(std::span<UObject* const> entries, EquipmentType kind, int focused) {
    // Number the matching slots in the live presentation list. Each slot
    // contributes its visible row type, independent of what it contains.
    int total = 0;
    int number = 0;
    for (std::size_t index = 0; index < entries.size(); ++index) {
        if (!visible(entries[index])) continue;
        auto* content = slot_content(entries[index]);
        if (!visible(content) || item_slot_type(content) != kind) continue;
        ++total;
        if (index == static_cast<std::size_t>(focused)) number = total;
    }
    return number > 0 && total > 1 ? std::optional{number} : std::nullopt;
}

std::string numbered(std::string_view key, std::optional<int> number) {
    auto label = tr(key);
    if (number && *number > 0) return trf("{0} {1}", {label, std::to_string(*number)});
    return label;
}

std::string slot_label(UObject* row, std::span<UObject* const> entries, int index) {
    row = slot_content(row);
    if (!usable_entry(row)) return {};
    const auto kind = item_slot_type(row);
    if (!kind) return {};
    if (*kind == EquipmentType::Weapon) return tr("Weapon");
    if (*kind == EquipmentType::Armor) return tr("Armor");
    if (*kind != EquipmentType::Accessory && *kind != EquipmentType::Vision) return {};
    return numbered(*kind == EquipmentType::Accessory ? "Accessory" : "Vision",
        displayed_subslot(entries, *kind, index));
}

std::string direct_row_text(UObject* row) {
    // Prefer the resolved visible Text_Name field for selected controls whose
    // names are rendered inside native button paths or named slots.
    for (int depth = 0; depth < 4 && visible(row); ++depth) {
        auto* name = object(row, L"Text_Name");
        if (visible(name)) {
            const auto result = text_of(name);
            if (!result) return {};
            return *result == L"Name" ? std::string{} : utf8(*result);
        }
        row = path_button(row);
    }
    return {};
}

void note(std::string_view topic, const std::string& details) {
    // One line per changed observation keeps live verification logs readable.
    static std::string last[2];
    auto& slot = last[topic == "compare" ? 1 : 0];
    if (slot == details) return;
    slot = details;
    log("EQUIP " + std::string(topic) + " " + details);
}

// The member whose portrait the row paints: every live unit model with that id
// must agree on the displayed name.
std::string unit_name(int unit) {
    if (unit <= 0) return {};
    std::vector<UObject*> models;
    UObjectGlobals::FindAllOf(L"CPP_VM_UnitParam", models);
    std::string name;
    for (auto* model : models) {
        if (!live(model) || (static_cast<std::uint32_t>(model->GetObjectFlags()) & (0x10u | 0x20u))) continue;
        if (read<int>(model, L"UnitId", L"IntProperty", 0x68) != unit) continue;
        auto* parameter = object(model, L"UnitParam", 0x70);
        if (!is(parameter, unit_parameter)) continue;
        auto* text = field(parameter->GetClassPrivate(), L"UnitName", L"TextProperty", 16, 0x288);
        if (!text) continue;
        auto value = utf8(reinterpret_cast<const FText*>(reinterpret_cast<const std::byte*>(parameter) +
            text->GetOffset_Internal())->ToString());
        if (value.empty()) continue;
        if (!name.empty() && name != value) return {};
        name = std::move(value);
    }
    return name;
}

std::optional<MenuSnapshot> candidate_snapshot(UObject* menu, UObject* focused, int index, int count,
    std::string_view displayed, const EquipmentReader& reader) {
    if (!visible(focused)) return {};
    auto* overlay = object(focused, L"WBP_EquippedIconOverlay");
    if (!is(overlay, equipped_overlay)) overlay = nullptr;
    // The row text without the overlay is the name, cost and quantity a sighted
    // player reads; the overlay only adds the game's own "E" mark.
    std::string name = overlay && reader.text ? reader.text(focused, overlay) : std::string(displayed);
    const bool mark = overlay && reader.text && !name.empty() && !displayed.empty() && name != displayed;
    if (name.empty()) name = direct_row_text(focused);
    if (name.empty()) return {};
    EquipmentCandidate candidate{name, mark, false, {}};
    int owner = 0;
    if (!candidate.equipped_mark) {
        // Another member's portrait replaces the mark when they wear this item.
        auto* icon = object(focused, L"WBP_UnitIcon");
        auto* vm = object(focused, L"EquippableActionVM");
        if (icon && presented(reader, focused, icon) && is(vm, candidate_model)) {
            candidate.owner_shown = true;
            const auto inventory = read<InventoryActionData>(vm, L"InventoryData", L"StructProperty", 0xc0);
            if (inventory) owner = inventory->owner;
            candidate.owner = unit_name(owner);
        }
    }
    auto label = equipment_candidate_label(candidate);
    note("candidate", "mark=" + std::to_string(candidate.equipped_mark) + " owner=" + std::to_string(owner) +
        (candidate.owner_shown ? "(" + candidate.owner + ")" : "") + " label=" + label);
    const bool enabled = get_bool(focused, L"GetIsEnabled").value_or(true);
    return MenuSnapshot{utf8(path(menu)), std::move(label), "", index, count, true, true, enabled};
}

std::optional<EquipmentComparisonStat> comparison_stat(UObject* row, const EquipmentReader& reader) {
    auto* value = object(row, L"Text_CurValue");
    auto* state = object(row, L"WBP_DetailStateEntry");
    auto* title = is(state, stat_title) ? object(state, L"CommonTextBlock_Title") : nullptr;
    if (!presented(reader, row, value) || !presented(reader, row, title)) return {};
    const auto shown = text_of(value);
    const auto label = text_of(title);
    if (!shown || shown->empty() || !label || label->empty()) return {};
    EquipmentComparisonStat result{utf8(*label), utf8(*shown)};

    auto* point = object(row, L"CPP_VM_UnitParamPoint");
    const auto type = read<unsigned char>(row, L"UnitParamType", L"EnumProperty");
    const auto unit = read<int>(row, L"UnitId", L"IntProperty");
    const auto item = read<int>(row, L"ItemId", L"IntProperty");
    const auto slot = read<int>(row, L"SlotIndex", L"IntProperty");
    if (!is(point, param_point) || !type || !unit || !item || !slot || *unit <= 0) return result;
    if (read<unsigned char>(point, L"ParamType", L"EnumProperty", 0xd8) != type) return result;
    const auto before = get_int(point, L"GetCompareDisplayPoint");
    const auto displayed = displayed_number(result.displayed_value);
    if (!before || *before < 0 || !displayed || *displayed < 0) return result;
    const auto after = parameter_after_equip(*unit, *type, *item, *slot);
    if (after && *after >= 0 && (*after == *displayed ||
            (*before == *displayed && presented(reader, row, object(row, L"Image"))))) {
        result.difference = static_cast<std::int64_t>(*after) - *before;
    }
    return result;
}

void comparison_vitals(UObject* gauges, int item, const EquipmentReader& reader,
        std::vector<EquipmentComparisonStat>& out) {
    auto* model = object(gauges, L"CPP_VM_UnitParam");
    if (!is(model, unit_model)) return;
    const auto unit = read<int>(model, L"UnitId", L"IntProperty", 0x68);
    if (!unit || *unit <= 0) return;
    constexpr std::array names{std::pair{L"WBP_Gauge_HP", L"HitPointVM"},
        std::pair{L"WBP_Gauge_MP", L"MagicPointVM"}};
    for (const auto& [gauge_name, point_name] : names) {
        auto* gauge = object(gauges, gauge_name);
        if (!is(gauge, point_gauge) || !presented(reader, gauges, gauge)) continue;
        if (read<int>(gauge, L"m_ItemID", L"IntProperty") != item) continue;
        const auto slot = read<int>(gauge, L"m_SlotIndex", L"IntProperty");
        if (!slot) continue;
        // Equipment shows the projected maximum on the regular HP/MP gauge.
        // Capture the displayed maximum and confirm it against the focused item.
        auto* values = object(gauge, L"WBP_StatusCurrentMax");
        if (!is(values, current_max) || !presented(reader, gauge, values)) continue;
        auto* value = object(values, L"Text_MaxValue");
        auto* label = object(gauge, L"Text_Title");
        if (!presented(reader, values, value) || !presented(reader, gauge, label)) continue;
        const auto shown = text_of(value);
        const auto title = text_of(label);
        if (!shown || !title || title->empty()) continue;
        const auto offset = shown->find_first_not_of(L" \t");
        if (offset == shown->npos) continue;
        auto number = std::wstring_view(*shown).substr(offset);
        if (number.starts_with(L'>')) number.remove_prefix(1);
        const auto first = number.find_first_not_of(L" \t");
        if (first == number.npos) continue;
        EquipmentComparisonStat stat{utf8(*title), utf8(number.substr(first))};
        const auto after = displayed_number(stat.displayed_value);
        auto* point = object(model, point_name);
        if (after && *after >= 0 && is(point, param_point)) {
            const auto type = read<unsigned char>(point, L"ParamType", L"EnumProperty", 0xd8);
            const auto before = read<int>(point, L"MaxPoint", L"IntProperty", 0xbc);
            if (type && before && *before >= 0 && parameter_after_equip(*unit, *type, item, *slot) == after)
                stat.difference = static_cast<std::int64_t>(*after) - *before;
        }
        out.push_back(std::move(stat));
    }
}
}

std::optional<MenuSnapshot> equipment_row_snapshot(UObject* scene, UObject* menu, UObject* focused,
    int index, int count, std::string_view displayed, const EquipmentReader& reader) {
    if (index < 0 || index >= count || !is(scene, equipment_scene) || !visible(scene) || !visible(menu)) return {};
    if (is(focused, item_candidate) || is(focused, skill_candidate))
        return candidate_snapshot(menu, focused, index, count, displayed, reader);
    if (count > max_slots || !usable_entry(focused)) return {};

    auto* content = slot_content(focused);
    if (is(content, skill_row) && usable_entry(content)) {
        auto* vm = object(content, L"VM_UnitEquippedSkillSlot");
        if (!is(vm, skill_slot)) return {};
        const auto slot = read<int>(vm, L"SlotIndex", L"IntProperty", 0xc0);
        if (!slot || *slot < 0 || *slot >= max_slots) return {};
        auto value = displayed.empty() ? direct_row_text(focused) : std::string(displayed);
        const auto action = read<ActionKey>(vm, L"ActionKey", L"StructProperty", 0x88);
        // Skill category 1 uses INDEX_NONE for a slot without an equipped ability.
        if (action && action->category == 1 && action->id == -1) value = tr("Empty");
        return MenuSnapshot{utf8(path(menu)), numbered("Ability slot", *slot + 1),
            std::move(value), index, count, true, true, true};
    }

    if (menu == object(scene, L"WBP_UnitEquippedList") && is(menu, equipped_list)) {
        const auto entries = equipped_entries(menu, focused, index, count);
        if (entries.empty()) return {};
        auto label = slot_label(focused, entries, index);
        if (label.empty()) return {};
        auto value = displayed.empty() ? direct_row_text(focused) : std::string(displayed);
        return MenuSnapshot{utf8(path(menu)), std::move(label), std::move(value), index, count, true, true, true};
    }

    // Vision candidates already read through the ordinary menu reader. Recover
    // only an actual blank focused candidate.
    if (!displayed.empty() || !is(focused, vision_candidate)) return {};
    auto name = direct_row_text(focused);
    if (name.empty()) return {};
    return MenuSnapshot{utf8(path(menu)), std::move(name), "", index, count, true, true, true};
}

std::optional<std::string> equipment_comparison(UObject* scene, UObject* focused, const EquipmentReader& reader) {
    if (!reader.walk || !is(scene, equipment_scene) || !visible(scene) || !is(focused, item_candidate)) return std::string{};
    auto* vm = object(focused, L"EquippableActionVM");
    const auto key = read<ActionKey>(vm, L"ActionKey", L"StructProperty", 0x88);
    if (!is(vm, candidate_model) || !key || key->category != static_cast<unsigned char>(ActionCategory::Item) ||
        key->id < 0) return std::string{};
    auto* window = object(scene, L"WBP_UnitWindow");
    if (!is(window, unit_window) || !visible(window)) return std::string{};
    // The layout model names the candidate the window is told to compare. Rows
    // that still show another item while this one is announced are a binding in
    // progress; rows that already show this item are read either way.
    auto* layout = object(scene, L"VM_ActionEquipment");
    const auto next = read<InventoryActionData>(layout, L"NextEquippedInventoryActionData", L"StructProperty", 0xbc);
    const bool announced = is(layout, layout_model) && next && next->key.category == key->category && next->key.id == key->id;
    std::vector<EquipmentComparisonStat> stats;
    int rows = 0;
    UObject* gauges = nullptr;
    reader.walk(window, [&](UObject* widget) {
        if (is(widget, stat_row)) {
            const auto item = read<int>(widget, L"ItemId", L"IntProperty");
            if (item != key->id) return;
            ++rows;
            if (auto stat = comparison_stat(widget, reader)) stats.push_back(std::move(*stat));
        } else if (is(widget, vital_gauges)) gauges = widget;
    });
    if (gauges && rows) comparison_vitals(gauges, key->id, reader, stats);
    const bool pending = announced && !rows;
    auto speech = equipment_comparison_speech(stats);
    note("compare", "item=" + std::to_string(key->id) + " announced=" + std::to_string(announced) +
        " rows=" + std::to_string(rows) + " pending=" + std::to_string(pending) + " speech=" + speech);
    if (pending) return std::nullopt;
    return speech;
}
}
