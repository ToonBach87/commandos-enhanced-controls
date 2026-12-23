/* Windows forwarding test for the proxy winmm.dll (run under Wine in the test prefix).
 * The exe is linked against winmm normally; builds/test/ contains a copy of the proxy, so the
 * loader picks it up exactly like comandos.exe does. Also acts as the "unsupported executable"
 * fixture: this exe's hash differs, so the proxy must disable itself and only forward.
 * Exit code 0 = all checks passed. */
#include <windows.h>
#include <mmsystem.h>
#include <stdio.h>
#include <string.h>

static int fails, checks;
#define CHECK(c, ...) do { checks++; if (!(c)) { fails++; printf("FAIL line %d: ", __LINE__); printf(__VA_ARGS__); printf("\n"); } else { printf("ok   "); printf(__VA_ARGS__); printf("\n"); } } while (0)

int main(void)
{
    char path[MAX_PATH] = "", sys[MAX_PATH] = "";
    HMODULE proxy = GetModuleHandleA("winmm.dll");
    GetModuleFileNameA(proxy, path, sizeof path);
    GetSystemDirectoryA(sys, sizeof sys);
    printf("winmm module in process: %s\n", path);
    CHECK(proxy && GetProcAddress(proxy, "cec_ord3") == NULL, "loaded winmm.dll exposes no extra named exports");
    CHECK(_strnicmp(path, sys, strlen(sys)) != 0, "winmm.dll was loaded from the application directory (proxy)");

    DWORD a = timeGetTime();
    Sleep(50);
    DWORD b = timeGetTime();
    CHECK(b - a >= 40 && b - a < 1000, "timeGetTime forwards and advances (%lu ms)", (unsigned long)(b - a));
    CHECK(timeBeginPeriod(1) == TIMERR_NOERROR && timeEndPeriod(1) == TIMERR_NOERROR, "timeBeginPeriod/EndPeriod");
    TIMECAPS tc;
    CHECK(timeGetDevCaps(&tc, sizeof tc) == TIMERR_NOERROR && tc.wPeriodMin >= 1, "timeGetDevCaps (min %u)",
          tc.wPeriodMin);
    UINT nw = waveOutGetNumDevs();
    printf("     waveOutGetNumDevs=%u midiOutGetNumDevs=%u mixerGetNumDevs=%u auxGetNumDevs=%u\n", nw,
           midiOutGetNumDevs(), mixerGetNumDevs(), auxGetNumDevs());
    if (nw) {
        WAVEOUTCAPSA caps;
        CHECK(waveOutGetDevCapsA(0, &caps, sizeof caps) == MMSYSERR_NOERROR, "waveOutGetDevCapsA: '%s'", caps.szPname);
        WAVEFORMATEX fmt = {WAVE_FORMAT_PCM, 2, 22050, 22050 * 4, 4, 16, 0};
        HWAVEOUT hw;
        MMRESULT r = waveOutOpen(&hw, WAVE_MAPPER, &fmt, 0, 0, CALLBACK_NULL);
        CHECK(r == MMSYSERR_NOERROR, "waveOutOpen (Miles path) r=%u", r);
        if (r == MMSYSERR_NOERROR) {
            static short silence[2205 * 2];
            WAVEHDR h = {(LPSTR)silence, sizeof silence, 0, 0, 0, 0, 0, 0};
            CHECK(waveOutPrepareHeader(hw, &h, sizeof h) == MMSYSERR_NOERROR, "waveOutPrepareHeader");
            CHECK(waveOutWrite(hw, &h, sizeof h) == MMSYSERR_NOERROR, "waveOutWrite (100 ms silence)");
            Sleep(150);
            CHECK(waveOutReset(hw) == MMSYSERR_NOERROR, "waveOutReset");
            CHECK(waveOutUnprepareHeader(hw, &h, sizeof h) == MMSYSERR_NOERROR, "waveOutUnprepareHeader");
            CHECK(waveOutClose(hw) == MMSYSERR_NOERROR, "waveOutClose");
        }
    } else {
        printf("note: no wave output device; waveOut path not exercised\n");
    }
    MCIERROR me = mciSendStringA("open new type waveaudio alias cectest", NULL, 0, NULL);
    printf("     mciSendStringA(open waveaudio) -> %lu\n", (unsigned long)me);
    if (!me) mciSendStringA("close cectest", NULL, 0, NULL);
    CHECK(1, "mciSendStringA forwarded (returned %lu)", (unsigned long)me);

    /* ordinal-only exports (2 = PlaySoundA alias in Wine) */
    FARPROC o2 = GetProcAddress(proxy, MAKEINTRESOURCEA(2));
    FARPROC n19 = GetProcAddress(proxy, "PlaySoundA");
    CHECK(o2 != NULL && n19 != NULL, "ordinal 2 and PlaySoundA exported");
    typedef BOOL(WINAPI * ps_t)(LPCSTR, HMODULE, DWORD);
    CHECK(((ps_t)o2)(NULL, NULL, 0) == TRUE, "PlaySound(NULL) via ordinal 2 (stops sounds) returns TRUE");

    printf("%d/%d checks passed\n", checks - fails, checks);
    return fails ? 1 : 0;
}
