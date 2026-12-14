#include "common.h"

typedef struct {
    HANDLE mutex;
    HANDLE mapping;
    HANDLE requests;
    HANDLE reply;
    HANDLE server;
    Shared *shared;
    int slot;
    DWORD sequence;
} Connection;

static int Exchange(Connection *connection, const char *command, char *answer) {
    HANDLE waits[2] = {connection->server, connection->reply};
    Mailbox *mail = &connection->shared->slots[connection->slot];
    DWORD result;
    if (!Lock(connection->mutex)) {
        Error("ERROR cannot lock shared memory\n");
        return 0;
    }
    if (!connection->shared->running || !Alive(connection->server) ||
        mail->pid != GetCurrentProcessId()) {
        ReleaseMutex(connection->mutex);
        Error("ERROR server stopped\n");
        return 0;
    }
    ResetEvent(connection->reply);
    ++connection->sequence;
    mail->request = connection->sequence;
    Copy(mail->command, command, COMMAND_SIZE);
    mail->pending = 1;
    if (!SetEvent(connection->requests) || !ReleaseMutex(connection->mutex)) {
        Fatal("submit request");
    }
    result = WaitForMultipleObjects(2, waits, FALSE, 15000);
    if (result != WAIT_OBJECT_0 + 1) {
        Error(result == WAIT_TIMEOUT ? "ERROR server response timed out\n"
                                     : "ERROR server stopped\n");
        return 0;
    }
    if (!Lock(connection->mutex)) {
        Error("ERROR cannot read response\n");
        return 0;
    }
    if (!connection->shared->running || mail->pid != GetCurrentProcessId() ||
        mail->completed != connection->sequence) {
        ReleaseMutex(connection->mutex);
        Error("ERROR server stopped or invalid response\n");
        return 0;
    }
    mail->answer[TEXT_SIZE - 1] = 0;
    Copy(answer, mail->answer, TEXT_SIZE);
    if (!ReleaseMutex(connection->mutex)) {
        Fatal("ReleaseMutex");
    }
    return 1;
}

static void CloseConnection(Connection *connection) {
    if (connection->slot >= 0 && connection->shared && connection->mutex &&
        Lock(connection->mutex)) {
        Mailbox *mail = &connection->shared->slots[connection->slot];
        if (mail->pid == GetCurrentProcessId()) {
            mail->pid = 0;
            SetEvent(connection->requests);
        }
        ReleaseMutex(connection->mutex);
    }
    if (connection->shared) {
        UnmapViewOfFile(connection->shared);
    }
    if (connection->mapping) {
        CloseHandle(connection->mapping);
    }
    if (connection->mutex) {
        CloseHandle(connection->mutex);
    }
    if (connection->requests) {
        CloseHandle(connection->requests);
    }
    if (connection->reply) {
        CloseHandle(connection->reply);
    }
    if (connection->server) {
        CloseHandle(connection->server);
    }
}

static int Connect(Connection *connection, const char *space) {
    wchar_t name[128];
    int valid;
    ObjectName(name, space, "mutex", -1);
    connection->mutex = OpenMutexW(SYNCHRONIZE | MUTEX_MODIFY_STATE, FALSE, name);
    if (!connection->mutex) {
        Error("ERROR server not found; start server.exe first\n");
        return 0;
    }
    ObjectName(name, space, "map", -1);
    connection->mapping = OpenFileMappingW(FILE_MAP_ALL_ACCESS, FALSE, name);
    if (!connection->mapping) {
        Error("ERROR shared memory unavailable\n");
        return 0;
    }
    connection->shared =
        MapViewOfFile(connection->mapping, FILE_MAP_ALL_ACCESS, 0, 0, sizeof(Shared));
    if (!connection->shared) {
        Error("ERROR cannot map shared memory\n");
        return 0;
    }
    ObjectName(name, space, "requests", -1);
    connection->requests = OpenEventW(EVENT_MODIFY_STATE, FALSE, name);
    if (!connection->requests || !Lock(connection->mutex)) {
        Error("ERROR server is not ready\n");
        return 0;
    }
    valid = connection->shared->magic == MAGIC && connection->shared->version == VERSION &&
            connection->shared->bytes == sizeof(Shared) && connection->shared->running;
    if (valid) {
        connection->server = ProcessHandle(connection->shared->pid, connection->shared->born);
        valid = Alive(connection->server);
    }
    if (!valid) {
        ReleaseMutex(connection->mutex);
        Error("ERROR incompatible protocol or server stopped\n");
        return 0;
    }
    for (int i = 0; i < CLIENTS; ++i) {
        if (!connection->shared->slots[i].pid) {
            Mailbox *mail = &connection->shared->slots[i];
            ObjectName(name, space, "reply", i);
            connection->reply = OpenEventW(SYNCHRONIZE | EVENT_MODIFY_STATE, FALSE, name);
            if (!connection->reply) {
                break;
            }
            ZeroMemory(mail, sizeof(*mail));
            mail->pid = GetCurrentProcessId();
            Birth(&mail->born);
            connection->slot = i;
            break;
        }
    }
    ReleaseMutex(connection->mutex);
    if (connection->slot < 0) {
        Error("ERROR no free client slots\n");
        return 0;
    }
    return 1;
}

int wmain(int argc, wchar_t **argv) {
    Connection connection = {0};
    char space[NAME_SIZE] = "fleet";
    char login[NAME_SIZE] = {0};
    char command[COMMAND_SIZE], answer[TEXT_SIZE];
    int batch = 0, exitCode = 0;
    connection.slot = -1;
    for (int i = 1; i < argc; ++i) {
        if (lstrcmpW(argv[i], L"--name") == 0 && i + 1 < argc) {
            if (!Narrow(argv[++i], space, NAME_SIZE) || !Identifier(space)) {
                Error("ERROR invalid server name\n");
                return 1;
            }
        } else if (lstrcmpW(argv[i], L"--login") == 0 && i + 1 < argc) {
            if (!Narrow(argv[++i], login, NAME_SIZE) || !Identifier(login)) {
                Error("ERROR invalid login\n");
                return 1;
            }
        } else if (lstrcmpW(argv[i], L"--batch") == 0) {
            batch = 1;
        } else {
            Error("Usage: client.exe [--name NAME] [--login LOGIN] [--batch]\n");
            return 1;
        }
    }
    if (!login[0]) {
        Print("Login: ");
        if (ReadLine(login, sizeof(login)) != 1 || !Identifier(login)) {
            Error("ERROR login: 1..31 ASCII letters, digits, _ or -\n");
            return 1;
        }
    }
    if (!Connect(&connection, space)) {
        CloseConnection(&connection);
        return 1;
    }
    {
        Text request = {0};
        Append(&request, "login ");
        Append(&request, login);
        if (!Exchange(&connection, request.data, answer)) {
            CloseConnection(&connection);
            return 1;
        }
    }
    Print(answer);
    if (batch) {
        Print("END\n");
    }
    if (answer[0] != 'O') {
        CloseConnection(&connection);
        return 1;
    }
    if (!batch) {
        Print("BATTLESHIP | 10x10 | type help for commands\n");
    }
    for (;;) {
        int read;
        char parsed[COMMAND_SIZE];
        char *words[2];
        int quitting;
        if (!batch) {
            Print("fleet> ");
        }
        read = ReadLine(command, sizeof(command));
        if (read < 0) {
            Print("ERROR command too long\n");
            if (batch) {
                Print("END\n");
            }
            continue;
        }
        if (!read) {
            Copy(command, "quit", sizeof(command));
        }
        if (!command[0]) {
            if (batch) {
                Print("ERROR empty command\nEND\n");
            }
            continue;
        }
        Copy(parsed, command, sizeof(parsed));
        quitting = Tokens(parsed, words, 2) == 1 && Equal(words[0], "quit");
        if (!Exchange(&connection, command, answer)) {
            exitCode = 1;
            break;
        }
        Print(answer);
        if (batch) {
            Print("END\n");
        }
        if (quitting) {
            break;
        }
    }
    CloseConnection(&connection);
    return exitCode;
}
