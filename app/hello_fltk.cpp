// SPDX-License-Identifier: GPL-3.0-or-later
// M0 host proof: verifies the FLTK toolchain links and runs natively.
#include <FL/Fl.H>
#include <FL/Fl_Box.H>
#include <FL/Fl_Window.H>
#include <cstdio>
#include <cstdlib>

static void close_window(void *) {
    Fl::hide_all_windows();
    Fl::flush();
}

int main(int argc, char **argv) {
    Fl::scheme("gtk+");
    Fl_Window window(360, 120, "kscfg FLTK proof");
    Fl_Box box(20, 20, 320, 80,
               "kscfg\nFLTK native binary proof (M0)");
    box.align(FL_ALIGN_CENTER | FL_ALIGN_INSIDE);
    window.end();
    window.show(argc, argv);
    int ms = 250;
    const char *env = std::getenv("KINESIS_HELLO_MS");
    if (env != 0) {
        int parsed = std::atoi(env);
        if (parsed >= 0 && parsed <= 5000) ms = parsed;
    }
    std::printf("fltk-proof OK: window shown, auto-close in %d ms\n", ms);
    std::fflush(stdout);
    Fl::add_timeout(static_cast<double>(ms) / 1000.0, close_window, 0);
    return Fl::run();
}
