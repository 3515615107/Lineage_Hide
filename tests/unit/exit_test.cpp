// Host unit test for the end of a process: an app that calls exit() while its other
// threads still search the lists.  Run through tests/run.sh.
#include "rom_packages.h"

#include <cstdio>
#include <cstdlib>
#include <fcntl.h>
#include <string>
#include <thread>
#include <unistd.h>

int main(int argc, char **argv) {
    if (argc != 2) return 2;
    const std::string path = std::string(argv[1]) + "/names";
    std::FILE *file = std::fopen(path.c_str(), "w");
    if (!file) return 2;
    std::fputs("adbroot\nlineage\na_name_that_needs_memory_of_its_own\n", file);
    std::fclose(file);
    load_rom_names(open(path.c_str(), O_RDONLY | O_CLOEXEC), -1);
    for (int i = 0; i < 3; ++i) {
        std::thread([] {
            while (contains_rom_name("org.lineageos.updater")) {}
            constexpr char kMessage[] = "exit_test: the lists are gone\n";
            (void)!write(STDERR_FILENO, kMessage, sizeof(kMessage) - 1);
            _exit(1);
        }).detach();
    }
    usleep(3000);
    std::exit(0);
}
