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
    model = !strcmp(digest, "6006edf0ebc7500ae4d13e2d5329098d36b888850b4ca6c354b523964dff5b21") ? "cc2" :
            !strcmp(digest, "ca555a7cd884f3c8c73c05636d65eb916d3330bbb664573a6fdcd34d991f6ac0") ? "cc2l" : "";
    return model;
}
#endif
