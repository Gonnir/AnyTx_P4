// Backup / restore of the home screen layout through the web editor (engine/home_files.h), and that the
// panel (app/home_store.h) reloads a file rewritten from outside.
#include <stdio.h>
#include <stdlib.h>
#include <string>
#include <unistd.h>
#include <sys/stat.h>
static std::string g_root;
const char* hal_fs_root() { return g_root.c_str(); }
bool hal_fs_mount() { return true; }
void hal_fs_run(void (*fn)(void*), void* a) { fn(a); }
#include "../src/engine/home_files.h"
#include "../src/app/home_store.h"

static int fails = 0, checks = 0;
#define CHECK(c) do { checks++; if (!(c)) { fails++; printf("FAIL line %d: %s\n", __LINE__, #c); } } while (0)

int main() {
    char tmpl[] = "anytx_home_XXXXXX"; g_root = mkdtemp(tmpl);
    mkdir((g_root + "/p").c_str(), 0775);
    HomeStore st; st.begin(g_root.c_str());
    uint8_t buf[sizeof(HomeLayout) + 64];

    // no file yet: "none"
    CHECK(HomeFiles::read(true, 0, 0, buf, sizeof buf) < 0);
    CHECK(HomeFiles::read(false, 0xFFF0, 1, buf, sizeof buf) < 0);

    // a profile's own layout: 3 pages, Virt names
    HomeLayout a; a.pages = 3; a.w[1][0] = HW_VIRT_BIG; a.wcount[1][0] = 4; snprintf(a.virt_name[0], HOME_VIRT_NAME, "HORN");
    home_sanitize(a);
    CHECK(HomeFiles::write(false, 0xFFF0, 2, (const uint8_t*)&a, sizeof a));
    long n = HomeFiles::read(false, 0xFFF0, 2, buf, sizeof buf);
    CHECK(n == (long)sizeof(HomeLayout)); CHECK(!memcmp(buf, &a, sizeof a));

    // the panel: gets its own layout when the profile is loaded
    CHECK(st.select(0xFFF0, 2, 0)); CHECK(st.hasOwn() && st.layout().pages == 3 && !strcmp(st.layout().virt_name[0], "HORN"));
    CHECK(!st.reloadIfChanged());                                    // nobody has written since the select

    // restore from outside while this very profile is live on the panel: reloads, the local (not yet written) change is lost
    st.layout().pages = 1; st.changed(true, 100);
    HomeLayout b = a; b.pages = 2; snprintf(b.virt_name[0], HOME_VIRT_NAME, "LIGHT");
    CHECK(HomeFiles::write(false, 0xFFF0, 2, (const uint8_t*)&b, sizeof b));
    CHECK(st.reloadIfChanged()); CHECK(st.layout().pages == 2 && !strcmp(st.layout().virt_name[0], "LIGHT"));
    st.poll(5000);                                                    // the old pending save does not overwrite it
    CHECK(HomeFiles::read(false, 0xFFF0, 2, buf, sizeof buf) == (long)sizeof(HomeLayout) && ((HomeLayout*)buf)->pages == 2);

    // bad data: does not write, does not signal a change
    uint8_t junk[40] = { 0x12, 3 };
    uint32_t r0 = home_file_rev().load();
    CHECK(!HomeFiles::write(false, 0xFFF0, 2, junk, sizeof junk));
    CHECK(!HomeFiles::write(true, 0, 0, (const uint8_t*)&a, 10));    // truncated v3
    CHECK(home_file_rev().load() == r0 && !st.reloadIfChanged());

    // default layout + deleting the profile's own: the panel switches to the default
    HomeLayout d; d.pages = 4; home_sanitize(d);
    CHECK(HomeFiles::write(true, 0, 0, (const uint8_t*)&d, sizeof d));
    HomeFiles::remove(0xFFF0, 2);
    CHECK(HomeFiles::read(false, 0xFFF0, 2, buf, sizeof buf) < 0);
    CHECK(st.reloadIfChanged()); CHECK(!st.hasOwn() && st.layout().pages == 4);

    // an old (v2) file can be restored too: it is written out converted to the current form
    HomeLayoutV2 v2 = {}; v2.magic = 0xA7; v2.version = 2; v2.pages = 2; v2.w[0][0] = HW_GIMBALS; v2.w[1][0] = HW_TIMER;
    CHECK(HomeFiles::write(false, 0xFFF0, 5, (const uint8_t*)&v2, sizeof v2));
    n = HomeFiles::read(false, 0xFFF0, 5, buf, sizeof buf);
    CHECK(n == (long)sizeof(HomeLayout) && buf[1] == 3 && ((HomeLayout*)buf)->pages == 2);

    if (system((std::string("rm -rf ") + g_root).c_str())) {}
    printf("%d checks, %d failures\n", checks, fails);
    return fails ? 1 : 0;
}
