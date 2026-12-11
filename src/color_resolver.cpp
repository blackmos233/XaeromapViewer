#include "xaero_viewer/color_resolver.hpp"

#include <algorithm>
#include <cctype>
#include <string>

namespace xaero_viewer {

namespace {

bool containsInsensitive(std::string_view hay, std::string_view needle) {
    if (needle.size() > hay.size()) return false;
    auto it = std::search(
        hay.begin(), hay.end(),
        needle.begin(), needle.end(),
        [](char a, char b) {
            return std::tolower(static_cast<unsigned char>(a)) ==
                   std::tolower(static_cast<unsigned char>(b));
        }
    );
    return it != hay.end();
}

BlockColorEntry fallbackModdedBlock(std::string_view name) {
    if (containsInsensitive(name, "water")) return {255, 255, 255, 180, TintType::Water};
    if (containsInsensitive(name, "lava")) return {217, 102, 25, 255, TintType::None};
    if (containsInsensitive(name, "sakura") || containsInsensitive(name, "cherry") || containsInsensitive(name, "pink"))
        return {224, 155, 188, 255, TintType::None};
    if (containsInsensitive(name, "autumn") || containsInsensitive(name, "maple") || containsInsensitive(name, "orange"))
        return {205, 118, 42, 255, TintType::None};
    if (containsInsensitive(name, "leaves") || containsInsensitive(name, "foliage") || containsInsensitive(name, "canopy"))
        return {138, 138, 138, 255, TintType::Foliage};
    if (containsInsensitive(name, "grass") || containsInsensitive(name, "fern") || containsInsensitive(name, "moss") || containsInsensitive(name, "clover"))
        return {146, 146, 146, 255, TintType::Grass};
    if (containsInsensitive(name, "snow")) return {245, 248, 252, 255, TintType::None};
    if (containsInsensitive(name, "ice") || containsInsensitive(name, "frost")) return {145, 185, 235, 220, TintType::None};
    if (containsInsensitive(name, "sand")) return {219, 207, 163, 255, TintType::None};
    if (containsInsensitive(name, "dirt") || containsInsensitive(name, "soil") || containsInsensitive(name, "mud") || containsInsensitive(name, "peat"))
        return {134, 96, 67, 255, TintType::None};
    if (containsInsensitive(name, "log") || containsInsensitive(name, "wood") || containsInsensitive(name, "plank") || containsInsensitive(name, "timber") || containsInsensitive(name, "bark"))
        return {154, 122, 82, 255, TintType::None};
    if (containsInsensitive(name, "deepslate") || containsInsensitive(name, "basalt") || containsInsensitive(name, "obsidian"))
        return {72, 72, 78, 255, TintType::None};
    if (containsInsensitive(name, "stone") || containsInsensitive(name, "cobble") || containsInsensitive(name, "rock") || containsInsensitive(name, "brick") || containsInsensitive(name, "slate"))
        return {128, 128, 128, 255, TintType::None};
    if (containsInsensitive(name, "flower") || containsInsensitive(name, "blossom") || containsInsensitive(name, "petal") || containsInsensitive(name, "lily"))
        return {210, 145, 175, 255, TintType::None};
    if (containsInsensitive(name, "mushroom") || containsInsensitive(name, "fungus"))
        return {175, 95, 85, 255, TintType::None};
    if (containsInsensitive(name, "nylium") || containsInsensitive(name, "netherrack") || containsInsensitive(name, "crimson"))
        return {120, 48, 48, 255, TintType::None};
    if (containsInsensitive(name, "end_") || containsInsensitive(name, "chorus") || containsInsensitive(name, "purpur"))
        return {210, 204, 152, 255, TintType::None};
    return {130, 130, 130, 255, TintType::None};
}

} // namespace

BlockColorEntry resolveBlockColor(std::string_view blockName) {
    const auto& table = getMinecraftBlockColors();
    if (auto it = table.find(blockName); it != table.end()) {
        return it->second;
    }
    return fallbackModdedBlock(blockName);
}

BiomeColorEntry resolveBiomeColor(std::string_view biomeName) {
    const auto& table = getMinecraftBiomeColors();
    if (auto it = table.find(biomeName); it != table.end()) {
        return it->second;
    }
    if (containsInsensitive(biomeName, "swamp") || containsInsensitive(biomeName, "marsh") || containsInsensitive(biomeName, "bog")) {
        if (auto it = table.find("minecraft:swamp"); it != table.end()) return it->second;
    }
    if (containsInsensitive(biomeName, "jungle") || containsInsensitive(biomeName, "rainforest") || containsInsensitive(biomeName, "tropics")) {
        if (auto it = table.find("minecraft:jungle"); it != table.end()) return it->second;
    }
    if (containsInsensitive(biomeName, "snow") || containsInsensitive(biomeName, "ice") || containsInsensitive(biomeName, "frozen") || containsInsensitive(biomeName, "glacier")) {
        if (auto it = table.find("minecraft:snowy_plains"); it != table.end()) return it->second;
    }
    if (containsInsensitive(biomeName, "desert") || containsInsensitive(biomeName, "dune")) {
        if (auto it = table.find("minecraft:desert"); it != table.end()) return it->second;
    }
    if (containsInsensitive(biomeName, "forest") || containsInsensitive(biomeName, "woods") || containsInsensitive(biomeName, "grove")) {
        if (auto it = table.find("minecraft:forest"); it != table.end()) return it->second;
    }
    if (auto it = table.find("minecraft:plains"); it != table.end()) {
        return it->second;
    }
    return {{145, 189, 89}, {119, 171, 47}, {63, 118, 228}};
}

Rgba8 applyBiomeTint(BlockColorEntry block, const BiomeColorEntry& biome) {
    Rgb tint{255, 255, 255};
    switch (block.tint) {
        case TintType::Grass: tint = biome.grass; break;
        case TintType::Foliage: tint = biome.foliage; break;
        case TintType::Water: tint = biome.water; break;
        case TintType::None: break;
    }
    return {
        static_cast<uint8_t>((static_cast<uint32_t>(block.r) * tint.r) / 255U),
        static_cast<uint8_t>((static_cast<uint32_t>(block.g) * tint.g) / 255U),
        static_cast<uint8_t>((static_cast<uint32_t>(block.b) * tint.b) / 255U),
        block.a
    };
}

} // namespace xaero_viewer
