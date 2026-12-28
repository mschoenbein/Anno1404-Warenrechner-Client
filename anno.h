// Finds the numbers of inhabitants in the memory of a running Anno 1404 and answers the website.
// No Windows code in here, so test.cpp runs on every system.
#pragma once

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <cstring>
#include <functional>
#include <string>
#include <utility>
#include <vector>

// Copies memory of the game, false if it is not readable
using Read = std::function<bool(uint64_t address, void* to, size_t size)>;

enum class Status { Ok, GameNotRunning, AccessDenied, UnsupportedVersion, NoSavegame };

// Where the game keeps its numbers
struct Layout {
    uint64_t session = 0;   // address of the pointer to the loaded world
    uint64_t manager = 0;   // address of the pointer to the object that knows the active player, 0 = always the first player
    uint32_t active = 0;    // position of the active player in that object
    uint32_t total = 0;     // position of "int total[8]" in the world, directly followed by "int level[11][8]", 8 = players
    size_t pointer = 0;     // size of a pointer in the game
};

// The levels in the order of the clipboard text, with their number in the game:
// 0 Outlaw, 1 Beggar_on_street, 2 Beggar_in_hospice, 3 Ruin_of_ambassador, 4 Nomad, 5 Ambassador,
// 6 Ruin_of_peasant, 7 Peasant, 8 Citizen, 9 Patrician, 10 Nobleman
struct Level { const char* key; int number; };
const Level LEVELS[] = {{"bettler", 2}, {"bauern", 7}, {"buerger", 8}, {"patrizier", 9}, {"adlige", 10}, {"nomaden", 4}, {"gesandte", 5}};

struct Snapshot {
    Status status = Status::GameNotRunning;
    std::string game;       // "Anno 1404 Venedig 2.01.5010", empty without a game
    int residents[7] = {};  // in the order of LEVELS
};

// Position of the only place in the code that matches, -1 if there is none or more than one. Every "?" is any byte.
inline int64_t findOnce(const std::vector<uint8_t>& code, const char* pattern) {
    std::vector<int> bytes;
    for (const char* p = pattern; *p; p++) {
        if (*p == ' ') continue;
        if (*p == '?') { bytes.push_back(-1); continue; }
        bytes.push_back(std::stoi(std::string(p, 2), nullptr, 16));
        p++;
    }
    int64_t found = -1;
    for (size_t i = 0; i + bytes.size() <= code.size(); i++) {
        size_t n = 0;
        while (n < bytes.size() && (bytes[n] < 0 || bytes[n] == code[i + n])) n++;
        if (n < bytes.size()) continue;
        if (found >= 0) return -1;
        found = int64_t(i);
    }
    return found;
}

// Looks for the places in the program code that use the numbers, because the addresses differ between the versions.
// "base" is where the program was loaded, "version" its file version, for example "2.01.5010".
inline bool findLayout(const Read& read, uint64_t base, const std::string& version, Layout& at) {
    uint32_t pe = 0, size = 0, address = 0;
    uint16_t machine = 0, optionalHeader = 0;
    if (!read(base + 0x3C, &pe, 4) || !read(base + pe + 4, &machine, 2) || !read(base + pe + 20, &optionalHeader, 2)) return false;
    const uint64_t section = base + pe + 24 + optionalHeader;   // the first section holds the code
    if (!read(section + 8, &size, 4) || !read(section + 12, &address, 4) || size > 64 << 20) return false;
    std::vector<uint8_t> code(size);
    if (!read(base + address, code.data(), size)) return false;

    const bool x64 = machine == 0x8664;
    // The text on screen: loads both pointers one after the other
    const int64_t pointers = findOnce(code, x64 ? "48 8B 0D ???? 4C 8B 15 ???? 48 85 C9 74 ? 4D 85 D2 74 ? 49 8B CA E8"
                                                : "8B 35 ???? 8B 3D ???? 8B 44 24 ? 80 78 4C 00 0F 84");
    // Someone moves in or out: adds to the total and to the level (64 bit), or the function that returns both (32 bit)
    const int64_t table = findOnce(code, x64 ? "48 8B 0D ???? 48 85 C9 74 ? 44 8B 8F ?? 00 00 45 85 FF 7E 08 44 01 B4 B1 ???? 44 01 B4 91"
                                             : "83 F8 07 8B 54 24 04 77 ? 83 F9 FF 7F ? 8B 84 82 ???? C2 04 00 83 F9 0B 7D ? 8D 04 C8 8B 84 82");
    // Reads the number of the active player
    const int64_t active = findOnce(code, x64 ? "48 83 EC 28 48 63 81 ???? 83 F8 1E 77 ? 4C 8B 81"
                                              : "8B BF ???? 56 83 C9 FF 8B C7 E8");
    if (pointers >= 0 && table >= 0 && active >= 0) {
        const auto value = [&code](int64_t position) { uint32_t v; memcpy(&v, &code[size_t(position)], 4); return v; };
        const uint64_t here = base + address + uint64_t(pointers);
        // 64 bit code counts from the end of the instruction, 32 bit code holds the address itself
        if (x64) at = {here + 14 + int32_t(value(pointers + 10)), here + 7 + int32_t(value(pointers + 3)), value(active + 7), value(table + 28), 8};
        else at = {value(pointers + 2), value(pointers + 8), value(active + 2), value(table + 17), 4};
        return true;
    }

    // Old patch levels, no copy of these programs was at hand: addresses of the clients 0.3 and 0.4.1, which only knew the first player
    if (version == "1.02.2619") { at = {0x1160458, 0, 0, 0x7C58, 4}; return true; }
    if (version == "2.00.5008") { at = {0x12ABE30, 0, 0, 0x7C78, 4}; return true; }
    return false;
}

inline Status readResidents(const Read& read, const Layout& at, int (&residents)[7]) {
    // Address of the loaded world and number of the active player, -1 without a savegame: the pointers are 0 then
    const auto loaded = [&read, &at] {
        uint64_t world = 0, manager = 0;
        int32_t player = 0;
        const bool ok = read(at.session, &world, at.pointer) &&
                        (!at.manager || (read(at.manager, &manager, at.pointer) && read(manager + at.active, &player, 4)));
        return std::make_pair(world, ok ? player : -1);
    };
    for (int attempt = 0; attempt < 3; attempt++) {
        const auto now = loaded();
        const int32_t player = now.second;
        uint32_t table[12][8];
        if (player < 0 || player > 7 || !read(now.first + at.total, table, sizeof table)) return Status::NoSavegame;
        uint64_t sum = 0;       // unsigned, so negative numbers never add up
        for (int row = 2; row < 12; row++) sum += table[row][player];   // the game leaves the outlaws in row 1 out of the total
        // The game changed the numbers or loaded another savegame right now, or this is not the table
        if (sum != table[0][player] || loaded() != now) continue;
        if (!sum) return Status::NoSavegame;    // the table is empty while the game loads a savegame, 14 s with a big one
        for (int i = 0; i < 7; i++) residents[i] = int(table[LEVELS[i].number + 1][player]);
        return Status::Ok;
    }
    return Status::UnsupportedVersion;
}

// The website imports this text
inline std::string clipboardText(const Snapshot& s) {
    std::string text;
    for (int i = 0; i < 7; i++) text += (i ? ":" : "") + std::string(LEVELS[i].key) + "." + std::to_string(s.residents[i]);
    return text;
}

inline std::string json(const Snapshot& s) {
    switch (s.status) {
    case Status::GameNotRunning: return "{\"error\":\"game_not_running\"}";
    case Status::AccessDenied: return "{\"error\":\"access_denied\"}";
    case Status::UnsupportedVersion: return "{\"error\":\"unsupported_version\"}";
    case Status::NoSavegame: return "{\"error\":\"no_savegame\"}";
    case Status::Ok: break;
    }
    std::string text = "{\"game\":\"" + s.game + "\"";
    for (int i = 0; i < 7; i++) text += ",\"" + std::string(LEVELS[i].key) + "\":" + std::to_string(s.residents[i]);
    return text + "}";
}

// Answers one HTTP request. Only the website may ask, other pages in the same browser get nothing.
inline std::string respond(const std::string& request, const std::function<Snapshot()>& read) {
    std::string head = request.substr(0, request.find("\r\n\r\n") + 2);
    std::transform(head.begin(), head.end(), head.begin(), [](unsigned char c) { return char(std::tolower(c)); });
    for (const std::string origin : {"https://www.anno1404-rechner.de", "https://anno1404-rechner.de", "http://localhost:8181"}) {
        if (head.find("\r\norigin: " + origin + "\r\n") == std::string::npos) continue;
        const std::string headers = "\r\nAccess-Control-Allow-Origin: " + origin + "\r\nCache-Control: no-store\r\nConnection: close\r\n";
        if (request.rfind("OPTIONS /residents ", 0) == 0)
            return "HTTP/1.1 204 No Content" + headers + "Access-Control-Allow-Private-Network: true\r\n\r\n";
        if (request.rfind("GET /residents ", 0) == 0) {
            const std::string body = json(read());
            return "HTTP/1.1 200 OK" + headers + "Content-Type: application/json\r\nContent-Length: " + std::to_string(body.size()) + "\r\n\r\n" + body;
        }
        return "HTTP/1.1 404 Not Found" + headers + "Content-Length: 0\r\n\r\n";
    }
    return "HTTP/1.1 403 Forbidden\r\nConnection: close\r\nContent-Length: 0\r\n\r\n";
}
