// x86-64 packed EDK ABI and a loopback server. No external account required.
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <assert.h>
#include <unistd.h>
#include <sys/wait.h>
#include <netinet/in.h>
#include <sys/socket.h>
#pragma pack(push, 1)
typedef struct {
    union {
        void *p;
        int i;
        char raw[16];
    };
    uint32_t type;
} Value;
#pragma pack(pop)
#define CMD(x) extern void pop3_##x(Value *, int, Value *)
CMD(fnConnectServer);
CMD(fnGetMailInfo);
CMD(fnReceiveMail);
CMD(fnGetSubject);
CMD(fnMailDestroy);
CMD(fnDisConnectServer);
extern uintptr_t pop3_ProcessNotifyLib(int, uintptr_t, uintptr_t);
static uintptr_t host(int code, uintptr_t x, uintptr_t y) {
    if (code == 2024)
        return (uintptr_t)calloc(1, x);
    if (code == 2025)
        free((void *)x);
    return 0;
}
int main() {
    alarm(15);
    struct sockaddr_in a = {.sin_family = AF_INET, .sin_addr.s_addr = htonl(INADDR_LOOPBACK)};
    int sock = socket(AF_INET, SOCK_STREAM, 0);
    socklen_t size = sizeof(a);
    assert(sock >= 0 && !bind(sock, (void *)&a, size) && !listen(sock, 1) &&
           !getsockname(sock, (void *)&a, &size));
    pid_t pid = fork();
    assert(pid >= 0);
    if (!pid) {
        alarm(12);
        int client = accept(sock, NULL, NULL);
        assert(client >= 0);
        FILE *f = fdopen(client, "r");
        dprintf(client, "+OK test\r\n");
        char buf[1024];
        while (fgets(buf, sizeof(buf), f)) {
            if (!strncmp(buf, "STAT", 4))
                dprintf(client, "+OK 1 95\r\n");
            else if (!strncmp(buf, "RETR 1", 6))
                dprintf(client, "+OK\r\nSubject: =?UTF-8?B?5rWL6K+V?=\r\n\r\ntest\r\n.\r\n");
            else
                dprintf(client, "+OK\r\n");
            if (!strncmp(buf, "QUIT", 4))
                _exit(0);
        }
        _exit(2);
    }
    close(sock);
    pop3_ProcessNotifyLib(1, (uintptr_t)host, 0);
    enum { I = 0x80000301, T = 0x80000004 };
    Value args[] = {{.p = "127.0.0.1", .type = T}, {.i = ntohs(a.sin_port), .type = I},
                    {.p = "test", .type = T},      {.p = "local", .type = T},
                    {.i = 5000, .type = I},        {.i = 0, .type = I}},
          out = {0};
    pop3_fnConnectServer(&out, 6, args);
    assert(out.i);
    int count = 0, bytes = 0;
    Value stat[] = {{.p = &count, .type = I}, {.p = &bytes, .type = I}};
    pop3_fnGetMailInfo(&out, 2, stat);
    assert(out.i && count == 1 && bytes == 95);
    Value id = {.i = 1, .type = I}, mail = {0};
    pop3_fnReceiveMail(&mail, 1, &id);
    assert(mail.p);
    mail.type = 0x20001;
    pop3_fnGetSubject(&out, 1, &mail);
    assert(out.p && !strcmp(out.p, "测试"));
    free(out.p);
    pop3_fnMailDestroy(&out, 1, &mail);
    free(mail.p);
    pop3_fnDisConnectServer(&out, 0, NULL);
    int status = 0;
    waitpid(pid, &status, 0);
    assert(status == 0);
    puts("PASS Linux x64 POP3 loopback STAT RETR MIME UTF8 QUIT");
    return 0;
}
