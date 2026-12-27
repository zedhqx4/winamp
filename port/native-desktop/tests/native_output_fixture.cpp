#include "OUT.H"

namespace {
int opened = 0;
int paused = 0;
int bytes_written = 0;

void WINAMP_PLUGIN_CALL fixture_init() { opened = 0; paused = 0; bytes_written = 0; }
void WINAMP_PLUGIN_CALL fixture_quit() { opened = 0; }
int WINAMP_PLUGIN_CALL fixture_open(int, int, int, int, int) { opened = 1; return 33; }
void WINAMP_PLUGIN_CALL fixture_close() { opened = 0; }
int WINAMP_PLUGIN_CALL fixture_write(char *buffer, int length) { if (!opened || !buffer || length < 0) return -1; bytes_written += length; return 0; }
int WINAMP_PLUGIN_CALL fixture_can_write() { return 8192 - bytes_written; }
int WINAMP_PLUGIN_CALL fixture_is_playing() { return opened; }
int WINAMP_PLUGIN_CALL fixture_pause(int value) { const int previous = paused; paused = value != 0; return previous; }
void WINAMP_PLUGIN_CALL fixture_set_volume(int) {}
void WINAMP_PLUGIN_CALL fixture_set_pan(int) {}
void WINAMP_PLUGIN_CALL fixture_flush(int) { bytes_written = 0; }
int WINAMP_PLUGIN_CALL fixture_output_time() { return 234; }
int WINAMP_PLUGIN_CALL fixture_written_time() { return 267; }

Out_Module module = {
    OUT_VER,
    const_cast<char *>("Winamp native ABI test module"),
    65536,
    nullptr,
    nullptr,
    nullptr,
    nullptr,
    fixture_init,
    fixture_quit,
    fixture_open,
    fixture_close,
    fixture_write,
    fixture_can_write,
    fixture_is_playing,
    fixture_pause,
    fixture_set_volume,
    fixture_set_pan,
    fixture_flush,
    fixture_output_time,
    fixture_written_time
};

} // namespace

extern "C" WINAMP_PLUGIN_EXPORT Out_Module *WINAMP_PLUGIN_CALL winampGetOutModule(void)
{
    return &module;
}
