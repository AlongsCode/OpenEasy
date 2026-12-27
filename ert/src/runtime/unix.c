/* Use the target's declarations for off_t, struct flock and struct tm. */
#define _GNU_SOURCE 1
#define _DARWIN_C_SOURCE 1
#define _FILE_OFFSET_BITS 64
#include <errno.h>
#include <fcntl.h>
#if defined(__has_include)
#  if __has_include(<iconv.h>)
#    include <iconv.h>
#  else
typedef void *iconv_t;
iconv_t iconv_open(const char *, const char *);
size_t iconv(iconv_t, char **, size_t *, char **, size_t *);
int iconv_close(iconv_t);
#  endif
#else
#  include <iconv.h>
#endif
#include <stdint.h>
#include <stdio.h>
#include <time.h>
#include <unistd.h>

enum share_flag { READ_ACCESS, WRITE_ACCESS, DENY_READ, DENY_WRITE, SHARE_FLAG_COUNT };
/* Outside the 32-bit public file API and every representable EDB record offset. */
#define SHARE_BASE (INT64_MAX - SHARE_FLAG_COUNT)

static int range_op(int fd, short type, int query, int64_t start, int64_t length) {
#if defined(F_OFD_SETLK) && defined(F_OFD_GETLK)
    struct flock lock = {0};
    lock.l_type = type;
    lock.l_whence = SEEK_SET;
    lock.l_start = start;
    lock.l_len = length;
    int result;
    do {
        result = fcntl(fd, query ? F_OFD_GETLK : F_OFD_SETLK, &lock);
    } while (result < 0 && errno == EINTR);
    if (result == 0 && query && lock.l_type != F_UNLCK) {
        errno = EAGAIN;
        return -1;
    }
    return result;
#else
    /* Process-owned F_SETLK loses all locks when ANY descriptor for this inode closes. */
    (void)fd; (void)type; (void)query; (void)start; (void)length;
    errno = ENOTSUP;
    return -1;
#endif
}

int oe_runtime_register_share(int fd, int writable, int share) {
    const int deny_read = share == 2 || share == 4;
    const int deny_write = share == 3 || share == 4;
    const int publish[] = {1, writable, deny_read, deny_write};
    const int check[] = {deny_read, deny_write, 1, writable};
    /* Publish first, then check the opposite claims. Racing incompatible opens
       cannot both succeed. OFD_GETLK ignores only this open description's own claims.
       All claims are read locks so a read-only handle can also deny future writers. */
    for (int i = 0; i < SHARE_FLAG_COUNT; ++i) {
        if (publish[i] && range_op(fd, F_RDLCK, 0, SHARE_BASE + i, 1) < 0) return -1;
    }
    for (int i = 0; i < SHARE_FLAG_COUNT; ++i) {
        if (check[i] && range_op(fd, F_WRLCK, 1, SHARE_BASE + i, 1) < 0) return -1;
    }
    return 0;
}

static int valid_range(uint64_t offset, uint64_t length) {
    return offset < SHARE_BASE && length > 0 && length <= SHARE_BASE - offset;
}

int oe_runtime_lock_range(int fd, uint64_t offset, uint64_t length, int writable) {
    if (!valid_range(offset, length)) return -1;
    if (range_op(fd, writable ? F_WRLCK : F_RDLCK, 0, offset, length) == 0) {
        if (writable || range_op(fd, F_WRLCK, 1, offset, length) == 0) return 0;
        /* A read-only descriptor cannot take F_WRLCK. Reject other readers too. */
        int error = errno;
        if (range_op(fd, F_UNLCK, 0, offset, length) < 0) return -1;
        errno = error;
    }
    return (errno == EACCES || errno == EAGAIN) ? 1 : -1;
}

int oe_runtime_unlock_range(int fd, uint64_t offset, uint64_t length) {
    if (!valid_range(offset, length)) return -1;
    return range_op(fd, F_UNLCK, 0, offset, length);
}

int oe_runtime_local_time_parts(int64_t seconds, int32_t parts[6]) {
    time_t instant = (time_t)seconds;
    struct tm local;
    if ((int64_t)instant != seconds || !localtime_r(&instant, &local)) return 0;
    if (local.tm_year > 9999 - 1900 || local.tm_year < 100 - 1900) return 0;
    parts[0] = local.tm_year + 1900;
    parts[1] = local.tm_mon + 1;
    parts[2] = local.tm_mday;
    parts[3] = local.tm_hour;
    parts[4] = local.tm_min;
    parts[5] = local.tm_sec;
    return 1;
}

size_t oe_runtime_gbk_to_utf8(const uint8_t *input, size_t length, uint8_t *output, size_t capacity) {
    iconv_t converter = iconv_open("UTF-8", "GBK");
    if (converter == (iconv_t)-1) return (size_t)-1;
    char *src = (char *)input;
    char *dst = (char *)output;
    size_t remaining = capacity;
    size_t result = iconv(converter, &src, &length, &dst, &remaining);
    iconv_close(converter);
    return result == 0 && length == 0 ? capacity - remaining : (size_t)-1;
}

size_t oe_runtime_utf8_to_gbk(const uint8_t *input, size_t length, uint8_t *output, size_t capacity) {
    iconv_t converter = iconv_open("GBK", "UTF-8");
    if (converter == (iconv_t)-1) converter = iconv_open("CP936", "UTF-8");
    if (converter == (iconv_t)-1) return (size_t)-1;
    char *src = (char *)input;
    char *dst = (char *)output;
    size_t remaining = capacity;
    while (length > 0) {
        size_t result = iconv(converter, &src, &length, &dst, &remaining);
        if (result != (size_t)-1) continue;
        if (errno == EILSEQ || errno == EINVAL) {
            if (remaining == 0) {
                iconv_close(converter);
                return (size_t)-1;
            }
            *dst++ = '?';
            --remaining;
            uint8_t lead = (uint8_t)*src;
            size_t step = (lead < 0x80u) ? 1u
                : ((lead & 0xE0u) == 0xC0u) ? 2u
                : ((lead & 0xF0u) == 0xE0u) ? 3u
                : ((lead & 0xF8u) == 0xF0u) ? 4u : 1u;
            if (step > length) step = length;
            src += step;
            length -= step;
            continue;
        }
        iconv_close(converter);
        return (size_t)-1;
    }
    iconv_close(converter);
    return capacity - remaining;
}

#if defined(__linux__)
#include <linux/fs.h>
#include <sys/ioctl.h>
#include <string.h>

/* Work through the mounted filesystem. Never write raw device blocks. */
int oe_runtime_fs_label(const char *path, char *label, size_t size, int set) {
#if defined(FS_IOC_GETFSLABEL) && defined(FS_IOC_SETFSLABEL)
    if (size != FSLABEL_MAX || !memchr(label, 0, size)) return -1;
    int fd = open(path, O_RDONLY | O_NONBLOCK | O_CLOEXEC | O_NOCTTY);
    if (fd < 0) return -1;
    int result = ioctl(fd, set ? FS_IOC_SETFSLABEL : FS_IOC_GETFSLABEL, label);
    close(fd);
    return result;
#else
    (void)path; (void)label; (void)size; (void)set;
    return -1;
#endif
}
#endif
