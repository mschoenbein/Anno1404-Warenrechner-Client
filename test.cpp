// Runs on every system: c++ -std=c++17 test.cpp -o test && ./test
// With paths of Anno4.exe, Addon.exe, Anno1404.exe or Anno1404Addon.exe it also checks the real games.
#include "anno.h"
#include "texts.h"

#include <cstdio>
#include <fstream>
#include <iterator>
#include <map>

static int failed = 0;

static void check(const std::string& name, bool ok) {
    if (!ok) failed++;
    printf("%s %s\n", ok ? "ok  " : "FAIL", name.c_str());
}

static bool contains(const std::string& text, const std::string& part) { return text.find(part) != std::string::npos; }

// Memory of a game, readable the same way as with ReadProcessMemory
struct Memory {
    std::map<uint64_t, std::vector<uint8_t>> regions;

    void put(uint64_t address, const void* from, size_t size) {
        auto region = std::prev(regions.upper_bound(address));
        memcpy(region->second.data() + (address - region->first), from, size);
    }
    void put32(uint64_t address, uint32_t value) { put(address, &value, 4); }

    Read reader() const {
        return [this](uint64_t address, void* to, size_t size) {
            auto region = regions.upper_bound(address);
            if (region == regions.begin()) return false;
            --region;
            const uint64_t offset = address - region->first;
            if (offset + size > region->second.size()) return false;
            memcpy(to, region->second.data() + offset, size);
            return true;
        };
    }
};

// The smallest program the client can take for a game. The code is copied from the real ones.
struct FakeGame : Memory {
    uint64_t base, session, manager;    // addresses of the two pointers
    uint64_t world = 0xA0000000, active = 0xB0000000;
    uint32_t total, player;
    size_t pointer;

    explicit FakeGame(bool x64) {
        base = x64 ? 0x7FF600000000 : 0x400000;
        session = base + 0x2100;
        manager = base + 0x2200;
        total = x64 ? 0xE9E4 : 0x7C78;
        player = x64 ? 0x134 : 0xEC;
        pointer = x64 ? 8 : 4;
        regions[base].resize(0x3000);
        regions[world].resize(0x10000);
        regions[active].resize(0x1000);
        put32(base + 0x3C, 0x80);
        put32(base + 0x80, 0x4550);                         // "PE"
        put32(base + 0x84, x64 ? 0x8664 : 0x14C);
        put32(base + 0x94, x64 ? 0xF0 : 0xE0);              // size of the optional header
        const uint64_t section = base + 0x98 + (x64 ? 0xF0 : 0xE0);
        put(section, ".text", 6);
        put32(section + 8, 0xF00);                          // size
        put32(section + 12, 0x1000);                        // address
        x64 ? code64() : code32();
        put(session, &world, pointer);
        put(manager, &active, pointer);
    }

    void code64() {
        const uint8_t pointers[] = {0x48, 0x8B, 0x0D, 0, 0, 0, 0, 0x4C, 0x8B, 0x15, 0, 0, 0, 0, 0x48, 0x85, 0xC9, 0x74, 0x49,
                                    0x4D, 0x85, 0xD2, 0x74, 0x44, 0x49, 0x8B, 0xCA, 0xE8};
        const uint8_t table[] = {0x48, 0x8B, 0x0D, 0, 0, 0, 0, 0x48, 0x85, 0xC9, 0x74, 0x28, 0x44, 0x8B, 0x8F, 0x20, 0x01, 0, 0,
                                 0x45, 0x85, 0xFF, 0x7E, 0x08, 0x44, 0x01, 0xB4, 0xB1, 0xE4, 0xE9, 0, 0, 0x44, 0x01, 0xB4, 0x91};
        const uint8_t index[] = {0x48, 0x83, 0xEC, 0x28, 0x48, 0x63, 0x81, 0x34, 0x01, 0, 0, 0x83, 0xF8, 0x1E, 0x77, 0x26, 0x4C, 0x8B, 0x81};
        put(base + 0x1100, pointers, sizeof pointers);
        put32(base + 0x1103, uint32_t(manager - (base + 0x1107)));
        put32(base + 0x110A, uint32_t(session - (base + 0x110E)));
        put(base + 0x1200, table, sizeof table);
        put(base + 0x1300, index, sizeof index);
    }

    void code32() {
        const uint8_t pointers[] = {0x8B, 0x35, 0, 0, 0, 0, 0x8B, 0x3D, 0, 0, 0, 0, 0x8B, 0x44, 0x24, 0x2C, 0x80, 0x78, 0x4C, 0, 0x0F, 0x84};
        const uint8_t table[] = {0x83, 0xF8, 0x07, 0x8B, 0x54, 0x24, 0x04, 0x77, 0x21, 0x83, 0xF9, 0xFF, 0x7F, 0x0A, 0x8B, 0x84, 0x82, 0x78, 0x7C, 0, 0,
                                 0xC2, 0x04, 0, 0x83, 0xF9, 0x0B, 0x7D, 0x0D, 0x8D, 0x04, 0xC8, 0x8B, 0x84, 0x82};
        const uint8_t index[] = {0x8B, 0xBF, 0xEC, 0, 0, 0, 0x56, 0x83, 0xC9, 0xFF, 0x8B, 0xC7, 0xE8};
        put(base + 0x1100, pointers, sizeof pointers);
        put32(base + 0x1102, uint32_t(session));
        put32(base + 0x1108, uint32_t(manager));
        put(base + 0x1200, table, sizeof table);
        put(base + 0x1300, index, sizeof index);
    }

    // Two players, numbers from a real savegame. The rows are the levels of the game.
    void loadSavegame(uint32_t activePlayer) {
        const uint32_t rows[12][2] = {{11744, 3114}, {0, 0}, {0, 0}, {823, 299}, {0, 0}, {465, 150}, {1225, 550}, {0, 0},
                                      {4926, 120}, {1110, 495}, {1675, 1500}, {1520, 0}};
        for (int row = 0; row < 12; row++)
            for (int i = 0; i < 2; i++) put32(world + total + 32 * row + 4 * i, rows[row][i]);
        put32(active + player, activePlayer);
    }

    Snapshot snapshot(const std::string& version = "") const {
        Snapshot result;
        Layout at;
        result.status = findLayout(reader(), base, version, at) ? readResidents(reader(), at, result.residents) : Status::UnsupportedVersion;
        return result;
    }
};

static bool equal(const Snapshot& s, std::vector<int> expected) {
    return s.status == Status::Ok && std::vector<int>(s.residents, s.residents + 7) == expected;
}

static void games() {
    for (bool x64 : {false, true}) {
        const std::string bits = x64 ? "64 bit: " : "32 bit: ";
        FakeGame game(x64);
        check(bits + "only zeros mean that the game is still loading", game.snapshot().status == Status::NoSavegame);
        game.loadSavegame(0);
        check(bits + "reads all seven levels", equal(game.snapshot(), {823, 4926, 1110, 1675, 1520, 465, 1225}));
        game.put32(game.world + game.total + 32, 1509);
        check(bits + "the total does not include outlaws", equal(game.snapshot(), {823, 4926, 1110, 1675, 1520, 465, 1225}));
        game.loadSavegame(1);
        check(bits + "reads the active player", equal(game.snapshot(), {299, 120, 495, 1500, 0, 150, 550}));
        game.put32(game.active + game.player, 8);
        check(bits + "no active player means no savegame", game.snapshot().status == Status::NoSavegame);

        game.loadSavegame(0);
        game.put32(game.world + game.total + 32 * 8, 4927);
        check(bits + "refuses numbers that do not add up", game.snapshot().status == Status::UnsupportedVersion);

        game.loadSavegame(0);
        game.put32(game.world + game.total + 32 * 8, uint32_t(-5));
        game.put32(game.world + game.total + 32 * 9, 1110 + 4926 + 5);
        check(bits + "refuses negative numbers", game.snapshot().status == Status::UnsupportedVersion);

        // Another savegame with another active player is loaded between two reads
        game.loadSavegame(0);
        const uint64_t next = 0xC0000000;
        game.regions[next] = game.regions[game.world];
        game.put32(next + game.total + 32 * 8 + 4, 700);
        game.put32(next + game.total + 4, 3114 - 120 + 700);
        Layout at;
        Snapshot switching;
        findLayout(game.reader(), game.base, "", at);
        const Read read = [&game, next](uint64_t address, void* to, size_t size) {
            const bool ok = game.reader()(address, to, size);
            if (address == game.session) {
                game.put(game.session, &next, game.pointer);
                game.put32(game.active + game.player, 1);
            }
            return ok;
        };
        switching.status = readResidents(read, at, switching.residents);
        check(bits + "does not mix two savegames", equal(switching, {299, 700, 495, 1500, 0, 150, 550}));

        game.loadSavegame(0);
        const uint64_t none = 0;
        game.put(game.session, &none, game.pointer);
        check(bits + "main menu means no savegame", game.snapshot().status == Status::NoSavegame);
        const uint64_t gone = 0x1000;
        game.put(game.session, &gone, game.pointer);
        check(bits + "a stale pointer means no savegame", game.snapshot().status == Status::NoSavegame);

        FakeGame twice(x64);
        twice.loadSavegame(0);
        std::vector<uint8_t> copy(0x40);
        twice.reader()(twice.base + 0x1100, copy.data(), copy.size());
        twice.put(twice.base + 0x1800, copy.data(), copy.size());
        check(bits + "refuses ambiguous code", twice.snapshot().status == Status::UnsupportedVersion);
    }
}

// Patch levels without a known copy of the program: fixed addresses, always player 0
static void oldPatchLevels() {
    const struct { const char* version; uint32_t pointer, total; } known[] = {{"1.02.2619", 0x1160458, 0x7C58}, {"2.00.5008", 0x12ABE30, 0x7C78}};
    for (const auto& k : known) {
        FakeGame game(false);
        game.regions[game.base].assign(0x1000000, 0);       // no known code at all
        FakeGame header(false);
        header.regions[header.base].resize(0x1000);
        game.put(game.base, header.regions[header.base].data(), 0x1000);
        game.total = k.total;
        game.loadSavegame(0);
        game.put(k.pointer, &game.world, 4);
        check(std::string("knows version ") + k.version, equal(game.snapshot(k.version), {823, 4926, 1110, 1675, 1520, 465, 1225}));
        check(std::string("unknown version instead of ") + k.version, game.snapshot("1.0.0").status == Status::UnsupportedVersion);
    }
}

static void texts() {
    Snapshot s;
    s.status = Status::Ok;
    s.game = "Anno 1404 Venedig 2.01.5010";
    const int numbers[] = {1405, 320, 2065, 2996, 2560, 810, 0};
    std::copy(numbers, numbers + 7, s.residents);
    check("clipboard text is the one the website imports",
          clipboardText(s) == "bettler.1405:bauern.320:buerger.2065:patrizier.2996:adlige.2560:nomaden.810:gesandte.0");
    check("json with numbers", json(s) == "{\"game\":\"Anno 1404 Venedig 2.01.5010\",\"bettler\":1405,\"bauern\":320,\"buerger\":2065,"
                                          "\"patrizier\":2996,\"adlige\":2560,\"nomaden\":810,\"gesandte\":0}");
    const std::pair<Status, const char*> errors[] = {{Status::GameNotRunning, "game_not_running"}, {Status::AccessDenied, "access_denied"},
                                                     {Status::UnsupportedVersion, "unsupported_version"}, {Status::NoSavegame, "no_savegame"}};
    for (const auto& e : errors) {
        s.status = e.first;
        check(std::string("json with error ") + e.second, json(s) == std::string("{\"error\":\"") + e.second + "\"}");
    }
}

static void languages() {
    const std::pair<const char*, int> known[] = {{"German", 0x07}, {"English", 0x09}, {"French", 0x0C}, {"Russian", 0x19}, {"Polish", 0x15},
                                                 {"Spanish", 0x0A}, {"Czech", 0x05}, {"Italian", 0x10}, {"Dutch", 0x13}, {"Ukrainian", 0x22}};
    for (const auto& k : known) {
        const Texts& t = textsFor(k.second);
        std::vector<const wchar_t*> all = {t.copy, t.copied, t.busy, t.notRunning, t.administrator, t.unsupported, t.noSavegame, t.ready, t.portInUse, t.venice};
        all.insert(all.end(), t.residents, t.residents + 7);
        check(std::string("complete in ") + k.first, t.language == k.second && std::all_of(all.begin(), all.end(), [](const wchar_t* text) { return text && *text; }));
    }
    check("English for every other language", textsFor(0x11).language == 0x09);
}

static void server() {
    int reads = 0;
    const auto read = [&reads] { reads++; Snapshot s; s.status = Status::NoSavegame; return s; };
    const auto ask = [&](const std::string& line, const std::string& headers) { return respond(line + " HTTP/1.1\r\nHost: 127.0.0.1:14041\r\n" + headers + "\r\n", read); };

    for (const std::string origin : {"https://www.anno1404-rechner.de", "https://anno1404-rechner.de", "http://localhost:8181"}) {
        const std::string answer = ask("GET /residents", "Origin: " + origin + "\r\n");
        check("answers " + origin, answer.rfind("HTTP/1.1 200 OK\r\n", 0) == 0 && contains(answer, "\r\nAccess-Control-Allow-Origin: " + origin + "\r\n") &&
                                   contains(answer, "\r\nContent-Length: 23\r\n") && contains(answer, "\r\n\r\n{\"error\":\"no_savegame\"}"));
    }
    check("header names in lower case", contains(ask("GET /residents", "origin: https://anno1404-rechner.de\r\n"), "200 OK"));

    const std::string preflight = ask("OPTIONS /residents", "Origin: https://www.anno1404-rechner.de\r\nAccess-Control-Request-Private-Network: true\r\n");
    check("allows the preflight request", preflight.rfind("HTTP/1.1 204 ", 0) == 0 && contains(preflight, "\r\nAccess-Control-Allow-Private-Network: true\r\n"));

    reads = 0;
    for (const std::string headers : {"", "Origin: https://example.com\r\n", "Origin: null\r\n", "Origin: https://www.anno1404-rechner.de.example.com\r\n",
                                      "Origin: http://www.anno1404-rechner.de\r\n", "Referer: https://www.anno1404-rechner.de\r\n"}) {
        const std::string answer = ask("GET /residents", headers);
        check("refuses " + (headers.empty() ? "a missing origin" : headers.substr(0, headers.size() - 2)),
              answer.rfind("HTTP/1.1 403 ", 0) == 0 && !contains(answer, "Access-Control"));
    }
    const std::string origin = "Origin: https://www.anno1404-rechner.de\r\n";
    check("refuses an origin after the headers", contains(respond("GET /residents HTTP/1.1\r\n\r\n\r\n" + origin, read), " 403 "));
    check("refuses other paths", contains(ask("GET /", origin), " 404 ") && contains(ask("GET /residents2", origin), " 404 "));
    check("refuses other methods", contains(ask("POST /residents", origin), " 404 "));
    check("refuses nonsense", contains(respond("", read), " 403 ") && contains(respond("\r\n\r\n", read), " 403 "));
    check("reads the game only for allowed requests", reads == 0);
}

// Loads a program the way Windows does and looks for the addresses found by hand
static void realGame(const char* path) {
    std::ifstream file(path, std::ios::binary);
    const std::vector<uint8_t> raw{std::istreambuf_iterator<char>(file), {}};
    const auto u16 = [&raw](size_t at) { uint16_t v = 0; memcpy(&v, &raw.at(at), 2); return v; };
    const auto u32 = [&raw](size_t at) { uint32_t v = 0; memcpy(&v, &raw.at(at), 4); return v; };
    const size_t pe = u32(0x3C), sections = pe + 24 + u16(pe + 20);
    const uint64_t base = 0x400000;     // the 32 bit games always run there, the others anywhere
    Memory memory;
    memory.regions[base].resize(u32(pe + 80));
    memory.put(base, raw.data(), 0x400);
    for (int i = 0; i < u16(pe + 6); i++) {
        const size_t s = sections + 40 * i;
        memory.put(base + u32(s + 12), &raw.at(u32(s + 20)), std::min(u32(s + 16), u32(s + 8)));
    }
    Layout at;
    const bool found = findLayout(memory.reader(), base, "", at);
    const Layout known[] = {{base + 0x2097040, base + 0x207BAB0, 0x134, 0xE9E4, 8}, {base + 0x1F12858, base + 0x1EF7390, 0x134, 0xE9D4, 8},
                            {0x12D92D8, 0x12D92E8, 0xEC, 0x7C78, 4}, {0x1187E98, 0x1187EA8, 0xEC, 0x7C58, 4}};
    bool expected = false;
    for (const Layout& k : known)
        expected |= at.session == k.session && at.manager == k.manager && at.active == k.active && at.total == k.total && at.pointer == k.pointer;
    check(std::string("real game ") + path, found && expected);
}

int main(int count, char** paths) {
    games();
    oldPatchLevels();
    texts();
    languages();
    server();
    for (int i = 1; i < count; i++) realGame(paths[i]);
    printf(failed ? "%d FAILED\n" : "all ok\n", failed);
    return failed != 0;
}
