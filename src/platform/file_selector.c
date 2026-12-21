#include "platform/device.h"
#include "file_selector.h"
#include <stdint.h>
#include <string.h>

int h1_rom_path_valid(const char *path, size_t n)
{
    size_t i;
    const char *ext;
    if (n < 6 || n > H1_ROM_PATH_MAX - 8) return 0; /* room for .st1.s0 and NUL */
    if (!((path[0] >= 'A' && path[0] <= 'Z') || (path[0] >= 'a' && path[0] <= 'z')) ||
        path[1] != ':' || (path[2] != '\\' && path[2] != '/')) return 0;
    for (i = 0; i < n; ++i) if ((uint8_t)path[i] < 32) return 0;
    ext = path + n - 3;
    if (ext[0] == '.' && (ext[1] == 'g' || ext[1] == 'G') && (ext[2] == 'b' || ext[2] == 'B')) return 1;
    ext = path + n - 4;
    return ext[0] == '.' && (ext[1] == 'g' || ext[1] == 'G') &&
           (ext[2] == 'b' || ext[2] == 'B') && (ext[3] == 'a' || ext[3] == 'A' || ext[3] == 'c' || ext[3] == 'C');
}
void h1_rom_directory(const char *path, char *directory, size_t capacity)
{
    size_t i, end = 0;
    for (i = 0; path[i]; ++i) {
        uint8_t c = (uint8_t)path[i], next = (uint8_t)path[i + 1];
        /* A GBK trail byte can be 0x5c. It is not a path separator. */
        if (c >= 0x81 && c <= 0xfe && next >= 0x40 && next <= 0xfe && next != 0x7f) { ++i; continue; }
        if (c == '\\' || c == '/') end = i + 1;
    }
    if (!capacity) return;
    if (!end || end >= capacity) { directory[0] = 0; return; }
    if (directory!=path) memcpy(directory, path, end);
    directory[end] = 0;
}

int h1_select_rom(const char *directory, char *path, size_t capacity)
{
    int result = h3_select_file(directory, "gba;gb;gbc", "选择游戏", path, capacity);
    if (result == 1 && !h1_rom_path_valid(path, strlen(path))) {
        path[0] = 0;
        return -1;
    }
    return result;
}
