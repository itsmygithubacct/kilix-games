#include <cairo.h>
#include <fontconfig/fontconfig.h>

int survey_main(int argc, char **argv);

int main(int argc, char **argv) {
    int result = survey_main(argc, argv);
    /* All contexts, surfaces and threads have shut down. Release Cairo's
       cached font faces before the Fontconfig objects they reference. */
    cairo_debug_reset_static_data();
    FcFini();
    return result;
}
