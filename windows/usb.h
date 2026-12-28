/* The USB cable: the same packets over TCP, each after its length (uint16,
   little-endian), and adb forwarding the phone's ports here. Included once by main.c. */
static volatile LONG usb_mode;      /* the cable was chosen in the window */
static volatile LONG usb_state;     /* 0 no adb, 1 no phone, 2 forwarding, 3 downloading adb */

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

#define TOOLS_URL L"https://dl.google.com/android/repository/platform-tools-latest-windows.zip"

/* Runs a program hidden; 1 if it succeeded. */
static int run_hidden(const wchar_t *program, const wchar_t *arguments, DWORD timeout) {
    wchar_t command[3 * MAX_PATH];
    STARTUPINFOW si = { .cb = sizeof si };
    PROCESS_INFORMATION pi;
    DWORD code = 1;
    swprintf(command, 3 * MAX_PATH, L"\"%ls\" %ls", program, arguments);
    if (!CreateProcessW(program, command, NULL, NULL, FALSE, CREATE_NO_WINDOW, NULL, NULL, &si, &pi))
        return 0;
    if (WaitForSingleObject(pi.hProcess, timeout) == WAIT_OBJECT_0) GetExitCodeProcess(pi.hProcess, &code);
    else TerminateProcess(pi.hProcess, 1);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return code == 0;
}

/* %LOCALAPPDATA%\VoXCam, where a downloaded adb lives. */
static int data_folder(wchar_t *path) {
    if (SHGetFolderPathW(NULL, CSIDL_LOCAL_APPDATA, NULL, 0, path) || wcslen(path) > MAX_PATH - 40)
        return 0;
    wcscat(path, L"\\VoXCam");
    CreateDirectoryW(path, NULL);
    return 1;
}

/* adb.exe next to VoXCam.exe, else the downloaded one, else from PATH. */
static int find_adb(wchar_t *path) {
    DWORD n = GetModuleFileNameW(NULL, path, MAX_PATH);
    while (n && path[n - 1] != L'\\') n--;
    if (n && n + 8 < MAX_PATH) {
        wcscpy(path + n, L"adb.exe");
        if (GetFileAttributesW(path) != INVALID_FILE_ATTRIBUTES) return 1;
    }
    if (data_folder(path)) {
        wcscat(path, L"\\platform-tools\\adb.exe");
        if (GetFileAttributesW(path) != INVALID_FILE_ATTRIBUTES) return 1;
    }
    DWORD found = SearchPathW(NULL, L"adb.exe", NULL, MAX_PATH, path, NULL);
    return found && found < MAX_PATH;
}

/* Google's platform-tools, with the curl and tar that come with Windows 10 and 11. */
static void download_adb(void) {
    wchar_t folder[MAX_PATH], system[MAX_PATH], program[MAX_PATH + 16], arguments[2 * MAX_PATH + 160];
    if (!data_folder(folder) || !GetSystemDirectoryW(system, MAX_PATH)) return;
    swprintf(program, MAX_PATH + 16, L"%ls\\curl.exe", system);
    swprintf(arguments, 2 * MAX_PATH + 160, L"-fsSL -o \"%ls\\tools.zip\" %ls", folder, TOOLS_URL);
    if (!run_hidden(program, arguments, 180000)) return;
    swprintf(program, MAX_PATH + 16, L"%ls\\tar.exe", system);
    swprintf(arguments, 2 * MAX_PATH + 160, L"-xf \"%ls\\tools.zip\" -C \"%ls\"", folder, folder);
    run_hidden(program, arguments, 60000);
    swprintf(arguments, 2 * MAX_PATH + 160, L"%ls\\tools.zip", folder);
    DeleteFileW(arguments);
}

static unsigned __stdcall adb_thread(void *arg) {
    (void)arg;
    DWORD tried = 0;
    for (;; Sleep(1000)) {
        wchar_t adb[MAX_PATH];
        if (!usb_mode || phone_connected()) continue;
        if (!find_adb(adb)) {
            if (!tried || GetTickCount() - tried > 60000) {   /* offline: try later */
                usb_state = 3;
                download_adb();
                tried = GetTickCount() | 1;
            }
            if (!find_adb(adb)) { usb_state = 0; continue; }
        }
        usb_state = run_hidden(adb, L"-d reverse tcp:50005 tcp:50005", 10000) &&
                    run_hidden(adb, L"-d reverse tcp:50006 tcp:50006", 10000) ? 2 : 1;
    }
    return 0;
}
