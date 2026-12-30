/* Stable Edition ships one immutable update verifier per model. Identify the installed
 * target without querying the display, Canvas, LAN or a user-editable setting.
 * Only the online catalog depends on this hint. The native verifiers still
 * validate the outer package and inner slot, including their firmware pins. */
#ifndef CC2_PANEL_MODEL_H
#define CC2_PANEL_MODEL_H

static const char *app_panel_model_at(const char *path, int fresh) {
    /* Called on the HTTP dispatch thread. Avoid reading 485 KiB on each UI poll. */
    static struct stat saved;
    static const char *model;
    struct stat s, end;
    char digest[65];
    int fd = open(path, O_RDONLY | O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK);
    if (fd < 0) return "";
    if (fstat(fd, &s) || !S_ISREG(s.st_mode) || s.st_uid != geteuid() ||
        (s.st_mode & 0022) || !(s.st_mode & 0111) || s.st_size != 496644) {
        close(fd);
        return "";
    }
    if (!fresh && model && saved.st_dev == s.st_dev && saved.st_ino == s.st_ino &&
        saved.st_ctim.tv_sec == s.st_ctim.tv_sec && saved.st_ctim.tv_nsec == s.st_ctim.tv_nsec &&
        saved.st_mtim.tv_sec == s.st_mtim.tv_sec && saved.st_mtim.tv_nsec == s.st_mtim.tv_nsec) {
        close(fd);
        return model;
    }
    int ok = sha256_fd(fd, digest) && !fstat(fd, &end) && s.st_size == end.st_size &&
             s.st_ctim.tv_sec == end.st_ctim.tv_sec && s.st_ctim.tv_nsec == end.st_ctim.tv_nsec;
    close(fd);
    if (!ok) return "";
    saved = s;
    model = !strcmp(digest, "014b90fef397c3ffc904cee593e30478d13328afa301192aa61b6d74c011c648") ? "cc2" :
            !strcmp(digest, "ad30a9436d3f6cc270506f48e085f896d49811edacce58e2ed8b06e75258d067") ? "cc2l" : "";
    return model;
}
#endif
