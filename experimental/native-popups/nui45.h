/* SPDX-License-Identifier: GPL-3.0-or-later
 * Community 4.5 only. Read one fixed preference on a gesture, without polling
 * the panel. This reader is deliberately independent of the RFID journal. */
#ifdef NUI_TEST
static int test_enabled;
static lv_obj_t *test_home, *test_cards[2];
#define HOME_WIDGET test_home
static lv_obj_t *test_settings, *test_list;
static lv_obj_t *test_chamber;
static int test_link;
#define CHAMBER_WIDGET test_chamber
static int chamber_linked(void) { return test_link; }
#define SETTINGS_MENU test_settings
#define SETTINGS_LIST test_list
#define CARD_WIDGET(k) test_cards[k]
static int popups_enabled(void) { return test_enabled; }
#else
#define HOME_WIDGET (*(lv_obj_t *volatile *)0x25edf0u)
#define SETTINGS_MENU (*(lv_obj_t *volatile *)0x25faa8u)
#define SETTINGS_LIST (*(lv_obj_t *volatile *)0x25fb34u)
#define CHAMBER_WIDGET (*(lv_obj_t *volatile *)0x25eed4u)
#define CARD_WIDGET(k) (((lv_obj_t *volatile *)0x25eeb8u)[3+(k)])
int open(const char *, int, ...);
long send(int, const void *, size_t, int);
static int chamber_linked(void) {
    char tag[2];
    int fd=open("/opt/usr/cc2-display-breath.v1",02000000 | 0100000 | 04000);
    if(fd<0)return 0;
    long n=read(fd,tag,2);
    close(fd);
    return n==2 && (tag[0]=='P'||tag[0]=='D') && tag[1]==':' ? tag[0] : 0;
}
static int popups_enabled(void) {
    static const char yes[] = "CC2_POPUPS_V1=1\n";
    char buf[sizeof(yes)];
    /* Linux ARM O_RDONLY | O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK */
    int fd = open("/opt/usr/cc2-native-popups.settings", 02000000 | 0100000 | 04000);
    if (fd < 0) return 0;
    long n = read(fd, buf, sizeof(buf));
    close(fd);
    return n == (long)sizeof(yes)-1 && !strncmp(buf, yes, sizeof(yes)-1);
}
#endif

static int choice_id(const char *id) {
    if (strlen(id) != 16) return 0;
    for (int i = 0; i < 16; ++i)
        if (!(id[i]>='a' && id[i]<='f') && !(id[i]>='0' && id[i]<='9')) return 0;
    return 1;
}
