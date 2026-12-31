#include "cardgame/client/gfx/Assets.hpp"

// This file must not include raylib: <windows.h> and raylib clash.
#ifdef _WIN32
#include <windows.h>
#else
#ifdef __APPLE__
#define ASSET_SECTION ".const_data\n"
#define ASSET_RESTORE ".text\n"
#define ASSET_SYM "_"
#else
#define ASSET_SECTION ".section .rodata\n"
#define ASSET_RESTORE ".previous\n"
#define ASSET_SYM ""
#endif
// The trailing NUL lets text assets (shaders) be used as C strings.
#define ASSET(id, path)                                                                  \
    __asm__(ASSET_SECTION ".balign 16\n.globl " ASSET_SYM "belote_asset_" #id "\n"        \
            ASSET_SYM "belote_asset_" #id ":\n.incbin \"" path "\"\n.globl " ASSET_SYM     \
            "belote_asset_end_" #id "\n" ASSET_SYM "belote_asset_end_" #id ":\n.byte 0\n"  \
            ASSET_RESTORE);                                                              \
    extern "C" const unsigned char belote_asset_##id[];                                  \
    extern "C" const unsigned char belote_asset_end_##id[];
#endif

#include "assets_decls.inc"

namespace cardgame::client::assets {

namespace {
#ifdef _WIN32
struct Entry {
    std::string_view name;
    const char* resource;
};
#define ENTRY(id, name) Entry{name, "ASSET_" #id}
#else
struct Entry {
    std::string_view name;
    const unsigned char* begin;
    const unsigned char* end;
};
#define ENTRY(id, name) Entry{name, belote_asset_##id, belote_asset_end_##id}
#endif

const Entry kEntries[] = {
#include "assets_table.inc"
};
} // namespace

Blob find(std::string_view name) {
    for (const Entry& e : kEntries) {
        if (e.name != name) {
            continue;
        }
#ifdef _WIN32
        const HRSRC res = FindResourceA(nullptr, e.resource, "BELOTE_ASSET");
        if (res == nullptr) {
            return {};
        }
        const HGLOBAL handle = LoadResource(nullptr, res);
        return {static_cast<const unsigned char*>(LockResource(handle)),
                static_cast<std::size_t>(SizeofResource(nullptr, res))};
#else
        return {e.begin, static_cast<std::size_t>(e.end - e.begin)};
#endif
    }
    return {};
}

} // namespace cardgame::client::assets
