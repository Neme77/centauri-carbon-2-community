/* Offline tests. The worker files in the current directory are data inputs only. */
#undef NDEBUG
#define main unused_panel_main
#include "../src/main.c"
#undef main
#include <assert.h>

#define BASE "https://github.com/Neme77/centauri-carbon-2-community/releases/download/example/"
#define CLASSIC BASE "CC2_Control_1.2.41_R426_Panel_Update.cc2update"
#define LARGE BASE "CC2L_Control_1.2.41_R426_Panel_Update.cc2update"
#define ROW(url,chan,from,version) "{\"url\":\"" url "\",\"channel\":\"" chan "\",\"from\":\"" from "\",\"version\":\"" version "\",\"firmware\":\"4.5\",\"size\":11000000}"
#define INDEX(rows) "{\"schema\":1,\"expires\":2000000000,\"releases\":[" rows "]}"
#define A ROW(CLASSIC,"stable-r426-cc2","1.2.40","1.2.41")
#define L ROW(LARGE,"stable-r426-cc2l","1.2.40","1.2.41")

int main(void) {
    const char *models[] = {"cc2","cc2l"};
    const char *links[] = {CLASSIC,LARGE};
    time_t now = 1800000000;
    for (unsigned i = 0; i < 2; i++) {
        const char *m = app_panel_model_at(models[i], 1);
        assert(!strcmp(m, models[i]));
        assert(!strcmp(app_panel_model_at(models[i], 0),m));
        assert(app_catalog_for_panel(INDEX(A "," L), links[i], m, now));
        assert(app_catalog_for_panel(INDEX(L "," A), links[i], m, now));
        assert(!app_catalog_for_panel(INDEX(A "," L), links[1-i], m, now));
        assert(!app_catalog_for_panel(INDEX(A "," L), links[i], m, 2000000000));
        assert(!app_catalog_for_panel(INDEX(A "," L), links[i], "", now));
        assert(!app_catalog_for_panel("{}", links[i], m, now));
    }
    assert(!*app_panel_model_at("missing", 0));
    assert(!*app_panel_model_at("other", 0));
    assert(!*app_panel_model_at("link", 0));
    assert(!*app_panel_model_at("unsafe", 1));
    assert(!app_catalog_for_panel(INDEX(A "," A), CLASSIC, "cc2", now));
    assert(!app_catalog_for_panel(INDEX(ROW(CLASSIC,"stable-r426-cc2l","1.2.40","1.2.41")), CLASSIC, "cc2l", now));
    assert(!app_catalog_for_panel(INDEX(ROW(CLASSIC,"stable","1.2.40","1.2.41")), CLASSIC, "cc2", now));
    assert(!app_catalog_for_panel(INDEX(ROW(CLASSIC,"stable-r426-cc2","1.2.37","1.2.41")), CLASSIC, "cc2", now));
    assert(!app_catalog_for_panel(INDEX(ROW(CLASSIC,"stable-r426-cc2","1.2.40","1.2.40")), CLASSIC, "cc2", now));
    puts("PANEL_WORKER_CATALOG_PASS cc2 cc2l");
    return 0;
}
