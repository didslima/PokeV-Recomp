// Switch 2 Connect can keep exporting a Pro Controller after its local USBIP import is lost.
// Restore one missing import at startup. SDL handles the subsequent hotplug and all input.
#include <winsock2.h>
#include <windows.h>
#include <iphlpapi.h>
#include <shlobj.h>
#include <SDL3/SDL.h>
#include <wchar.h>
#include "../platform.h"
#include "../log_private.h"

static bool switch2_name(const wchar_t *path) {
    const wchar_t *name = wcsrchr(path, L'\\');
    name = name ? name + 1 : path;
    if (!_wcsicmp(name, L"Switch2Connect.exe")) return true;
    const wchar_t prefix[] = L"Switch2Connect_v";
    if (_wcsnicmp(name, prefix, wcslen(prefix))) return false;
    const wchar_t *p = name + wcslen(prefix);
    do {
        size_t digits = wcsspn(p, L"0123456789");
        if (!digits) return false;
        p += digits;
        if (!_wcsicmp(p, L".exe")) return true;
    } while (*p++ == L'.');
    return false;
}

static bool switch2_process(DWORD pid) {
    DWORD session, ours;
    if (!ProcessIdToSessionId(pid, &session) || !ProcessIdToSessionId(GetCurrentProcessId(), &ours) || session != ours)
        return false;
    HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!process) return false;
    wchar_t path[1024];
    DWORD size = SDL_arraysize(path);
    bool ok = QueryFullProcessImageNameW(process, 0, path, &size) && switch2_name(path);
    CloseHandle(process);
    return ok;
}

// Switch2Connect's allocator pairs 127.0.0.N with port 3239+N and bus 1-N.
// Never query a live import: its server handles just one USBIP client at a time.
static unsigned switch2_slot(const MIB_TCPROW_OWNER_PID *row) {
    DWORD addr = ntohl(row->dwLocalAddr);
    unsigned n = addr & 255;
    return n && n < 255 && (addr >> 8) == 0x7f0000 && ntohs((u_short)row->dwLocalPort) == 3239 + n ? n : 0;
}

static unsigned switch2_idle(DWORD *owner) {
    DWORD bytes = 0;
    if (GetExtendedTcpTable(NULL, &bytes, FALSE, AF_INET, TCP_TABLE_OWNER_PID_ALL, 0) != ERROR_INSUFFICIENT_BUFFER)
        return 0;
    MIB_TCPTABLE_OWNER_PID *table = malloc(bytes);
    if (!table) return 0;
    unsigned slot = 0;
    if (GetExtendedTcpTable(table, &bytes, FALSE, AF_INET, TCP_TABLE_OWNER_PID_ALL, 0) == NO_ERROR) {
        bool busy[255] = {0};
        for (DWORD i = 0; i < table->dwNumEntries; i++) {
            MIB_TCPROW_OWNER_PID *r = &table->table[i];
            if (r->dwState == MIB_TCP_STATE_ESTAB || r->dwState == MIB_TCP_STATE_SYN_RCVD)
                busy[switch2_slot(r)] = true;
        }
        for (DWORD i = 0; i < table->dwNumEntries; i++) {
            MIB_TCPROW_OWNER_PID *r = &table->table[i];
            unsigned n = switch2_slot(r);
            if (n && !busy[n] && r->dwState == MIB_TCP_STATE_LISTEN && switch2_process(r->dwOwningPid)) {
                slot = n;
                *owner = r->dwOwningPid;
                break;
            }
        }
    }
    free(table);
    return slot;
}

// Pipe only the helper's stdout. No shell, PATH lookup, console, elevation or persistent imports.
static bool usbip_run(const wchar_t *exe, const wchar_t *args, char *out, DWORD capacity) {
    if (!capacity) return false;
    wchar_t cmd[2 * MAX_PATH];
    if (swprintf(cmd, SDL_arraysize(cmd), L"\"%ls\" %ls", exe, args) < 0) return false;
    HANDLE read_end, write_end;
    if (!CreatePipe(&read_end, &write_end, NULL, capacity)) return false;
    STARTUPINFOEXW si = {0};
    si.StartupInfo.cb = sizeof si;
    si.StartupInfo.dwFlags = STARTF_USESTDHANDLES;
    si.StartupInfo.hStdOutput = write_end;
    PROCESS_INFORMATION pi = {0};
    SIZE_T size = 0;
    InitializeProcThreadAttributeList(NULL, 1, 0, &size);
    si.lpAttributeList = malloc(size);
    bool started = false;
    if (si.lpAttributeList && InitializeProcThreadAttributeList(si.lpAttributeList, 1, 0, &size)) {
        if (SetHandleInformation(write_end, HANDLE_FLAG_INHERIT, HANDLE_FLAG_INHERIT) &&
            UpdateProcThreadAttribute(si.lpAttributeList, 0, PROC_THREAD_ATTRIBUTE_HANDLE_LIST, &write_end, sizeof write_end, NULL, NULL))
            started = CreateProcessW(exe, cmd, NULL, NULL, TRUE, CREATE_NO_WINDOW | EXTENDED_STARTUPINFO_PRESENT,
                                     NULL, NULL, &si.StartupInfo, &pi);
        DeleteProcThreadAttributeList(si.lpAttributeList);
    }
    free(si.lpAttributeList);
    CloseHandle(write_end);
    bool ok = false;
    if (started) {
        CloseHandle(pi.hThread);
        DWORD code = 1, got = 0;
        bool overflow = false, eof = false, timed_out = false;
        ULONGLONG deadline = GetTickCount64() + 2500;
        // Drain stdout while waiting so a verbose child cannot block on a full pipe before exiting.
        for (;;) {
            DWORD avail = 0;
            if (!eof) {
                if (PeekNamedPipe(read_end, NULL, 0, NULL, &avail, NULL)) {
                    while (avail > 0) {
                        char discard[512];
                        DWORD space = got + 1 < capacity ? capacity - 1 - got : 0;
                        DWORD want = avail < (space ? space : sizeof discard) ? avail : (space ? space : sizeof discard);
                        DWORD n = 0;
                        if (!ReadFile(read_end, space ? out + got : discard, want, &n, NULL)) {
                            if (GetLastError() == ERROR_BROKEN_PIPE) eof = true;
                            else eof = true, overflow = true;
                            break;
                        }
                        if (!n) { eof = true; break; }
                        if (space) got += n;
                        else overflow = true;
                        avail -= n;
                    }
                } else {
                    eof = true;
                }
            }
            if (eof) break;
            ULONGLONG now = GetTickCount64();
            if (now >= deadline) { timed_out = true; break; }
            DWORD slice = (DWORD)((deadline - now) < 10 ? (deadline - now) : 10);
            if (WaitForSingleObject(pi.hProcess, slice) == WAIT_OBJECT_0) {
                // One last check to pick up bytes written right as the child exited.
                if (!PeekNamedPipe(read_end, NULL, 0, NULL, &avail, NULL) || !avail) eof = true;
            }
        }
        if (timed_out) {
            TerminateProcess(pi.hProcess, 1);
            WaitForSingleObject(pi.hProcess, 100);
        } else {
            ULONGLONG now = GetTickCount64();
            DWORD left = now < deadline ? (DWORD)(deadline - now) : 0;
            DWORD wait = WaitForSingleObject(pi.hProcess, left);
            if (wait == WAIT_TIMEOUT) {
                TerminateProcess(pi.hProcess, 1);
            } else if (wait == WAIT_OBJECT_0 && !overflow && GetExitCodeProcess(pi.hProcess, &code) && code == 0) {
                out[got] = 0;
                ok = true;
            }
        }
        CloseHandle(pi.hProcess);
    }
    CloseHandle(read_end);
    return ok;
}

static bool switch2_exported(const char *list, unsigned slot) {
    char bus[16];
    snprintf(bus, sizeof bus, "1-%u", slot);
    for (const char *p = list; *p; ) {
        p += strspn(p, " \t\r\n");
        size_t len = strcspn(p, "\r\n");
        if (len >= strlen(bus) && !strncmp(p, bus, strlen(bus))) {
            const char *q = p + strlen(bus);
            q += strspn(q, " \t");
            const char *id = SDL_strcasestr(q, "(057e:2069)");
            if (*q == ':' && id && id < p + len) return true;
        }
        p += len;
    }
    return false;
}

// 0 when no action is needed, 1 for a new import and -1 for a failed attach.
// The test supplies its own command-line program and listener snapshot, without touching any devices.
static int switch2_restore(const wchar_t *exe, unsigned (*idle)(DWORD *)) {
    wchar_t args[96];
    DWORD pid = 0, again = 0;
    unsigned n = idle(&pid);
    if (!n) return 0;
    char out[16384], endpoint[64];
    snprintf(endpoint, sizeof endpoint, "usbip://127.0.0.%u:%u/1-%u", n, 3239 + n, n);
    if (!usbip_run(exe, L"port", out, sizeof out) || strstr(out, endpoint)) return 0;
    swprintf(args, SDL_arraysize(args), L"-t %u list -r 127.0.0.%u", 3239 + n, n);
    if (!usbip_run(exe, args, out, sizeof out) || !switch2_exported(out, n)) return 0;
    // The bridge may have restored the connection itself while we checked.
    if (idle(&again) != n || again != pid) return 0;
    swprintf(args, SDL_arraysize(args), L"-t %u attach -r 127.0.0.%u -b 1-%u", 3239 + n, n, n);
    return usbip_run(exe, args, out, sizeof out) ? 1 : -1;
}

static int SDLCALL switch2_start(void *unused) {
    (void)unused;
    wchar_t folder[MAX_PATH], exe[MAX_PATH];
    if (SHGetFolderPathW(NULL, CSIDL_PROGRAM_FILES, NULL, SHGFP_TYPE_CURRENT, folder) != S_OK ||
        swprintf(exe, SDL_arraysize(exe), L"%ls\\USBip\\usbip.exe", folder) < 0 ||
        GetFileAttributesW(exe) == INVALID_FILE_ATTRIBUTES)
        return 0;
    int result = switch2_restore(exe, switch2_idle);
    if (result) log_err("[input] Switch 2 Connect USBIP: %s\n", result > 0 ? "attached" : "attach failed");
    return 0;
}

void plat_switch2_connect(void) {
    const char *v = getenv("LARECOMP_SWITCH2_USBIP");
    if (v && !atoi(v)) return;
    SDL_Thread *thread = SDL_CreateThread(switch2_start, "Switch 2 Connect", NULL);
    if (thread) SDL_DetachThread(thread);
}
