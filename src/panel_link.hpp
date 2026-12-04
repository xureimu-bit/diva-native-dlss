#pragma once
#include <windows.h>
#include <atomic>
#include <cstddef>
#include <string>

// One atomic snapshot is shared by the window message and render threads.
// Low four nibbles are the F-key numbers for DLAA, motion, reset and NR.
inline constexpr unsigned DefaultPanelKeys = 0x17654;
inline std::atomic<unsigned> panelKeys{DefaultPanelKeys};

inline void ReadPanelHotkeys(const std::wstring& ini) {
    const wchar_t* names[] = {L"KeyDLAA", L"KeyMotion", L"KeyReset", L"KeyNR"};
    const unsigned mode = GetPrivateProfileIntW(L"DLSS", L"ShortcutMode", 1, ini.c_str());
    unsigned packed = (mode <= 2 ? mode : 0) << 16;
    unsigned used = 0;
    for (unsigned i = 0; i < 4; ++i) {
        const unsigned key = GetPrivateProfileIntW(L"DLSS", names[i], 4 + i, ini.c_str());
        if (key < 1 || key > 12 || key == 8 || (used & (1u << key))) {
            // Invalid or ambiguous bindings stay disabled until corrected.
            panelKeys.store(0, std::memory_order_relaxed);
            return;
        }
        used |= 1u << key;
        packed |= key << (4 * i);
    }
    panelKeys.store(packed, std::memory_order_relaxed);
}

inline bool PanelModifiersMatch(unsigned bindings, bool ctrl, bool shift, bool alt) {
    const auto mode = bindings >> 16;
    return !shift && !alt && ((mode == 1 && !ctrl) || (mode == 2 && ctrl));
}

inline UINT ResolvePanelKey(unsigned bindings, UINT vk, bool ctrl, bool shift, bool alt) {
    if (vk < VK_F1 || vk > VK_F12 || !PanelModifiersMatch(bindings, ctrl, shift, alt)) return 0;
    for (unsigned i = 0; i < 4; ++i)
        if (((bindings >> (4 * i)) & 15u) == vk - VK_F1 + 1) return VK_F4 + i;
    return 0;
}

inline UINT PollPanelHotkeys(bool (&previous)[4]) {
    DWORD foreground = 0;
    GetWindowThreadProcessId(GetForegroundWindow(), &foreground);
    const auto bindings = panelKeys.load(std::memory_order_relaxed);
    const bool allowed = foreground == GetCurrentProcessId() &&
        PanelModifiersMatch(bindings, GetAsyncKeyState(VK_CONTROL) < 0,
                            GetAsyncKeyState(VK_SHIFT) < 0, GetAsyncKeyState(VK_MENU) < 0);
    unsigned actions = 0;
    for (unsigned i = 0; i < 4; ++i) {
        const unsigned key = (bindings >> (4 * i)) & 15u;
        const bool down = key && GetAsyncKeyState(VK_F1 + key - 1) < 0;
        if (down && !previous[i] && allowed) actions |= 1u << i;
        previous[i] = down;
    }
    return actions;
}

class PanelChannel {
    // DWORD-aligned, fixed-width wire format shared with the local companion.
    struct Packet {
        volatile LONG magic, status, configRevision, sequence, mode;
        volatile LONG grade[23];
        volatile DWORD heartbeat;
    };
    static_assert(sizeof(Packet) == 116 && offsetof(Packet, heartbeat) == 112);
    HANDLE mapping = nullptr;
    Packet* packet = nullptr;
    LONG lastConfig = 0, lastSequence = 0;
    bool previewActive = false;
public:
    void Open() {
        if (packet) return;
        const auto name = L"Local\\Diva.NativePanel.v1." + std::to_wstring(GetCurrentProcessId());
        mapping = CreateFileMappingW(INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE, 0, sizeof(Packet), name.c_str());
        if (!mapping) return;
        packet = static_cast<Packet*>(MapViewOfFile(mapping, FILE_MAP_ALL_ACCESS, 0, 0, sizeof(Packet)));
        if (!packet) { CloseHandle(mapping); mapping = nullptr; return; }
        ZeroMemory(packet, sizeof(Packet));
        InterlockedExchange(&packet->magic, 0x44565031);
    }

    template<class T> void Consume(T& renderer) {
        if (!packet) return;
        const LONG revision = packet->configRevision;
        if (revision != lastConfig) {
            lastConfig = revision;
            renderer.NotifyConfig();
        }
        const LONG seq = packet->sequence;
        // A crashed or suspended panel must never leave a temporary grade applied.
        if (static_cast<DWORD>(GetTickCount() - packet->heartbeat) > 2000) {
            if (previewActive) renderer.SetColorPreview(nullptr, 0, false);
            previewActive = false;
            return;
        }
        if ((seq & 1) || seq == lastSequence) return;
        MemoryBarrier();
        const LONG mode = packet->mode;
        int values[23];
        for (unsigned i = 0; i < 23; ++i) values[i] = packet->grade[i];
        MemoryBarrier();
        if (packet->sequence != seq) return; // The next frame can take the newer complete snapshot.
        lastSequence = seq;
        previewActive = mode == 1 || mode == 2;
        renderer.SetColorPreview(previewActive ? values : nullptr, previewActive ? 23 : 0, mode == 2);
    }

    void Publish(unsigned status) {
        if (packet && packet->status != static_cast<LONG>(status))
            InterlockedExchange(&packet->status, static_cast<LONG>(status));
    }
    void Close() {
        if (packet) { InterlockedExchange(&packet->magic, 0); UnmapViewOfFile(packet); packet = nullptr; }
        if (mapping) { CloseHandle(mapping); mapping = nullptr; }
    }
};
