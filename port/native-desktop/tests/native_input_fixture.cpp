#include "IN2.H"

#include <cstring>

namespace {
int playing = 0;
int paused = 0;
int position_ms = 0;
int volume = 255;
int pan = 0;

int WINAMP_PLUGIN_CALL fixture_init() { playing = 0; paused = 0; position_ms = 0; return IN_INIT_SUCCESS; }
void WINAMP_PLUGIN_CALL fixture_quit() { playing = 0; }
int WINAMP_PLUGIN_CALL fixture_play(const in_char *filename) {
    if (!filename || !*filename) return -1;
    playing = 1; paused = 0; position_ms = 0; return 0;
}
void WINAMP_PLUGIN_CALL fixture_pause() { paused = 1; }
void WINAMP_PLUGIN_CALL fixture_unpause() { paused = 0; }
int WINAMP_PLUGIN_CALL fixture_is_paused() { return paused; }
void WINAMP_PLUGIN_CALL fixture_stop() { playing = 0; paused = 0; position_ms = 0; }
int WINAMP_PLUGIN_CALL fixture_length() { return 12345; }
int WINAMP_PLUGIN_CALL fixture_output_time() { return position_ms; }
void WINAMP_PLUGIN_CALL fixture_set_output_time(int value) { position_ms = value < 0 ? 0 : value; }
void WINAMP_PLUGIN_CALL fixture_set_volume(int value) { volume = value; }
void WINAMP_PLUGIN_CALL fixture_set_pan(int value) { pan = value; }
void fixture_get_file_info(const in_char *, in_char *title, int *length) {
    if (title) std::strcpy(title, "Native test track");
    if (length) *length = 12345;
}
int WINAMP_PLUGIN_CALL fixture_is_our_file(const in_char *filename) {
    return filename && std::strstr(filename, ".fixture") != nullptr;
}
void WINAMP_PLUGIN_CALL fixture_noop() {}
void WINAMP_PLUGIN_CALL fixture_savsa_init(int, int) {}
void WINAMP_PLUGIN_CALL fixture_sa_pcm(void *, int, int, int) {}
int WINAMP_PLUGIN_CALL fixture_sa_get_mode() { return 1; }
int WINAMP_PLUGIN_CALL fixture_sa_add(void *, int, int) { return 0; }
int WINAMP_PLUGIN_CALL fixture_vsa_get_mode(int *spec, int *wave) { if (spec) *spec = 2; if (wave) *wave = 2; return 0; }
int WINAMP_PLUGIN_CALL fixture_vsa_add(void *, int) { return 0; }
void WINAMP_PLUGIN_CALL fixture_vsa_set_info(int, int) {}
int WINAMP_PLUGIN_CALL fixture_dsp_active() { return 0; }
int WINAMP_PLUGIN_CALL fixture_dsp_samples(short *, int samples, int, int, int) { return samples; }
void WINAMP_PLUGIN_CALL fixture_eq_set(int, char[10], int) {}
void WINAMP_PLUGIN_CALL fixture_set_info(int, int, int, int) {}

In_Module module = {};

void initialize_module() {
    module.version = IN_VER;
    module.description = const_cast<char *>("Winamp native input ABI test module");
    module.FileExtensions = const_cast<char *>("fixture\\0Native test audio\\0");
    module.is_seekable = 1;
    module.UsesOutputPlug = IN_MODULE_FLAG_USES_OUTPUT_PLUGIN;
    module.Config = nullptr;
    module.About = nullptr;
    module.Init = fixture_init;
    module.Quit = fixture_quit;
    module.GetFileInfo = fixture_get_file_info;
    module.InfoBox = nullptr;
    module.IsOurFile = fixture_is_our_file;
    module.Play = fixture_play;
    module.Pause = fixture_pause;
    module.UnPause = fixture_unpause;
    module.IsPaused = fixture_is_paused;
    module.Stop = fixture_stop;
    module.GetLength = fixture_length;
    module.GetOutputTime = fixture_output_time;
    module.SetOutputTime = fixture_set_output_time;
    module.SetVolume = fixture_set_volume;
    module.SetPan = fixture_set_pan;
    module.SAVSAInit = fixture_savsa_init;
    module.SAVSADeInit = fixture_noop;
    module.SAAddPCMData = fixture_sa_pcm;
    module.SAGetMode = fixture_sa_get_mode;
    module.SAAdd = fixture_sa_add;
    module.VSAAddPCMData = fixture_sa_pcm;
    module.VSAGetMode = fixture_vsa_get_mode;
    module.VSAAdd = fixture_vsa_add;
    module.VSASetInfo = fixture_vsa_set_info;
    module.dsp_isactive = fixture_dsp_active;
    module.dsp_dosamples = fixture_dsp_samples;
    module.EQSet = fixture_eq_set;
    module.SetInfo = fixture_set_info;
    module.outMod = nullptr;
    module.service = nullptr;
}
}

extern "C" WINAMP_PLUGIN_EXPORT In_Module *WINAMP_PLUGIN_CALL winampGetInModule2(void)
{
    initialize_module();
    return &module;
}
