// Shared start screen states. The service computes them, the renderer and its
// test consume them. The numeric values are fixed: lab_home() takes them as int.
#ifndef LAB_HOME_STATES_H
#define LAB_HOME_STATES_H
enum {
    HOME_NONE=-1,      // a RAM program is running or nothing was set yet: no home screen
    HOME_EMPTY=0,      // no profile stored
    HOME_OFFLINE=1,
    HOME_JOINING=2,
    HOME_NO_KEY=3,
    HOME_READY=4,
    HOME_THINKING=5,
    HOME_LOCKED_AI=6,
    HOME_SETUP=7,
    HOME_TRANSCRIBING=8,
    HOME_ASKING=9,     // a spoken question waits for the model's answer
    HOME_STATE_COUNT=10 // number of real states; PIN steps are a separate range
};
// Live views chosen by a local voice command. Colour indices follow the panel
// palette in boot/panel.h.
enum { VIEW_CPU=1, VIEW_RAM=2, VIEW_BAT=4, VIEW_ALL=7 };
enum { COLOR_GREEN, COLOR_ORANGE, COLOR_RED, COLOR_BLUE, COLOR_YELLOW, COLOR_CYAN,
       COLOR_PURPLE, COLOR_PINK, COLOR_WHITE, COLOR_COUNT, COLOR_KEEP=-1 };
// Touch events from lab_input(). 10 to 22 are the PIN keys.
enum {
    TAP_OTHER=1, TAP_ASK_FACT=2, TAP_SPEAK=3, TAP_VOICE_BACK=4, TAP_TRANSCRIBE=5,
    TAP_CANCEL_TRANSCRIPTION=6, TAP_ASK_VOICE=7, TAP_CANCEL_QUESTION=8,
    // M07 active listening and M08 spoken replies, above the PIN range.
    TAP_LISTEN=23, TAP_LISTEN_STOP=24, TAP_REPLIES=25, TAP_TEACH=26,
    TAP_READ_ALOUD=27, TAP_SPEECH_STOP=28,
    // M09 speech engine selection.
    TAP_MODE_LOCAL=29, TAP_MODE_OPENAI=30, TAP_HOME=31,
    // M10: INTELLIGENCE OFF/OPENAI, the local stopwatch keys, the small time
    // value on the desktop that opens the stopwatch, and TEXT ONLY.
    TAP_INTELLIGENCE=32, TAP_SW_START=33, TAP_SW_PAUSE=34, TAP_SW_RESUME=35,
    TAP_SW_RESET=36, TAP_SW_OPEN=37, TAP_TEXT_ONLY=38,
    // M11: the renderer only reports what was tapped on the settings pages.
    // The service owns page, INPUT and microphone and answers with lab_page().
    // BACK leaves a sub page, CLOSE leaves the settings. RUN_DONE: the result
    // of a one-shot (TEXT ONLY, MIC TEST, teaching again) was dismissed.
    TAP_SETTINGS_OPEN=39, TAP_SETTINGS_CLOSE=40, TAP_PAGE_TESTS=41, TAP_PAGE_HARDWARE=42,
    TAP_PAGE_BACK=43, TAP_INPUT=44, TAP_ENGINE=45, TAP_RUN_DONE=46,
    // M13: SETTINGS, POWER. The three actions in the order of lab_power.h.
    TAP_PAGE_POWER=47, TAP_POWER_RESTART=48, TAP_POWER_OFF=49, TAP_POWER_RECOVERY=50,
    TAP_POWER_CONFIRM=51, TAP_POWER_CANCEL=52,
    // 2.30: DELETE below the newest logbook entry. Only this tap deletes it.
    TAP_LOG_DELETE=53,
    // WI-FI page: symbol, settings row and its key.
    TAP_WIFI_OPEN=54, TAP_PAGE_WIFI=55, TAP_WIFI_UNLOCK=56, TAP_WIFI_SCAN=57,
    // 2.37: the settings row SPEECH, a page of its own.
    TAP_PAGE_SPEECH=58,
    // 2.39: the power key, short. The service decides, see screen_set().
    TAP_SCREEN=59
};
// M11: settings pages and explicit one-shots, shared by service and renderer.
enum { PAGE_NONE, PAGE_MAIN, PAGE_TESTS, PAGE_HARDWARE, PAGE_POWER, PAGE_CONFIRM, PAGE_WIFI, PAGE_SCAN, PAGE_SPEECH };
// The viewfinder of the scan page, one byte of brightness per point.
enum { CAM_W=120, CAM_H=160 };
enum { RUN_NONE, RUN_TEXT, RUN_MIC, RUN_TEACH };
// Local engines and the state of the selected one.
enum { ENGINE_WHISPER, ENGINE_PARAKEET, ENGINE_TINY };
enum { STT_MISSING, STT_READY, STT_DAMAGED, STT_STORAGE, STT_LOADING, STT_MEMORY, STT_INSTALLED, STT_TIMEOUT, STT_STATES };
#endif
