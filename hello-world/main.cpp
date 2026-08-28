// hello-world — minimal Kindle cross-compile smoke test.
// No GTK, no VNC, no external libs. Just proves the toolchain + sysroot
// can produce a working ARM binary that runs on the Kindle.
//
// Reads a host string from argv[1] (defaults to "Kindle") and writes
// "hello, <host>!\n" to stdout. The Kindle has stdout routed to a log
// file when launched from KUAL, or to the console over SSH.

#include <cstdio>
#include <cstring>

int main(int argc, char** argv) {
    const char* who = (argc > 1 && argv[1] && *argv[1]) ? argv[1] : "Kindle";
    std::printf("hello, %s!\n", who);
    return (std::strcmp(who, "Kindle") == 0) ? 0 : 1;
}
