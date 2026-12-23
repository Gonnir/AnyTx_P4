// A kezdőképernyő-elrendezés mentése / visszaállítása a webes szerkesztőn át (engine/home_files.h), és hogy a
// panel (app/home_store.h) a kívülről átírt fájlt újratölti.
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

    // nincs még fájl: "none"
    CHECK(HomeFiles::read(true, 0, 0, buf, sizeof buf) < 0);
    CHECK(HomeFiles::read(false, 0xFFF0, 1, buf, sizeof buf) < 0);

    // egy profil saját elrendezése: 3 oldal, Virt-nevek
    HomeLayout a; a.pages = 3; a.w[1][0] = HW_VIRT_BIG; a.wcount[1][0] = 4; snprintf(a.virt_name[0], HOME_VIRT_NAME, "HORN");
    home_sanitize(a);
    CHECK(HomeFiles::write(false, 0xFFF0, 2, (const uint8_t*)&a, sizeof a));
    long n = HomeFiles::read(false, 0xFFF0, 2, buf, sizeof buf);
    CHECK(n == (long)sizeof(HomeLayout)); CHECK(!memcmp(buf, &a, sizeof a));

    // a panel: a profil betöltésekor a saját elrendezését kapja
    CHECK(st.select(0xFFF0, 2, 0)); CHECK(st.hasOwn() && st.layout().pages == 3 && !strcmp(st.layout().virt_name[0], "HORN"));
    CHECK(!st.reloadIfChanged());                                    // a select óta nem írt senki

    // visszaállítás kívülről, miközben a panelen éppen ez a profil él: újratölt, a helyi (még ki nem írt) változás elvész
    st.layout().pages = 1; st.changed(true, 100);
    HomeLayout b = a; b.pages = 2; snprintf(b.virt_name[0], HOME_VIRT_NAME, "LIGHT");
    CHECK(HomeFiles::write(false, 0xFFF0, 2, (const uint8_t*)&b, sizeof b));
    CHECK(st.reloadIfChanged()); CHECK(st.layout().pages == 2 && !strcmp(st.layout().virt_name[0], "LIGHT"));
    st.poll(5000);                                                    // a régi függő mentés nem írja felül
    CHECK(HomeFiles::read(false, 0xFFF0, 2, buf, sizeof buf) == (long)sizeof(HomeLayout) && ((HomeLayout*)buf)->pages == 2);

    // hibás adat: nem ír, nem jelez változást
    uint8_t junk[40] = { 0x12, 3 };
    uint32_t r0 = home_file_rev().load();
    CHECK(!HomeFiles::write(false, 0xFFF0, 2, junk, sizeof junk));
    CHECK(!HomeFiles::write(true, 0, 0, (const uint8_t*)&a, 10));    // csonka v3
    CHECK(home_file_rev().load() == r0 && !st.reloadIfChanged());

    // alapelrendezés + a profil sajátjának törlése: a panel az alapra vált
    HomeLayout d; d.pages = 4; home_sanitize(d);
    CHECK(HomeFiles::write(true, 0, 0, (const uint8_t*)&d, sizeof d));
    HomeFiles::remove(0xFFF0, 2);
    CHECK(HomeFiles::read(false, 0xFFF0, 2, buf, sizeof buf) < 0);
    CHECK(st.reloadIfChanged()); CHECK(!st.hasOwn() && st.layout().pages == 4);

    // régi (v2) fájl is visszaállítható: a mai alakra hozva íródik ki
    HomeLayoutV2 v2 = {}; v2.magic = 0xA7; v2.version = 2; v2.pages = 2; v2.w[0][0] = HW_GIMBALS; v2.w[1][0] = HW_TIMER;
    CHECK(HomeFiles::write(false, 0xFFF0, 5, (const uint8_t*)&v2, sizeof v2));
    n = HomeFiles::read(false, 0xFFF0, 5, buf, sizeof buf);
    CHECK(n == (long)sizeof(HomeLayout) && buf[1] == 3 && ((HomeLayout*)buf)->pages == 2);

    if (system((std::string("rm -rf ") + g_root).c_str())) {}
    printf("%d checks, %d failures\n", checks, fails);
    return fails ? 1 : 0;
}
