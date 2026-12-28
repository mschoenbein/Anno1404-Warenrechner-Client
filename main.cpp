// The window and the local web server for the website. Finding the numbers in the game is up to anno.h.
#define NOMINMAX
#define WIN32_LEAN_AND_MEAN

#include <winsock2.h>
#include <windows.h>
#include <tlhelp32.h>

#include <mutex>
#include <thread>

#include "anno.h"

#pragma comment(lib, "ws2_32")
#pragma comment(lib, "version")
#pragma comment(linker, "\"/manifestdependency:type='win32' name='Microsoft.Windows.Common-Controls' version='6.0.0.0' " \
                        "processorArchitecture='*' publicKeyToken='6595b64144ccf1df' language='*'\"")

const wchar_t CLASS_NAME[] = L"Anno1404WarenrechnerClient";
const u_short PORT = 14041;     // the website knows it, too
const UINT_PTR REFRESH = 1, COPIED = 2;     // timers

const struct { const wchar_t* program; const char* name; } GAMES[] = {
    {L"Anno1404Addon.exe", "Anno 1404 Venedig History Edition"},
    {L"Anno1404.exe", "Anno 1404 History Edition"},
    {L"Addon.exe", "Anno 1404 Venedig"},
    {L"Anno4.exe", "Anno 1404"},
};

const wchar_t* say(const wchar_t* german, const wchar_t* english) {
    static const bool isGerman = PRIMARYLANGID(GetUserDefaultUILanguage()) == LANG_GERMAN;
    return isGerman ? german : english;
}

// "2.01.5010" out of the properties of a program file, written like in the game
std::string fileVersion(const wchar_t* path) {
    std::vector<BYTE> data(GetFileVersionInfoSizeW(path, nullptr));
    VS_FIXEDFILEINFO* info = nullptr;
    UINT size = 0;
    if (data.empty() || !GetFileVersionInfoW(path, 0, DWORD(data.size()), data.data()) ||
        !VerQueryValueW(data.data(), L"\\", reinterpret_cast<void**>(&info), &size)) return "";
    char text[24];
    snprintf(text, sizeof text, "%d.%02d.%d", HIWORD(info->dwFileVersionMS), LOWORD(info->dwFileVersionMS), HIWORD(info->dwFileVersionLS));
    return text;
}

Read memoryOf(HANDLE process) {
    return [process](uint64_t address, void* to, size_t size) {
        SIZE_T done = 0;
        return ReadProcessMemory(process, reinterpret_cast<const void*>(address), to, size, &done) && done == size;
    };
}

// Opens the first running game that has a known layout. Only asks for the right to read.
Status openGame(HANDLE& process, std::string& name, Layout& layout) {
    Status status = Status::GameNotRunning;
    const HANDLE processes = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    PROCESSENTRY32W entry = {};
    entry.dwSize = sizeof entry;
    for (BOOL more = Process32FirstW(processes, &entry); more && !process; more = Process32NextW(processes, &entry)) {
        for (const auto& game : GAMES) {
            if (_wcsicmp(entry.szExeFile, game.program) != 0) continue;
            process = OpenProcess(PROCESS_VM_READ | SYNCHRONIZE, FALSE, entry.th32ProcessID);
            if (!process) {
                status = Status::AccessDenied;
                break;
            }
            MODULEENTRY32W program = {};
            program.dwSize = sizeof program;
            const HANDLE modules = CreateToolhelp32Snapshot(TH32CS_SNAPMODULE | TH32CS_SNAPMODULE32, entry.th32ProcessID);
            Module32FirstW(modules, &program);
            CloseHandle(modules);
            const std::string version = fileVersion(program.szExePath);
            name = game.name + (" " + version);
            status = Status::Ok;
            if (!findLayout(memoryOf(process), reinterpret_cast<uint64_t>(program.modBaseAddr), version, layout)) {
                status = Status::UnsupportedVersion;
                CloseHandle(process);
                process = nullptr;
            }
            break;
        }
    }
    CloseHandle(processes);
    return status;
}

// Used by the window and by the server
Snapshot readGame() {
    static std::mutex busy;
    static HANDLE process = nullptr;
    static std::string name;
    static Layout layout;

    const std::lock_guard<std::mutex> lock(busy);
    if (process && WaitForSingleObject(process, 0) != WAIT_TIMEOUT) {   // the game has ended
        CloseHandle(process);
        process = nullptr;
    }
    Snapshot result;
    if (!process) {
        name.clear();
        result.status = openGame(process, name, layout);
    }
    if (process) result.status = readResidents(memoryOf(process), layout, result.residents);
    result.game = name;
    return result;
}

// Waits for the website, only reachable from this computer. INVALID_SOCKET if another program uses the port.
SOCKET listenLocally() {
    WSADATA data;
    WSAStartup(MAKEWORD(2, 2), &data);
    const SOCKET listener = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    const BOOL yes = TRUE;
    setsockopt(listener, SOL_SOCKET, SO_EXCLUSIVEADDRUSE, reinterpret_cast<const char*>(&yes), sizeof yes);
    sockaddr_in address = {};
    address.sin_family = AF_INET;
    address.sin_port = htons(PORT);
    address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    if (bind(listener, reinterpret_cast<const sockaddr*>(&address), sizeof address) == 0 && listen(listener, SOMAXCONN) == 0) return listener;
    closesocket(listener);
    return INVALID_SOCKET;
}

void answer(SOCKET browser) {
    // Browsers connect first, then ask the user for permission and only then send the request
    const DWORD timeout = 120000;   // milliseconds
    setsockopt(browser, SOL_SOCKET, SO_RCVTIMEO, reinterpret_cast<const char*>(&timeout), sizeof timeout);
    std::string request;
    char part[1024];
    while (request.size() < 16384 && request.find("\r\n\r\n") == std::string::npos) {
        const int size = recv(browser, part, sizeof part, 0);
        if (size <= 0) break;
        request.append(part, size_t(size));
    }
    if (request.find("\r\n\r\n") != std::string::npos) {
        const std::string response = respond(request, readGame);
        send(browser, response.data(), int(response.size()), 0);
    }
    closesocket(browser);
}

void serve(SOCKET listener) {
    for (;;) {
        const SOCKET browser = accept(listener, nullptr, nullptr);
        if (browser == INVALID_SOCKET) Sleep(100);
        else std::thread(answer, browser).detach();
    }
}

bool copyToClipboard(HWND window, const std::string& text) {
    if (!OpenClipboard(window)) return false;
    EmptyClipboard();
    bool copied = false;
    if (const HGLOBAL memory = GlobalAlloc(GMEM_MOVEABLE, text.size() + 1)) {
        memcpy(GlobalLock(memory), text.c_str(), text.size() + 1);
        GlobalUnlock(memory);
        copied = SetClipboardData(CF_TEXT, memory) != nullptr;     // Windows owns the memory from now on
        if (!copied) GlobalFree(memory);
    }
    CloseClipboard();
    return copied;
}

std::wstring describe(const Snapshot& s, bool serving) {
    const std::wstring game(s.game.begin(), s.game.end());
    switch (s.status) {
    case Status::GameNotRunning:
        return say(L"Anno 1404 läuft nicht.\r\n\r\nStarte das Spiel und lade einen Spielstand.",
                   L"Anno 1404 is not running.\r\n\r\nStart the game and load a savegame.");
    case Status::AccessDenied:
        return say(L"Anno 1404 läuft als Administrator.\r\n\r\nSchließe dieses Programm und starte es auch als Administrator.",
                   L"Anno 1404 is running as administrator.\r\n\r\nClose this program and run it as administrator, too.");
    case Status::UnsupportedVersion:
        return game + say(L"\r\n\r\nDiese Version wird nicht unterstützt.", L"\r\n\r\nThis version is not supported.");
    case Status::NoSavegame:
        return game + say(L"\r\n\r\nEs gibt noch keine Einwohner. Lade einen Spielstand oder beginne ein neues Spiel.",
                          L"\r\n\r\nThere are no inhabitants yet. Load a savegame or start a new game.");
    case Status::Ok:
        break;
    }
    const wchar_t* names[] = {say(L"Bettler", L"Beggars"), say(L"Bauern", L"Peasants"), say(L"Bürger", L"Citizens"), say(L"Patrizier", L"Patricians"),
                              say(L"Adlige", L"Noblemen"), say(L"Nomaden", L"Nomads"), say(L"Gesandte", L"Envoys")};
    std::wstring text = game + L"\r\n\r\n";
    for (int i = 0; i < 7; i++) text += std::wstring(names[i]) + L":\t" + std::to_wstring(s.residents[i]) + L"\r\n";
    return text + (serving ? say(L"\r\nanno1404-rechner.de kann diese Zahlen jetzt abrufen.", L"\r\nanno1404-rechner.de can fetch these numbers now.")
                           : say(L"\r\nPort 14041 ist belegt, anno1404-rechner.de kann diese Zahlen nicht abrufen. Kopieren geht trotzdem.",
                                 L"\r\nPort 14041 is in use, so anno1404-rechner.de cannot fetch these numbers. Copying still works."));
}

LRESULT CALLBACK WndProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam) {
    static HWND button, text;
    static bool serving;
    static Snapshot latest;
    static std::wstring shown;
    const wchar_t* copyLabel = say(L"Bewohner in die Zwischenablage kopieren", L"Copy the numbers to the clipboard");

    switch (message) {
    case WM_CREATE: {
        const HDC screen = GetDC(nullptr);
        const int dpi = GetDeviceCaps(screen, LOGPIXELSY);
        ReleaseDC(nullptr, screen);
        const auto px = [dpi](int size) { return MulDiv(size, dpi, 96); };
        SetWindowPos(window, nullptr, 0, 0, px(460), px(330), SWP_NOMOVE | SWP_NOZORDER);
        RECT area;
        GetClientRect(window, &area);
        const int gap = px(16), width = area.right - 2 * gap;
        button = CreateWindowExW(0, L"BUTTON", copyLabel, WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_DEFPUSHBUTTON,
                                 gap, gap, width, px(32), window, reinterpret_cast<HMENU>(IDOK), nullptr, nullptr);
        text = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", nullptr, WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_MULTILINE | ES_READONLY,
                               gap, gap + px(44), width, area.bottom - 2 * gap - px(44), window, nullptr, nullptr, nullptr);
        NONCLIENTMETRICSW metrics = {};
        metrics.cbSize = sizeof metrics;
        SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof metrics, &metrics, 0);
        const HFONT font = CreateFontIndirectW(&metrics.lfMessageFont);
        for (const HWND control : {button, text}) SendMessageW(control, WM_SETFONT, reinterpret_cast<WPARAM>(font), FALSE);

        const UINT column = 60;
        SendMessageW(text, EM_SETTABSTOPS, 1, reinterpret_cast<LPARAM>(&column));

        const SOCKET listener = listenLocally();
        serving = listener != INVALID_SOCKET;
        if (serving) std::thread(serve, listener).detach();
        SetTimer(window, REFRESH, 1000, nullptr);
        SendMessageW(window, WM_TIMER, REFRESH, 0);
        return 0;
    }
    case WM_TIMER:
        if (wParam == COPIED) {
            KillTimer(window, COPIED);
            SetWindowTextW(button, copyLabel);
            return 0;
        }
        latest = readGame();
        EnableWindow(button, latest.status == Status::Ok);
        if (const std::wstring now = describe(latest, serving); now != shown) {
            shown = now;
            SetWindowTextW(text, shown.c_str());
        }
        return 0;
    case WM_COMMAND:
        if (LOWORD(wParam) == IDOK && latest.status == Status::Ok) {
            SetWindowTextW(button, copyToClipboard(window, clipboardText(latest)) ? say(L"Kopiert", L"Copied")
                                                                                  : say(L"Zwischenablage belegt, bitte noch einmal", L"Clipboard is busy, please try again"));
            SetTimer(window, COPIED, 1500, nullptr);
        }
        return 0;
    case WM_SETFOCUS:
        SetFocus(button);
        return 0;
    case WM_DESTROY:
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(window, message, wParam, lParam);
}

int APIENTRY wWinMain(_In_ HINSTANCE instance, _In_opt_ HINSTANCE, _In_ LPWSTR, _In_ int show) {
    CreateMutexW(nullptr, FALSE, CLASS_NAME);
    if (GetLastError() == ERROR_ALREADY_EXISTS) {   // started twice: show the first one
        const HWND first = FindWindowW(CLASS_NAME, nullptr);
        ShowWindow(first, SW_RESTORE);
        SetForegroundWindow(first);
        return 0;
    }

    WNDCLASSW type = {};
    type.lpfnWndProc = WndProc;
    type.hInstance = instance;
    type.lpszClassName = CLASS_NAME;
    type.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    type.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_BTNFACE + 1);
    RegisterClassW(&type);
    const HWND window = CreateWindowExW(0, CLASS_NAME, L"Anno 1404 Warenrechner Client", WS_OVERLAPPEDWINDOW & ~WS_THICKFRAME & ~WS_MAXIMIZEBOX,
                                        CW_USEDEFAULT, CW_USEDEFAULT, 460, 330, nullptr, nullptr, instance, nullptr);
    ShowWindow(window, show);

    MSG message = {};
    while (GetMessageW(&message, nullptr, 0, 0) > 0) {
        if (IsDialogMessageW(window, &message)) continue;   // Tab and Enter
        TranslateMessage(&message);
        DispatchMessageW(&message);
    }
    ExitProcess(0);     // the server may still be answering, so nothing is cleaned up under its feet
}
