#include "game.h"

typedef struct {
    char name[NAME_SIZE];
    DWORD wins;
    DWORD losses;
} User;

typedef struct {
    HANDLE process;
    DWORD pid;
    int user;
    int game;
    int side;
    char notice[160];
} Session;

typedef struct {
    char name[NAME_SIZE];
    int stage;
    int players[2];
    int ready[2];
    int turn;
    Board boards[2];
} Game;

typedef struct {
    DWORD magic;
    DWORD count;
    DWORD checksum;
    User users[USERS];
} Database;

static Database database;
static Session sessions[CLIENTS];
static Game games[GAMES];
static Shared *shared;
static HANDLE replies[CLIENTS];
static HANDLE requestEvent;
static HANDLE stopEvent;
static wchar_t statsPath[MAX_PATH];
static wchar_t temporaryPath[MAX_PATH];
static DWORD randomSeed;

static void WideSuffix(wchar_t *out, const wchar_t *path, const wchar_t *suffix) {
    DWORD n = lstrlenW(path);
    if (n + (DWORD)lstrlenW(suffix) >= MAX_PATH) {
        SetLastError(ERROR_FILENAME_EXCED_RANGE);
        Fatal("statistics path is too long");
    }
    lstrcpyW(out, path);
    lstrcatW(out, suffix);
}

static DWORD Checksum(void) {
    DWORD value = 2166136261u;
    const BYTE *bytes = (const BYTE *)database.users;
    for (DWORD i = 0; i < database.count * sizeof(User); ++i) {
        value = (value ^ bytes[i]) * 16777619u;
    }
    return value;
}

static void SaveStatistics(void) {
    HANDLE file;
    DWORD error;
    database.magic = MAGIC;
    database.checksum = Checksum();
    file = CreateFileW(temporaryPath, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL,
                       NULL);
    if (file == INVALID_HANDLE_VALUE) {
        Fatal("create temporary statistics");
    }
    if (!WriteAll(file, &database, sizeof(database)) || !FlushFileBuffers(file)) {
        error = GetLastError();
        CloseHandle(file);
        SetLastError(error);
        Fatal("save statistics");
    }
    if (!CloseHandle(file)) {
        Fatal("close statistics");
    }
    if (!MoveFileExW(temporaryPath, statsPath,
                     MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        Fatal("replace statistics");
    }
}

static void LoadStatistics(void) {
    DWORD got;
    LARGE_INTEGER size;
    HANDLE file = CreateFileW(statsPath, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING,
                              FILE_ATTRIBUTE_NORMAL, NULL);
    if (file == INVALID_HANDLE_VALUE) {
        if (GetLastError() == ERROR_FILE_NOT_FOUND) {
            SaveStatistics();
            return;
        }
        Fatal("open statistics");
    }
    if (!GetFileSizeEx(file, &size) || size.QuadPart != sizeof(database) ||
        !ReadFile(file, &database, sizeof(database), &got, NULL) || got != sizeof(database)) {
        CloseHandle(file);
        SetLastError(ERROR_INVALID_DATA);
        Fatal("invalid statistics size");
    }
    CloseHandle(file);
    if (database.magic != MAGIC || database.count > USERS || database.checksum != Checksum()) {
        SetLastError(ERROR_INVALID_DATA);
        Fatal("invalid statistics checksum");
    }
    for (DWORD i = 0; i < database.count; ++i) {
        if (database.users[i].name[NAME_SIZE - 1] || !Identifier(database.users[i].name)) {
            SetLastError(ERROR_INVALID_DATA);
            Fatal("invalid statistics login");
        }
        for (DWORD j = 0; j < i; ++j) {
            if (Equal(database.users[i].name, database.users[j].name)) {
                SetLastError(ERROR_INVALID_DATA);
                Fatal("duplicate statistics login");
            }
        }
    }
}

static void Notice(int slot, const char *message) {
    if (slot >= 0) {
        Copy(sessions[slot].notice, message, sizeof(sessions[slot].notice));
    }
}

static void Finish(Game *game, int winner) {
    int winSlot = game->players[winner];
    int loseSlot = game->players[1 - winner];
    User *winUser = &database.users[sessions[winSlot].user];
    User *loseUser = &database.users[sessions[loseSlot].user];
    if (winUser->wins == MAXDWORD || loseUser->losses == MAXDWORD) {
        SetLastError(ERROR_ARITHMETIC_OVERFLOW);
        Fatal("statistics counter overflow");
    }
    ++winUser->wins;
    ++loseUser->losses;
    SaveStatistics();
    game->stage = 4;
    Notice(winSlot, "VICTORY. Statistics saved.");
    Notice(loseSlot, "DEFEAT. Statistics saved.");
}

static void LeaveGame(int slot) {
    Session *session = &sessions[slot];
    Game *game;
    int other;
    if (session->game < 0) {
        return;
    }
    game = &games[session->game];
    other = game->players[1 - session->side];
    if (game->stage == 3 && other >= 0) {
        Finish(game, 1 - session->side);
    }
    if (other >= 0) {
        if (game->stage != 4) {
            Notice(other, "Opponent left. Unstarted game cancelled; statistics unchanged.");
        }
        sessions[other].game = -1;
    }
    ZeroMemory(game, sizeof(*game));
    session->game = -1;
}

static void Disconnect(int slot) {
    LeaveGame(slot);
    sessions[slot].user = -1;
}

static void ReapClients(void) {
    for (int i = 0; i < CLIENTS; ++i) {
        Session *session = &sessions[i];
        Mailbox *mail = &shared->slots[i];
        if (session->process &&
            (!mail->pid || session->pid != mail->pid || !Alive(session->process))) {
            DWORD oldPid = session->pid;
            Disconnect(i);
            CloseHandle(session->process);
            session->process = NULL;
            session->pid = 0;
            if (mail->pid == oldPid || !mail->pid) {
                ZeroMemory(mail, sizeof(*mail));
            }
        }
        if (mail->pid && !session->process) {
            session->process = ProcessHandle(mail->pid, mail->born);
            session->pid = mail->pid;
            if (!session->process) {
                ZeroMemory(mail, sizeof(*mail));
            }
        }
    }
}

static void Statistics(Text *out, int user) {
    Append(out, "OK STATS ");
    Append(out, database.users[user].name);
    Append(out, " wins=");
    Number(out, database.users[user].wins);
    Append(out, " losses=");
    Number(out, database.users[user].losses);
    Append(out, "\n");
}

static void Status(Text *out, Session *session) {
    Game *game;
    int other;
    Append(out, "OK STATUS\n");
    if (session->notice[0]) {
        Append(out, session->notice);
        Append(out, "\n");
    }
    if (session->game < 0) {
        Append(out, "Lobby. Use list, create NAME or join NAME.\n");
        return;
    }
    game = &games[session->game];
    other = game->players[1 - session->side];
    Append(out, "Game: ");
    Append(out, game->name);
    Append(out, "\nPhase: ");
    Append(out, game->stage == 1   ? "waiting"
                : game->stage == 2 ? "placement"
                : game->stage == 3 ? "battle"
                                   : "finished");
    Append(out, "\nOpponent: ");
    Append(out, other < 0 ? "none" : database.users[sessions[other].user].name);
    Append(out, "\nShips: ");
    Number(out, (DWORD)game->boards[session->side].placed);
    Append(out, "/10; ready=");
    Number(out, (DWORD)game->ready[session->side]);
    if (game->stage == 3) {
        Append(out, game->turn == session->side ? "\nYOUR TURN" : "\nOPPONENT TURN");
    }
    Append(out, "\nOwn board (# ship, X hit, o miss):\n");
    Draw(out, &game->boards[session->side], 0);
    if (other >= 0) {
        Append(out, "Target board (. unknown):\n");
        Draw(out, &game->boards[1 - session->side], 1);
    }
}

static void HandleCommand(int slot, char *line, Text *out) {
    char *words[5];
    int count = Tokens(line, words, 5);
    Session *session = &sessions[slot];
    Game *game = session->game < 0 ? NULL : &games[session->game];
    if (count < 1) {
        Append(out, "ERROR invalid command\n");
        return;
    }
    if (Equal(words[0], "login") && count == 2 && session->user < 0) {
        int user = -1;
        if (!Identifier(words[1])) {
            Append(out, "ERROR login: 1..31 ASCII letters, digits, _ or -\n");
            return;
        }
        for (DWORD i = 0; i < database.count; ++i) {
            if (Equal(database.users[i].name, words[1])) {
                user = (int)i;
            }
        }
        for (int i = 0; i < CLIENTS; ++i) {
            if (user >= 0 && sessions[i].user == user) {
                Append(out, "ERROR login already online\n");
                return;
            }
        }
        if (user < 0) {
            if (database.count == USERS) {
                Append(out, "ERROR user database is full\n");
                return;
            }
            user = (int)database.count++;
            Copy(database.users[user].name, words[1], NAME_SIZE);
            SaveStatistics();
        }
        session->user = user;
        session->game = -1;
        Append(out, "OK LOGIN ");
        Append(out, words[1]);
        Append(out, "\n");
        return;
    }
    if (session->user < 0) {
        Append(out, "ERROR login required\n");
        return;
    }
    if (Equal(words[0], "stats") && (count == 1 || count == 2)) {
        int user = session->user;
        if (count == 2) {
            user = -1;
            for (DWORD i = 0; i < database.count; ++i) {
                if (Equal(database.users[i].name, words[1])) {
                    user = (int)i;
                }
            }
        }
        if (user < 0) {
            Append(out, "ERROR unknown login\n");
        } else {
            Statistics(out, user);
        }
    } else if (Equal(words[0], "list") && count == 1) {
        Append(out, "OK GAMES\n");
        for (int i = 0; i < GAMES; ++i) {
            if (games[i].stage) {
                Append(out, games[i].name);
                Append(out, games[i].stage == 1 ? " waiting\n" : " occupied\n");
            }
        }
    } else if ((Equal(words[0], "create") || Equal(words[0], "join")) && count == 2) {
        int found = -1;
        int empty = -1;
        if (game || !Identifier(words[1])) {
            Append(out, "ERROR leave current game or use a valid game name\n");
            return;
        }
        for (int i = 0; i < GAMES; ++i) {
            if (!games[i].stage && empty < 0) {
                empty = i;
            }
            if (games[i].stage && Equal(games[i].name, words[1])) {
                found = i;
            }
        }
        if (Equal(words[0], "create")) {
            if (found >= 0 || empty < 0) {
                Append(out, "ERROR game exists or no free rooms\n");
                return;
            }
            found = empty;
            game = &games[found];
            ZeroMemory(game, sizeof(*game));
            Copy(game->name, words[1], NAME_SIZE);
            game->players[0] = slot;
            game->players[1] = -1;
            game->stage = 1;
            session->side = 0;
        } else {
            if (found < 0 || games[found].stage != 1) {
                Append(out, "ERROR game not found or full\n");
                return;
            }
            game = &games[found];
            game->players[1] = slot;
            game->stage = 2;
            session->side = 1;
            Notice(game->players[0], "Opponent joined. Place fleet and use ready.");
        }
        session->game = found;
        session->notice[0] = 0;
        Append(out, "OK GAME ");
        Append(out, words[1]);
        Append(out, "\n");
    } else if ((Equal(words[0], "status") || Equal(words[0], "board")) && count == 1) {
        Status(out, session);
    } else if ((Equal(words[0], "leave") || Equal(words[0], "quit")) && count == 1) {
        LeaveGame(slot);
        if (Equal(words[0], "quit")) {
            session->user = -1;
        }
        Append(out, "OK BYE\n");
    } else if (Equal(words[0], "help") && count == 1) {
        Append(out, "OK COMMANDS\nlist | create NAME | join NAME | stats [LOGIN]\n"
                    "auto | clear | place A1 H | ready | shoot B7 | board | status\n"
                    "leave | quit | help\nFleet order: 4 3 3 2 2 2 1 1 1 1; H/V direction.\n"
                    "Ships cannot touch, even diagonally. Hit keeps turn.\n"
                    "Use board/status to refresh. Leaving battle counts as defeat.\n");
    } else if (!game) {
        Append(out, "ERROR join or create a game first\n");
    } else if (Equal(words[0], "auto") && count == 1) {
        if (game->stage > 2 || game->ready[session->side]) {
            Append(out, "ERROR fleet is locked\n");
        } else {
            AutoPlace(&game->boards[session->side], ++randomSeed);
            Append(out, "OK FLEET 10 ships, 20 cells\n");
        }
    } else if (Equal(words[0], "clear") && count == 1) {
        if (game->stage > 2 || game->ready[session->side]) {
            Append(out, "ERROR fleet is locked\n");
        } else {
            ZeroMemory(&game->boards[session->side], sizeof(Board));
            Append(out, "OK CLEARED\n");
        }
    } else if (Equal(words[0], "place") && count == 3) {
        int x, y;
        if (game->stage > 2 || game->ready[session->side] || !Coordinate(words[1], &x, &y) ||
            !(Equal(words[2], "H") || Equal(words[2], "V")) ||
            !Place(&game->boards[session->side], x, y, Equal(words[2], "H"))) {
            Append(out, "ERROR invalid placement or fleet locked\n");
        } else {
            Append(out, "OK PLACED\n");
        }
    } else if (Equal(words[0], "ready") && count == 1) {
        if (game->stage > 2 || game->boards[session->side].placed != SHIPS) {
            Append(out, "ERROR place all 10 ships before ready\n");
        } else {
            game->ready[session->side] = 1;
            if (game->players[1] >= 0 && game->ready[0] && game->ready[1]) {
                game->stage = 3;
                game->turn = 0;
                Notice(game->players[0], "Battle started. Your turn.");
                Notice(game->players[1], "Battle started. Opponent's turn.");
            }
            Append(out, "OK READY\n");
        }
    } else if (Equal(words[0], "shoot") && count == 2) {
        int x, y, result;
        int other = game->players[1 - session->side];
        Text message = {0};
        if (game->stage != 3 || game->turn != session->side || !Coordinate(words[1], &x, &y)) {
            Append(out, "ERROR not your turn, invalid coordinate or battle not started\n");
            return;
        }
        result = Shoot(&game->boards[1 - session->side], x, y);
        if (result < 0) {
            Append(out, "ERROR already fired here\n");
            return;
        }
        Append(&message, result == 0   ? "MISS "
                         : result == 1 ? "HIT "
                         : result == 2 ? "SUNK "
                                       : "VICTORY ");
        Append(&message, words[1]);
        Append(out, "OK ");
        Append(out, message.data);
        Append(out, "\n");
        if (result == 3) {
            Finish(game, session->side);
        } else {
            Notice(other, message.data);
            if (!result) {
                game->turn = 1 - session->side;
            }
        }
    } else {
        Append(out, "ERROR unknown command; use help\n");
    }
}

static BOOL WINAPI ConsoleHandler(DWORD event) {
    if (event == CTRL_C_EVENT || event == CTRL_BREAK_EVENT || event == CTRL_CLOSE_EVENT) {
        SetEvent(stopEvent);
        return TRUE;
    }
    return FALSE;
}

int wmain(int argc, wchar_t **argv) {
    char space[NAME_SIZE] = "fleet";
    wchar_t name[128], lockPath[MAX_PATH];
    HANDLE mutex, mapping, databaseLock;
    HANDLE waits[2];
    DWORD length;
    int explicitPath = 0;
    for (int i = 1; i < argc; ++i) {
        if (lstrcmpW(argv[i], L"--name") == 0 && i + 1 < argc) {
            if (!Narrow(argv[++i], space, NAME_SIZE) || !Identifier(space)) {
                Error("ERROR invalid server name\n");
                return 1;
            }
        } else if (lstrcmpW(argv[i], L"--stats") == 0 && i + 1 < argc) {
            if (lstrlenW(argv[++i]) >= MAX_PATH - 6) {
                Error("ERROR statistics path too long\n");
                return 1;
            }
            lstrcpyW(statsPath, argv[i]);
            explicitPath = 1;
        } else {
            Error("Usage: server.exe [--name NAME] [--stats PATH]\n");
            return 1;
        }
    }
    if (!explicitPath) {
        length = GetModuleFileNameW(NULL, statsPath, MAX_PATH);
        if (!length || length >= MAX_PATH - 25) {
            Fatal("GetModuleFileNameW");
        }
        while (length && statsPath[length - 1] != L'\\') {
            --length;
        }
        statsPath[length] = 0;
        lstrcatW(statsPath, L"data");
        if (!CreateDirectoryW(statsPath, NULL) && GetLastError() != ERROR_ALREADY_EXISTS) {
            Fatal("create data directory");
        }
        lstrcatW(statsPath, L"\\stats.dat");
    }
    WideSuffix(temporaryPath, statsPath, L".tmp");
    WideSuffix(lockPath, statsPath, L".lock");
    ObjectName(name, space, "mutex", -1);
    mutex = CreateMutexW(NULL, TRUE, name);
    if (!mutex) {
        Fatal("CreateMutexW");
    }
    if (GetLastError() == ERROR_ALREADY_EXISTS) {
        Error("ERROR server name is in use; close old server and clients\n");
        CloseHandle(mutex);
        return 1;
    }
    databaseLock = CreateFileW(lockPath, GENERIC_READ | GENERIC_WRITE, 0, NULL, OPEN_ALWAYS,
                               FILE_ATTRIBUTE_NORMAL, NULL);
    if (databaseLock == INVALID_HANDLE_VALUE) {
        Fatal("lock statistics file");
    }
    LoadStatistics();
    ObjectName(name, space, "map", -1);
    mapping =
        CreateFileMappingW(INVALID_HANDLE_VALUE, NULL, PAGE_READWRITE, 0, sizeof(Shared), name);
    if (!mapping || GetLastError() == ERROR_ALREADY_EXISTS) {
        Fatal("CreateFileMappingW: name must be unused");
    }
    shared = MapViewOfFile(mapping, FILE_MAP_ALL_ACCESS, 0, 0, sizeof(Shared));
    if (!shared) {
        Fatal("MapViewOfFile");
    }
    ZeroMemory(shared, sizeof(*shared));
    shared->magic = MAGIC;
    shared->version = VERSION;
    shared->bytes = sizeof(*shared);
    shared->pid = GetCurrentProcessId();
    Birth(&shared->born);
    ObjectName(name, space, "requests", -1);
    requestEvent = CreateEventW(NULL, TRUE, FALSE, name);
    if (!requestEvent || GetLastError() == ERROR_ALREADY_EXISTS) {
        Fatal("CreateEventW(requests)");
    }
    stopEvent = CreateEventW(NULL, TRUE, FALSE, NULL);
    if (!stopEvent) {
        Fatal("CreateEventW(stop)");
    }
    for (int i = 0; i < CLIENTS; ++i) {
        ObjectName(name, space, "reply", i);
        replies[i] = CreateEventW(NULL, FALSE, FALSE, name);
        if (!replies[i] || GetLastError() == ERROR_ALREADY_EXISTS) {
            Fatal("CreateEventW(reply)");
        }
        sessions[i].user = -1;
        sessions[i].game = -1;
    }
    if (!SetConsoleCtrlHandler(ConsoleHandler, TRUE)) {
        Fatal("SetConsoleCtrlHandler");
    }
    randomSeed = GetTickCount();
    shared->running = 1;
    if (!ReleaseMutex(mutex)) {
        Fatal("ReleaseMutex");
    }
    Print("READY server=");
    Print(space);
    Print("; memory map; Ctrl+C to stop\n");
    waits[0] = stopEvent;
    waits[1] = requestEvent;
    for (;;) {
        DWORD wait = WaitForMultipleObjects(2, waits, FALSE, 500);
        if (wait == WAIT_OBJECT_0) {
            break;
        }
        if (wait == WAIT_FAILED) {
            Fatal("WaitForMultipleObjects");
        }
        if (!Lock(mutex)) {
            Fatal("lock shared memory");
        }
        ReapClients();
        for (int i = 0; i < CLIENTS; ++i) {
            Mailbox *mail = &shared->slots[i];
            if (mail->pid && mail->pending) {
                Text answer = {0};
                mail->command[COMMAND_SIZE - 1] = 0;
                HandleCommand(i, mail->command, &answer);
                Copy(mail->answer, answer.data, TEXT_SIZE);
                mail->completed = mail->request;
                mail->pending = 0;
                if (!SetEvent(replies[i])) {
                    Fatal("SetEvent(reply)");
                }
            }
        }
        if (!ResetEvent(requestEvent) || !ReleaseMutex(mutex)) {
            Fatal("release request transaction");
        }
    }
    if (Lock(mutex)) {
        shared->running = 0;
        for (int i = 0; i < CLIENTS; ++i) {
            SetEvent(replies[i]);
        }
        ReleaseMutex(mutex);
    }
    SetConsoleCtrlHandler(ConsoleHandler, FALSE);
    for (int i = 0; i < CLIENTS; ++i) {
        if (sessions[i].process) {
            CloseHandle(sessions[i].process);
        }
        CloseHandle(replies[i]);
    }
    UnmapViewOfFile(shared);
    CloseHandle(mapping);
    CloseHandle(requestEvent);
    CloseHandle(stopEvent);
    CloseHandle(mutex);
    CloseHandle(databaseLock);
    Print("STOPPED\n");
    return 0;
}
