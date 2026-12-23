/* cec_snap.exe: test helper. Captures the Wine virtual desktop (or screen) into a 24-bit BMP so that
 * automated tests can check what the game shows without a desktop screenshot tool.
 * Usage: cec_snap.exe <out.bmp> */
#include <windows.h>
#include <stdio.h>
#include <stdarg.h>
/* GUI-subsystem tool (no console window in the game's Wine desktop): output goes to the file named by
 * %CEC_TOOL_OUT% (default cec_tool_out.txt in the current directory). */
static void outf(const char *fmt, ...)
{
    char path[MAX_PATH];
    if (!GetEnvironmentVariableA("CEC_TOOL_OUT", path, sizeof path)) lstrcpyA(path, "cec_tool_out.txt");
    FILE *f = fopen(path, "a");
    if (!f) return;
    va_list ap; va_start(ap, fmt); vfprintf(f, fmt, ap); va_end(ap);
    fclose(f);
}
#define printf(...) outf(__VA_ARGS__)
#define fprintf(stream, ...) outf(__VA_ARGS__)

int main(int argc, char **argv)
{
    if (argc < 2) { fprintf(stderr, "usage: %s out.bmp\n", argv[0]); return 2; }
    int w = GetSystemMetrics(SM_CXVIRTUALSCREEN), h = GetSystemMetrics(SM_CYVIRTUALSCREEN);
    int x0 = GetSystemMetrics(SM_XVIRTUALSCREEN), y0 = GetSystemMetrics(SM_YVIRTUALSCREEN);
    HDC scr = GetDC(NULL), mem = CreateCompatibleDC(scr);
    BITMAPINFO bi = {0};
    bi.bmiHeader.biSize = sizeof bi.bmiHeader;
    bi.bmiHeader.biWidth = w; bi.bmiHeader.biHeight = h; bi.bmiHeader.biPlanes = 1;
    bi.bmiHeader.biBitCount = 24; bi.bmiHeader.biCompression = BI_RGB;
    void *bits;
    HBITMAP bmp = CreateDIBSection(scr, &bi, DIB_RGB_COLORS, &bits, NULL, 0);
    SelectObject(mem, bmp);
    BOOL ok = BitBlt(mem, 0, 0, w, h, scr, x0, y0, SRCCOPY | CAPTUREBLT);
    GdiFlush();
    DWORD stride = ((DWORD)w * 3 + 3) & ~3u, size = stride * (DWORD)h;
    BITMAPFILEHEADER fh = {0x4D42, sizeof fh + sizeof bi.bmiHeader + size, 0, 0, sizeof fh + sizeof bi.bmiHeader};
    FILE *f = fopen(argv[1], "wb");
    if (!f) return 1;
    fwrite(&fh, sizeof fh, 1, f);
    fwrite(&bi.bmiHeader, sizeof bi.bmiHeader, 1, f);
    fwrite(bits, size, 1, f);
    fclose(f);
    printf("%dx%d at %d,%d bitblt=%d\n", w, h, x0, y0, ok);
    return ok ? 0 : 1;
}
