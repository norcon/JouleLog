#include <string.h>

#include "logfile.h"
#include "writer.h"

static uint8_t buf[WRITER_BYTES];
static size_t fill;     // bytes in the buffer, the last record may be incomplete
static size_t written;  // bytes handed to the card but not yet synced
static uint32_t synced_ms;

static size_t whole(void) { return fill - fill % sizeof(record_t); }

static void release(size_t n)
{
    memmove(buf, buf + n, fill - n);
    fill -= n;
    written = 0;
}

size_t writer_space(void) { return WRITER_BYTES - fill; }

void writer_add(const void *data, size_t len)
{
    memcpy(buf + fill, data, len);
    fill += len;
}

static bool put(void)
{
    size_t n = whole() - written;
    if (n && !logfile_write(buf + written, n)) {
        written = 0;  // nothing unsynced can be trusted, write it all again
        return false;
    }
    written += n;
    return true;
}

static bool sync_now(void)
{
    if (!written) return true;
    if (!logfile_sync()) {
        written = 0;
        return false;
    }
    release(written);
    return true;
}

bool writer_run(uint32_t now_ms)
{
    bool due = now_ms - synced_ms >= WRITER_SYNC_MS || fill == WRITER_BYTES;
    if ((due || whole() - written >= WRITER_CHUNK) && !put()) return false;
    if (!due) return true;
    synced_ms = now_ms;
    return sync_now();
}

bool writer_flush(void) { return put() && sync_now(); }

void writer_drop(void) { release(whole()); }
