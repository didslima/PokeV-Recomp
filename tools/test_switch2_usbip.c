// Windows only. Run our own executable as the USBIP CLI. No controller, driver or network access.
#include "../runtime/platform/switch2_usbip.c"
#undef NDEBUG
#include <assert.h>

static int checks;
static unsigned idle(DWORD *owner) {
    ++checks;
    *owner = checks == 2 && GetEnvironmentVariableA("TEST_OWNER_CHANGED", NULL, 0) ? 99 : 42;
    return 1;
}

static int command(int argc, char **argv) {
    if (argc == 2 && !strcmp(argv[1], "port")) {
        if (getenv("TEST_IMPORTED")) puts("  -> usbip://127.0.0.1:3240/1-1");
        return 0;
    }
    if (argc < 6 || strcmp(argv[1], "-t") || strcmp(argv[2], "3240") ||
        strcmp(argv[4], "-r") || strcmp(argv[5], "127.0.0.1")) return 2;
    if (argc == 6 && !strcmp(argv[3], "list")) {
        if (getenv("TEST_FLOOD")) {
            char line[128];
            memset(line, 'x', sizeof line - 1);
            line[sizeof line - 1] = 0;
            for (int i = 0; i < 200; i++) puts(line);
            return 0;
        }
        puts("Exportable USB devices");
        puts(getenv("TEST_OTHER") ? "  1-1 : Other (1234:5678)" : "  1-1  : Nintendo Co., Ltd : unknown product (057e:2069)");
        return 0;
    }
    if (argc == 8 && !strcmp(argv[3], "attach") && !strcmp(argv[6], "-b") && !strcmp(argv[7], "1-1"))
        return getenv("TEST_FAIL") ? 1 : 0;
    return 2;
}

int main(int argc, char **argv) {
    if (argc > 1) return command(argc, argv);
    assert(switch2_name(L"C:\\Apps\\Switch2Connect_v4.2.exe"));
    assert(switch2_name(L"Switch2Connect.exe"));
    assert(!switch2_name(L"Switch2Connect_v4.2-extra.exe"));
    assert(!switch2_name(L"OtherSwitch2Connect.exe"));
    MIB_TCPROW_OWNER_PID row = {.dwLocalAddr = htonl(0x7f000002), .dwLocalPort = htons(3241)};
    assert(switch2_slot(&row) == 2);
    row.dwLocalPort = htons(3240);
    assert(!switch2_slot(&row));
    row.dwLocalAddr = htonl(0x0a000001);
    assert(!switch2_slot(&row));
    assert(switch2_exported("\r\n 1-2 : Pro (057E:2069)\r\n", 2));
    assert(!switch2_exported("1-10 : other (057e:2069)\n", 1));
    assert(!switch2_exported("1-1 : other (0000:0001)\n1-2 : Pro (057e:2069)\n", 1));

    wchar_t exe[MAX_PATH];
    DWORD size = GetModuleFileNameW(NULL, exe, SDL_arraysize(exe));
    assert(size && size < SDL_arraysize(exe));
    assert(switch2_restore(exe, idle) == 1 && checks == 2);
    const char *cases[] = {"TEST_IMPORTED", "TEST_OTHER", "TEST_OWNER_CHANGED", "TEST_FAIL", "TEST_FLOOD"};
    for (int i = 0; i < 5; i++) {
        checks = 0;
        SetEnvironmentVariableA(cases[i], "1");
        assert(switch2_restore(exe, idle) == (i == 3 ? -1 : 0));
        assert(checks == (i == 2 || i == 3 ? 2 : 1));
        SetEnvironmentVariableA(cases[i], NULL);
    }
    puts("Switch 2 Connect: attach, existing import, other device, changed owner, flood and failure passed");
    return 0;
}
