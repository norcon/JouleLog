#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "logfile.h"
#include "writer.h"

// a card that keeps only synced data when something goes wrong
#define RECORDS 20000
static unsigned char seen[RECORDS], pending[1 << 20];
static size_t pending_len;
static int fail_write, fail_sync;

static void lose(void) { pending_len = 0; }

bool logfile_write(const void *data, size_t len)
{
    assert(len % sizeof(record_t) == 0);
    if (fail_write) { fail_write--; lose(); return false; }
    memcpy(pending + pending_len, data, len);
    pending_len += len;
    return true;
}

bool logfile_sync(void)
{
    if (fail_sync) { fail_sync--; lose(); return false; }
    for (size_t off = 0; off < pending_len; off += sizeof(record_t)) {
        record_t r;
        memcpy(&r, pending + off, sizeof r);
        assert(r.id < RECORDS);
        seen[r.id] = 1;
    }
    pending_len = 0;
    return true;
}

int main(void)
{
    // records arrive in odd sized pieces while writes and syncs fail now and then
    static record_t all[RECORDS];
    for (int i = 0; i < RECORDS; i++) all[i].id = i;
    const unsigned char *src = (const unsigned char *)all;
    size_t total = sizeof all, pos = 0;
    uint32_t now = 0;
    for (int step = 1; pos < total; step++, now += 50) {
        size_t n = 1000 + step * 37 % 3000;
        if (n > total - pos) n = total - pos;
        if (n > writer_space()) n = writer_space();
        writer_add(src + pos, n);
        pos += n;
        if (step % 41 == 0) fail_write = 1;
        if (step % 67 == 0) fail_sync = 1;
        writer_run(now);
    }
    fail_write = fail_sync = 0;
    assert(writer_flush());
    for (int i = 0; i < RECORDS; i++) assert(seen[i]);

    // without failures at most half a second of data is not yet on the card
    memset(seen, 0, sizeof seen);
    now += 1000;
    writer_run(now);
    for (int i = 0; i < 200; i++) {
        writer_add(&all[i], sizeof *all);
        assert(writer_run(now + i * 10));
        if (i >= 60) assert(seen[i - 60]);
    }
    puts("writer ok");
    return 0;
}
