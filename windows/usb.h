/* The USB cable: the same packets over TCP, each after its length (uint16,
   little-endian), and adb forwarding the phone's ports here. Included once by main.c. */
static volatile LONG usb_state;     /* 0 no adb, 1 no phone, 2 forwarding */

static unsigned __stdcall cable_thread(void *arg) {
    SOCKET server = (SOCKET)(UINT_PTR)arg;
    for (;;) {
        Peer from = { 0, { 0 }, 1 };
        int fromlen = sizeof from.addr;
        from.s = accept(server, (struct sockaddr *)&from.addr, &fromlen);
        if (from.s == INVALID_SOCKET) { Sleep(200); continue; }
        /* only adb on this computer: the network uses UDP */
        DWORD timeout = 3000;
        setsockopt(from.s, SOL_SOCKET, SO_RCVTIMEO, (const char *)&timeout, sizeof timeout);
        setsockopt(from.s, SOL_SOCKET, SO_SNDTIMEO, (const char *)&timeout, sizeof timeout);
        while (from.addr.sin_addr.s_addr == htonl(INADDR_LOOPBACK)) {
            uint8_t head[2], p[VM_AUDIO_SIZE];
            if (!read_all(from.s, head, 2)) break;
            int len = head[0] | head[1] << 8;
            if (!len || len > VM_AUDIO_SIZE || !read_all(from.s, p, len)) break;
            EnterCriticalSection(&net_lock);
            handle(&from, p, len);
            LeaveCriticalSection(&net_lock);
        }
        closesocket(from.s);
    }
    return 0;
}

/* Runs adb hidden; 1 if it succeeded. */
static int adb_run(const wchar_t *adb, const wchar_t *arguments) {
    wchar_t command[MAX_PATH + 64];
    STARTUPINFOW si = { .cb = sizeof si };
    PROCESS_INFORMATION pi;
    DWORD code = 1;
    swprintf(command, MAX_PATH + 64, L"\"%ls\" %ls", adb, arguments);
    if (!CreateProcessW(adb, command, NULL, NULL, FALSE, CREATE_NO_WINDOW, NULL, NULL, &si, &pi))
        return 0;
    if (WaitForSingleObject(pi.hProcess, 10000) == WAIT_OBJECT_0) GetExitCodeProcess(pi.hProcess, &code);
    else TerminateProcess(pi.hProcess, 1);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return code == 0;
}

/* adb.exe next to VoXCam.exe, else from PATH. */
static int find_adb(wchar_t *path) {
    DWORD n = GetModuleFileNameW(NULL, path, MAX_PATH);
    while (n && path[n - 1] != L'\\') n--;
    if (n && n + 8 < MAX_PATH) {
        wcscpy(path + n, L"adb.exe");
        if (GetFileAttributesW(path) != INVALID_FILE_ATTRIBUTES) return 1;
    }
    DWORD found = SearchPathW(NULL, L"adb.exe", NULL, MAX_PATH, path, NULL);
    return found && found < MAX_PATH;
}

static unsigned __stdcall adb_thread(void *arg) {
    (void)arg;
    for (;; Sleep(1000)) {
        wchar_t adb[MAX_PATH];
        if (phone_connected()) continue;
        if (!find_adb(adb)) { usb_state = 0; continue; }
        usb_state = adb_run(adb, L"-d reverse tcp:50005 tcp:50005") &&
                    adb_run(adb, L"-d reverse tcp:50006 tcp:50006") ? 2 : 1;
    }
    return 0;
}
