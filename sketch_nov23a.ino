/*
  Cardputer Camera Companion
  ==========================

  A photography / videography assistant for the M5Stack Cardputer.

  It turns the Cardputer into a pocket companion for planning shoots,
  tracking film rolls, logging backups, and controlling a camera via
  wired remote.

  Hardware / platform
  -------------------
  - Target: M5Stack Cardputer (ESP32 + built-in display + keyboard)
  - Uses SD card for all persistent data
  - Optional wired remote shutter via Grove port (REMOTE_SHUTTER_PIN)

  Navigation & UI
  ---------------
  - Main menu with high-level sections:
      * Projects & planning
      * Shooting tools
      * Notes (text & audio)
      * Utilities
  - Keyboard-driven:
      * Arrow keys / IJKL for movement
      * Enter / Space to select or confirm
      * Esc / ` (with Fn) to go back
  - Global deep-sleep shortcut: Opt + ` from any screen

  Projects & planning
  -------------------
  - Project tracker:
      * Multiple projects with title, notes and status
      * Create, edit, delete and reorder projects
  - Quick Shot List:
      * Simple checklist for shots to capture on a project
      * Each item can be ticked off during the shoot
  - Gear Checklist:
      * Persistent list of kit to pack and tick off
      * Ideal for “have I packed everything?” checks

  Shooting tools
  --------------
  - Remote shutter:
      * Triggers the camera via the Grove pin
  - Interval timer:
      * Repeated shutter triggers at a set interval
  - Exposure helper:
      * Stores common scene presets and suggested settings
  - Settings checker:
      * Quick reference for camera settings before shooting
  - Darkroom timer:
      * Multi-stage timer for developing film
  - Clapper board:
      * Simple visual + time read-out for syncing audio/video

  Film & backup tracking
  ----------------------
  - Roll / Take Tracker:
      * Stores film type, ISO and total frame count
      * Space key advances the shot counter
      * Counter is saved automatically between sessions
  - Backup Log:
      * Log of backup sessions with:
          · Date (YYYY/MM/DD)
          · Location
          · Free-form notes
      * Supports multiple entries with create/edit/delete

  Notes
  -----
  - Text notes:
      * Plain text notes with simple editor
      * Multiple notes stored on SD for later reference
  - Audio notes:
      * Placeholder wiring for audio note handling
        (implementation depends on external recorder wiring)

  Utilities & persistence
  -----------------------
  - Set Date & Time:
      * On-device editor for date/time
      * Stored on SD card so time persists across power-offs
      * Time file is removed if the SD card is fully reset
  - SD card reset / initialise:
      * Deletes app data files and recreates known structure
      * Useful when first preparing a new SD card
*/


#include <M5Cardputer.h>
#include <SD.h>
#include <SPI.h>
#include <math.h>
#include <stdlib.h>
#include <time.h>
#include <sys/time.h>

// ---------- SD card configuration ----------

static const int SD_CLK = 40;
static const int SD_MISO = 39;
static const int SD_MOSI = 14;
static const int SD_CS = 12;

SPIClass sdSPI(FSPI);
static bool sdAvailable = false;

static const char* PROJECTS_FILENAME = "/projects.dat";
static const char* QUICKSHOTS_FILENAME = "/quickshots.dat";
static const char* GEARCHECK_FILENAME = "/gearcheck.dat";
static const char* SCENES_FILENAME = "/scenes.dat";
static const char* TEXT_NOTES_FILENAME = "/textnotes.txt";
static const char* ROLLTRACK_FILENAME = "/rolltracker.dat";
static const char* BACKUPLOG_FILENAME = "/backuplog.dat";
static const char* TIME_DATA_FILENAME = "/time.dat";

// ---------- Remote Shutter configuration ----------

static const int REMOTE_SHUTTER_PIN = 2;  // TODO: set to correct Grove GPIO
static const int REMOTE_PULSE_MS = 100;   // ms pulse length

// ---------- Interval Timer configuration ----------

static float intervalSeconds = 0.5f;
static bool intervalRunning = false;
static uint32_t lastIntervalMillis = 0;
static bool intervalJustEntered = false;

// ---------- Project data model ----------

static const int MAX_PROJECTS = 6;
static const int MAX_NAME_LEN = 32;
static const int MAX_LOCATION_LEN = 32;
static const int MAX_SUBJECT_LEN = 32;
static const int MAX_STYLE_LEN = 32;
static const int MAX_PURPOSE_LEN = 16;
static const int MAX_SHOTS = 4;
static const int MAX_SHOT_LABEL_LEN = 24;

struct EssentialShot {
  char label[MAX_SHOT_LABEL_LEN];
  bool done;
};

struct Project {
  bool used;
  char name[MAX_NAME_LEN];
  char location[MAX_LOCATION_LEN];
  char subject[MAX_SUBJECT_LEN];
  char style[MAX_STYLE_LEN];
  char purpose[MAX_PURPOSE_LEN];
  EssentialShot shots[MAX_SHOTS];
};

static Project projects[MAX_PROJECTS];
static int projectCount = 0;

// ---------- Settings Checker (Scenes) data model ----------

static const int MAX_SCENES = 8;
static const int MAX_SCENE_NAME_LEN = 32;
static const int MAX_SCENE_SETTINGS = 8;
static const int MAX_SETTING_NAME_LEN = 24;
static const int MAX_SETTING_VALUE_LEN = 24;

struct SceneSetting {
  char name[MAX_SETTING_NAME_LEN];
  char value[MAX_SETTING_VALUE_LEN];
};

struct Scene {
  bool used;
  char name[MAX_SCENE_NAME_LEN];
  SceneSetting settings[MAX_SCENE_SETTINGS];
  int settingCount;
};

static Scene scenes[MAX_SCENES];
static int sceneCount = 0;

// ---------- Quick Shot Lists ----------

static const int QUICK_SHOTS_COUNT = 10;
struct QuickShot {
  char label[MAX_SHOT_LABEL_LEN];
  bool done;
};
static QuickShot quickShots[QUICK_SHOTS_COUNT];
static int quickShotSelection = 0;
static int quickShotScroll = 0;

// ---------- Gear Checklist ----------

static const int GEAR_COUNT = 10;
struct GearItem {
  char label[MAX_SHOT_LABEL_LEN];
  bool done;
};
static GearItem gearItems[GEAR_COUNT];
static int gearSelection = 0;
static int gearScroll = 0;

// ---------- Project Suggestions data ----------

static const char* suggestLocations[] = {
  "your local park",
  "the city centre",
  "a back alley",
  "a quiet side street",
  "an abandoned building",
  "the seaside",
  "a railway station",
  "a rooftop car park",
  "a forest trail",
  "a small cafe",
  "a busy market",
  "a motorway services",
  "the riverside",
  "a housing estate",
  "a multi-storey car park"
};
static const int SUGGEST_LOC_COUNT = sizeof(suggestLocations) / sizeof(suggestLocations[0]);

static const char* suggestSubjects[] = {
  "shadows and light",
  "reflections",
  "passing strangers",
  "architecture details",
  "motion blur",
  "street signs",
  "bicycles and motorbikes",
  "hands and gestures",
  "windows and doorways",
  "lonely objects",
  "puddles",
  "trees and branches",
  "shop fronts",
  "traffic trails",
  "faces in the crowd"
};
static const int SUGGEST_SUBJ_COUNT = sizeof(suggestSubjects) / sizeof(suggestSubjects[0]);

static const char* suggestStyles[] = {
  "classic black-and-white",
  "grainy 35mm film",
  "high-contrast noir",
  "soft pastel colours",
  "cyberpunk neon",
  "washed-out 1970s",
  "low-key moody lighting",
  "harsh midday sun",
  "candid street photography",
  "slow-shutter motion blur",
  "ultra-wide perspective",
  "vintage postcard",
  "minimalist composition",
  "documentary photography",
  "dreamy shallow depth of field"
};
static const int SUGGEST_STYLE_COUNT = sizeof(suggestStyles) / sizeof(suggestStyles[0]);

static int currentSuggestLocation = 0;
static int currentSuggestSubject = 0;
static int currentSuggestStyle = 0;
static bool suggestNoSpace = false;

// ---------- Photography Exposure Helper data ----------

enum ExposureField {
  EXP_FIELD_BRIGHTNESS = 0,
  EXP_FIELD_ISO = 1,
  EXP_FIELD_APERTURE = 2,
  EXP_FIELD_SHUTTER = 3,
  EXP_FIELD_BACK = 4,
  EXP_FIELD_COUNT = 5
};

static int exposureSelectedField = EXP_FIELD_BRIGHTNESS;
static int exposureLockedField = -1;  // 1=ISO,2=Aperture,3=Shutter

// Brightness presets: EV100 values (approx)
static const float exposureEV100[4] = {
  15.0f,  // Sunny
  13.0f,  // Cloudy
  9.0f,   // Inside
  5.0f    // Dark
};
static const char* exposureBrightnessNames[4] = {
  "Sunny", "Cloudy", "Inside", "Dark"
};
static int exposureBrightnessIndex = 0;        // 0..3
static float exposureISO = 100.0f;             // ISO
static float exposureAperture = 8.0f;          // f-number
static float exposureShutter = 1.0f / 500.0f;  // seconds

// Inline numeric edit state
static bool exposureEditing = false;
static char exposureEditBuffer[16];
static int exposureEditLength = 0;

// ---------- Darkroom Timer data ----------

struct DarkroomTimer {
  uint32_t totalSeconds;
  uint32_t remainingSeconds;
  uint32_t agitationSeconds;
  bool running;
  bool finished;
  uint32_t lastTickMillis;
  uint32_t nextAgitationMillis;
};

static DarkroomTimer darkDev;
static DarkroomTimer darkFix;

static int darkroomSelection = 0;
static bool darkroomEditing = false;
static int darkroomEditingField = 0;
static char darkroomEditDigits[5];
static int darkroomEditCount = 0;

// ---------- Clapper data ----------

enum ClapperPhase {
  CLAP_PHASE_IDLE = 0,
  CLAP_PHASE_BEEP,
  CLAP_PHASE_TIME,
  CLAP_PHASE_DONE
};

static int clapperNumClaps = 1;
static bool clapperRunning = false;
static int clapperCurrentClap = 0;
static ClapperPhase clapperPhase = CLAP_PHASE_IDLE;
static uint32_t clapperPhaseStartMillis = 0;
static char clapperLastTimeStr[16] = "00:00:00";

// ---------- Text Notes data ----------

static const int MAX_NOTES = 50;
static const int NOTE_TEXT_MAX = 96;
static const int NOTE_TIME_MAX = 20;  // "YYYY-MM-DD HH:MM:SS" + '\0'

struct TextNote {
  bool used;
  char text[NOTE_TEXT_MAX];
  char time[NOTE_TIME_MAX];
};

static TextNote textNotes[MAX_NOTES];
static int noteCount = 0;
static int selectedNoteIndex = 0;
static int noteScroll = 0;
static int currentNoteViewIndex = -1;
static int noteViewSelection = 0;
static int editingNoteIndex = -1;

// ---------- Audio Notes data ----------

static const char* AUDIO_NOTES_DIR = "/AUDIO NOTES";
static const int MAX_AUDIO_NOTES = 64;
static const int AUDIO_NAME_LEN = 64;

struct AudioNoteEntry {
  char path[AUDIO_NAME_LEN];  // full path
};

static AudioNoteEntry audioNotes[MAX_AUDIO_NOTES];
static int audioNoteCount = 0;
static int audioSelectedIndex = 0;
static int audioListScrollOffset = 0;
static int audioNoteFallbackCounter = 0;

// ---------- Roll / Take Tracker data ----------

struct RollTracker {
  bool used;
  char filmType[32];   // e.g. "Portra 400", "HP5", "Super 8"
  char iso[8];         // free text, e.g. "400", "1600"
  char totalShots[8];  // free text, e.g. "36", "24", "72", "endless"
  int shotsTaken;      // numeric counter that we bump with Space
};

static RollTracker rollTracker;
static int rollTrackerSelection = 0;

// ---------- RTC time persistence on SD ----------

static void saveCurrentTimeToSd() {
  if (!sdAvailable) return;

  time_t now = time(NULL);
  if (now <= 0) return;

  // Overwrite existing file rather than append
  SD.remove(TIME_DATA_FILENAME);
  File f = SD.open(TIME_DATA_FILENAME, FILE_WRITE);
  if (!f) return;

  char buf[32];
  snprintf(buf, sizeof(buf), "%ld", (long)now);
  f.print(buf);
  f.close();
}

static void loadSavedTimeFromSd() {
  if (!sdAvailable) return;

  File f = SD.open(TIME_DATA_FILENAME, FILE_READ);
  if (!f) return;

  char buf[32];
  int len = 0;
  while (f.available() && len < (int)sizeof(buf) - 1) {
    int ch = f.read();
    if (ch < 0 || ch == '\n' || ch == '\r') break;
    buf[len++] = (char)ch;
  }
  f.close();

  buf[len] = '\0';
  if (len == 0) return;

  long epoch = atol(buf);
  if (epoch <= 0) return;

  struct timeval tv;
  tv.tv_sec = epoch;
  tv.tv_usec = 0;
  settimeofday(&tv, nullptr);
}

// ---------- Date / Time settings ----------

enum DateTimeField {
  DT_FIELD_YEAR = 0,
  DT_FIELD_MONTH,
  DT_FIELD_DAY,
  DT_FIELD_HOUR,
  DT_FIELD_MINUTE,
  DT_FIELD_COUNT
};

static int dtYear = 2025;
static int dtMonth = 1;
static int dtDay = 1;
static int dtHour = 0;
static int dtMinute = 0;
static int dtSelectedField = 0;

static bool isLeapYearDT(int year) {
  if ((year % 4) != 0) return false;
  if ((year % 100) != 0) return true;
  return (year % 400) == 0;
}

static int daysInMonthDT(int year, int month) {
  switch (month) {
    case 1:
    case 3:
    case 5:
    case 7:
    case 8:
    case 10:
    case 12:
      return 31;
    case 4:
    case 6:
    case 9:
    case 11:
      return 30;
    case 2:
      return isLeapYearDT(year) ? 29 : 28;
    default:
      return 30;
  }
}

static void normaliseDateTimeFields() {
  // Clamp year to a sensible range
  if (dtYear < 2000) dtYear = 2000;
  if (dtYear > 2099) dtYear = 2099;

  if (dtMonth < 1) dtMonth = 1;
  if (dtMonth > 12) dtMonth = 12;

  int dim = daysInMonthDT(dtYear, dtMonth);
  if (dtDay < 1) dtDay = 1;
  if (dtDay > dim) dtDay = dim;

  if (dtHour < 0) dtHour = 0;
  if (dtHour > 23) dtHour = 23;

  if (dtMinute < 0) dtMinute = 0;
  if (dtMinute > 59) dtMinute = 59;
}

static void loadCurrentDateTimeIntoFields() {
  time_t now = time(NULL);
  struct tm tinfo;

  if (now > 0 && localtime_r(&now, &tinfo)) {
    dtYear = tinfo.tm_year + 1900;
    dtMonth = tinfo.tm_mon + 1;
    dtDay = tinfo.tm_mday;
    dtHour = tinfo.tm_hour;
    dtMinute = tinfo.tm_min;
  } else {
    // Fallback if RTC not set
    dtYear = 2025;
    dtMonth = 1;
    dtDay = 1;
    dtHour = 0;
    dtMinute = 0;
  }

  dtSelectedField = 0;
  normaliseDateTimeFields();
}

static void applyDateTimeFromFields() {
  normaliseDateTimeFields();

  struct tm tinfo;
  memset(&tinfo, 0, sizeof(tinfo));

  tinfo.tm_year = dtYear - 1900;
  tinfo.tm_mon = dtMonth - 1;
  tinfo.tm_mday = dtDay;
  tinfo.tm_hour = dtHour;
  tinfo.tm_min = dtMinute;
  tinfo.tm_sec = 0;

  time_t newTime = mktime(&tinfo);
  if (newTime == (time_t)-1) {
    return;
  }

  struct timeval tv;
  tv.tv_sec = newTime;
  tv.tv_usec = 0;
  settimeofday(&tv, nullptr);

  // Also persist this time to SD so we can restore it on boot
  saveCurrentTimeToSd();
}


// ---------- Backup Log data ----------

static const int MAX_BACKUP_ENTRIES = 16;
static const int MAX_BACKUP_DATE_LEN = 11;  // "YYYY/MM/DD" + '\0'
static const int MAX_BACKUP_LOCATION_LEN = 32;
static const int MAX_BACKUP_NOTES_LEN = 96;

struct BackupEntry {
  bool used;
  char date[MAX_BACKUP_DATE_LEN];          // "YYYY/MM/DD"
  char location[MAX_BACKUP_LOCATION_LEN];  // e.g. "Home NAS", "Laptop", etc.
  char notes[MAX_BACKUP_NOTES_LEN];        // any notes
};

static BackupEntry backupEntries[MAX_BACKUP_ENTRIES];
static int backupCount = 0;
static int backupSelectedIndex = 0;
static int backupEditSelection = 0;
static int editingBackupIndex = -1;

static const char* APP_VERSION = "2025.11";
static const char* APP_AUTHOR = "by JoeJee90";

// ---------- App state ----------

enum AppState {
  STATE_SPLASH,
  STATE_MAIN_MENU,
  STATE_SUB_MENU,
  STATE_FEATURE_PLACEHOLDER,
  // Projects:
  STATE_PROJECT_LIST,
  STATE_PROJECT_EDIT,
  STATE_TEXT_INPUT,
  STATE_SHOTS_LIST,
  STATE_QUICK_SHOTS_LIST,
  STATE_GEAR_CHECKLIST,
  STATE_PROJECT_SUGGEST,
  // Shooting tools:
  STATE_REMOTE_SHUTTER,
  STATE_INTERVAL_TIMER,
  STATE_EXPOSURE_HELPER,
  // Timing & Sync:
  STATE_DARKROOM_TIMER,
  STATE_CLAPPER,
  // Notes & Logs:
  STATE_TEXT_NOTES_LIST,
  STATE_TEXT_NOTE_VIEW,
  STATE_AUDIO_NOTES,
  STATE_ROLL_TRACKER,
  STATE_BACKUP_LOG_LIST,
  STATE_BACKUP_LOG_EDIT,
  // Settings:
  STATE_SET_DATETIME,
  STATE_RESET_SD_CONFIRM,
  STATE_FONT_SIZE,
  STATE_ABOUT,
  // Power:
  STATE_SOFT_SLEEP,
  // Settings Checker (Scenes):
  STATE_SCENES_LIST,
  STATE_SCENE_EDIT,
  STATE_SCENE_SETTINGS_LIST,
  STATE_SCENE_SETTING_EDIT
};

static AppState appState = STATE_SPLASH;
// Where to return after soft sleep
static AppState softSleepReturnState = STATE_MAIN_MENU;
// Display brightness and soft sleep state
static uint8_t normalBrightness = 255;
static bool softSleepJustEntered = false;


// Menu selection indices

static int selectedMenuIndex = 0;
static int currentMainMenuIndex = 0;
static int selectedSubIndex = 0;
static int resetSdSelection = 1;   // 0 = Yes, 1 = No (default to No)
static int uiFontSize = 0;         // 0 = Small, 1 = Large
static int fontSizeSelection = 0;  // cursor position in Font Size menu
static int aboutPage = 0;          // 0..2 pages in About
static const int ABOUT_PAGE_COUNT = 3;

static int getFontScale() {
  return uiFontSize == 0 ? 1 : 2;
}

// Project Planner indices

static int selectedProjectIndex = 0;
static int editingProjectIndex = -1;
static int projectEditSelection = 0;
static int selectedShotIndex = 0;

// Scenes indices

static int selectedSceneIndex = 0;
static int editingSceneIndex = -1;
static int sceneEditSelection = 0;
static int selectedSceneSettingIndex = 0;
static int sceneSettingEditSelection = 0;

// Text input state

static char* currentEditBuffer = nullptr;
static int currentEditMaxLen = 0;
static int currentEditLength = 0;
static const char* currentEditTitle = nullptr;
static AppState textReturnState = STATE_PROJECT_EDIT;

// ---------- Menus ----------

static const char* mainMenuItems[] = {
  "Projects",
  "Shooting Tools",
  "Timing & Sync",
  "Notes & Logs",
  "Settings",
  "Sleep"
};
static const int MAIN_MENU_COUNT = sizeof(mainMenuItems) / sizeof(mainMenuItems[0]);
static const int MAIN_MENU_SLEEP_INDEX = MAIN_MENU_COUNT - 1;

// Projects sub-menu
static const char* projectsSubMenu[] = {
  "Project Planner",
  "Project Suggestions",
  "Quick Shot Lists",
  "Gear Checklist"
};
static const int PROJECTS_SUB_COUNT = sizeof(projectsSubMenu) / sizeof(projectsSubMenu[0]);

// Shooting Tools sub-menu
static const char* shootingSubMenu[] = {
  "Remote Shutter",
  "Interval Timer",
  "Settings Checker",
  "Photography Exposure Helper"
};
static const int SHOOTING_SUB_COUNT = sizeof(shootingSubMenu) / sizeof(shootingSubMenu[0]);

// Timing & Sync sub-menu (Multi-step Timer removed)
static const char* timingSubMenu[] = {
  "Darkroom Timer",
  "Clapper"
};
static const int TIMING_SUB_COUNT = sizeof(timingSubMenu) / sizeof(timingSubMenu[0]);

// Notes & Logs sub-menu
static const char* notesSubMenu[] = {
  "Text Notes",
  "Audio Notes",
  "Roll / Take Tracker",
  "Backup Log"
};
static const int NOTES_SUB_COUNT = sizeof(notesSubMenu) / sizeof(notesSubMenu[0]);

// Settings sub-menu (placeholders)
static const char* settingsSubMenu[] = {
  "Set Date & Time",
  "Reset SD Card",
  "Deep Sleep (full power off)",
  "About"
};
static const int SETTINGS_SUB_COUNT = sizeof(settingsSubMenu) / sizeof(settingsSubMenu[0]);

static void getSubMenuFor(int mainIndex, const char*** items, int* count) {
  switch (mainIndex) {
    case 0:
      *items = projectsSubMenu;
      *count = PROJECTS_SUB_COUNT;
      break;
    case 1:
      *items = shootingSubMenu;
      *count = SHOOTING_SUB_COUNT;
      break;
    case 2:
      *items = timingSubMenu;
      *count = TIMING_SUB_COUNT;
      break;
    case 3:
      *items = notesSubMenu;
      *count = NOTES_SUB_COUNT;
      break;
    case 4:
    default:
      *items = settingsSubMenu;
      *count = SETTINGS_SUB_COUNT;
      break;
  }
}

// ---------- Global deep sleep shortcut ----------

// Forward declaration so we can call this from enterSoftSleep
static void drawSoftSleepScreen();

// Try to enter soft sleep when OPT/ALT + ` are held together.
// Deep sleep (full power off) is now available from the Settings menu.
static void enterSoftSleep() {
  if (appState == STATE_SOFT_SLEEP) return;

  // Remember where to go back to
  softSleepReturnState = appState;
  appState = STATE_SOFT_SLEEP;
  softSleepJustEntered = true;

  drawSoftSleepScreen();
  M5Cardputer.Display.setBrightness(0);
}


// Full deep sleep: save current time, show message, and power down.
// Wakes only via RESET / power button.
static void enterDeepSleep() {
  // Persist the current time so we can restore it on next boot
  saveCurrentTimeToSd();

  auto gfx = &M5Cardputer.Display;
  gfx->fillScreen(BLACK);
  gfx->setTextColor(WHITE, BLACK);
  gfx->setTextFont(2);
  gfx->setCursor(10, 40);
  gfx->print("Going to sleep...");
  gfx->setTextFont(1);
  gfx->setCursor(10, 60);
  gfx->print("Press RESET / power");

  gfx->setCursor(10, 72);
  gfx->print("to wake Cardputer");
  gfx->display();  // in case it's buffered

  delay(600);

  // Deep sleep indefinitely; typically woken with RESET / power.
  M5.Power.deepSleep(0, false);
}

// Global soft sleep shortcut: OPT/ALT + ` from any screen
static void checkGlobalSleepShortcut() {
  // Figure out which constant represents the OPT/ALT key.
  bool optHeld = false;
#if defined(KEY_OPT)
  optHeld = M5Cardputer.Keyboard.isKeyPressed(KEY_OPT);
#elif defined(KEY_LEFT_ALT)
  optHeld = M5Cardputer.Keyboard.isKeyPressed(KEY_LEFT_ALT);
#elif defined(KEY_LEFT_SHIFT)
  // Fallback for environments where OPT is mapped as LEFT_SHIFT.
  optHeld = M5Cardputer.Keyboard.isKeyPressed(KEY_LEFT_SHIFT);
#endif

  // Physical key for ` is checked as '`' even if it would normally type '~'.
  bool backtickHeld = M5Cardputer.Keyboard.isKeyPressed('`');

  if (optHeld && backtickHeld) {
    enterSoftSleep();
  }
}


// ---------- Navigation helpers ----------

static bool isUpChar(char c) {
  return (c == 'e' || c == 'E' || c == ';');
}
static bool isDownChar(char c) {
  return (c == 's' || c == 'S' || c == '.');
}
static bool isForwardChar(char c) {
  return (c == 'd' || c == 'D' || c == '/');
}
static bool isBackChar(char c) {
  return (c == 'a' || c == 'A' || c == ',');
}

// ---------- SD + data initialisation ----------

static void initProjects() {
  memset(projects, 0, sizeof(projects));
  projectCount = 0;
}
static void initScenes() {
  memset(scenes, 0, sizeof(scenes));
  sceneCount = 0;
}
static void initQuickShots() {
  memset(quickShots, 0, sizeof(quickShots));
}
static void initGear() {
  memset(gearItems, 0, sizeof(gearItems));
}
static void initTextNotes() {
  memset(textNotes, 0, sizeof(textNotes));
  noteCount = 0;
}

static void initSD() {
  sdAvailable = false;
  sdSPI.begin(SD_CLK, SD_MISO, SD_MOSI, SD_CS);
  if (!SD.begin(SD_CS, sdSPI, 25000000)) return;
  sdAvailable = true;
}

// Projects
static void loadProjects() {
  initProjects();
  if (!sdAvailable) return;

  File f = SD.open(PROJECTS_FILENAME, FILE_READ);
  if (!f) return;

  size_t expected = sizeof(projects);
  size_t readBytes = f.read((uint8_t*)projects, expected);
  f.close();

  if (readBytes != expected) {
    initProjects();
    return;
  }

  projectCount = 0;
  for (int i = 0; i < MAX_PROJECTS; ++i) {
    if (projects[i].used) projectCount++;
  }
}

static void saveProjects() {
  if (!sdAvailable) return;
  File f = SD.open(PROJECTS_FILENAME, FILE_WRITE);
  if (!f) return;
  f.write((const uint8_t*)projects, sizeof(projects));
  f.close();
}

static void deleteProjectAt(int idx) {
  if (idx < 0 || idx >= projectCount) return;
  for (int i = idx; i < projectCount - 1; ++i) {
    projects[i] = projects[i + 1];
  }
  memset(&projects[projectCount - 1], 0, sizeof(Project));
  projectCount--;
  saveProjects();
}

// Quick Shots defaults + load/save
static void resetQuickShotsToDefaults() {
  const char* defs[QUICK_SHOTS_COUNT] = {
    "Establishing shot",
    "Wide shot",
    "Medium shot",
    "Close-up",
    "Extreme close-up",
    "Over-shoulder shot",
    "Cutaway",
    "POV shot",
    "Tracking shot",
    "Insert shot"
  };
  for (int i = 0; i < QUICK_SHOTS_COUNT; ++i) {
    memset(quickShots[i].label, 0, MAX_SHOT_LABEL_LEN);
    strncpy(quickShots[i].label, defs[i], MAX_SHOT_LABEL_LEN - 1);
    quickShots[i].label[MAX_SHOT_LABEL_LEN - 1] = '\0';
    quickShots[i].done = false;
  }
}

static void loadQuickShots() {
  initQuickShots();
  resetQuickShotsToDefaults();  // sensible defaults

  if (!sdAvailable) return;

  File f = SD.open(QUICKSHOTS_FILENAME, FILE_READ);
  if (!f) return;

  size_t expected = sizeof(quickShots);
  size_t readBytes = f.read((uint8_t*)quickShots, expected);
  f.close();

  if (readBytes != expected) {
    resetQuickShotsToDefaults();
  }
}

static void saveQuickShots() {
  if (!sdAvailable) return;
  File f = SD.open(QUICKSHOTS_FILENAME, FILE_WRITE);
  if (!f) return;
  f.write((const uint8_t*)quickShots, sizeof(quickShots));
  f.close();
}

// Gear defaults + load/save
static void resetGearToDefaults() {
  const char* defs[GEAR_COUNT] = {
    "Camera body",
    "Lens 1",
    "Lens 2",
    "Spare batteries",
    "Memory cards",
    "Tripod / monopod",
    "Strap",
    "Filters",
    "Microphone",
    "Headphones"
  };
  for (int i = 0; i < GEAR_COUNT; ++i) {
    memset(gearItems[i].label, 0, MAX_SHOT_LABEL_LEN);
    strncpy(gearItems[i].label, defs[i], MAX_SHOT_LABEL_LEN - 1);
    gearItems[i].label[MAX_SHOT_LABEL_LEN - 1] = '\0';
    gearItems[i].done = false;
  }
}

static void loadGear() {
  initGear();
  resetGearToDefaults();  // defaults

  if (!sdAvailable) return;

  File f = SD.open(GEARCHECK_FILENAME, FILE_READ);
  if (!f) return;

  size_t expected = sizeof(gearItems);
  size_t readBytes = f.read((uint8_t*)gearItems, expected);
  f.close();

  if (readBytes != expected) {
    resetGearToDefaults();
  }
}

static void saveGear() {
  if (!sdAvailable) return;
  File f = SD.open(GEARCHECK_FILENAME, FILE_WRITE);
  if (!f) return;
  f.write((const uint8_t*)gearItems, sizeof(gearItems));
  f.close();
}

// Scenes load/save
static void loadScenes() {
  initScenes();
  if (!sdAvailable) return;

  File f = SD.open(SCENES_FILENAME, FILE_READ);
  if (!f) return;

  size_t expected = sizeof(scenes);
  size_t readBytes = f.read((uint8_t*)scenes, expected);
  f.close();

  if (readBytes != expected) {
    initScenes();
    return;
  }

  sceneCount = 0;
  for (int i = 0; i < MAX_SCENES; ++i) {
    if (scenes[i].used) sceneCount++;
  }
}

static void saveScenes() {
  if (!sdAvailable) return;
  File f = SD.open(SCENES_FILENAME, FILE_WRITE);
  if (!f) return;
  f.write((const uint8_t*)scenes, sizeof(scenes));
  f.close();
}

static void deleteSceneAt(int idx) {
  if (idx < 0 || idx >= sceneCount) return;
  for (int i = idx; i < sceneCount - 1; ++i) {
    scenes[i] = scenes[i + 1];
  }
  memset(&scenes[sceneCount - 1], 0, sizeof(Scene));
  sceneCount--;
  saveScenes();
}

// ---------- Text Notes load/save ----------

static void formatCurrentTimestamp(char* buf, int len) {
  time_t now = time(NULL);
  struct tm tmstruct;
  localtime_r(&now, &tmstruct);
  snprintf(buf, len, "%04d-%02d-%02d %02d:%02d:%02d",
           tmstruct.tm_year + 1900,
           tmstruct.tm_mon + 1,
           tmstruct.tm_mday,
           tmstruct.tm_hour,
           tmstruct.tm_min,
           tmstruct.tm_sec);
}

static void deleteNoteAt(int idx);

static void loadTextNotes() {
  initTextNotes();
  if (!sdAvailable) return;

  File f = SD.open(TEXT_NOTES_FILENAME, FILE_READ);
  if (!f) return;

  bool headerRead = false;

  while (f.available()) {
    String line = f.readStringUntil('\n');
    line.trim();
    if (line.length() == 0) continue;

    if (!headerRead) {
      if (line == "#CARDPUTER_NOTES_V1") {
        headerRead = true;
      }
      continue;
    }

    if (line == "NOTE_BEGIN") {
      String textLine;
      String timeLine;

      while (f.available()) {
        String l2 = f.readStringUntil('\n');
        l2.trim();
        if (l2 == "NOTE_END") break;
        if (l2.startsWith("Text: ")) {
          textLine = l2.substring(6);
        } else if (l2.startsWith("Time: ")) {
          timeLine = l2.substring(6);
        }
      }

      if (noteCount < MAX_NOTES && textLine.length() > 0) {
        TextNote& n = textNotes[noteCount];
        memset(&n, 0, sizeof(TextNote));
        n.used = true;
        strncpy(n.text, textLine.c_str(), NOTE_TEXT_MAX - 1);
        n.text[NOTE_TEXT_MAX - 1] = '\0';
        if (timeLine.length() > 0) {
          strncpy(n.time, timeLine.c_str(), NOTE_TIME_MAX - 1);
          n.time[NOTE_TIME_MAX - 1] = '\0';
        } else {
          n.time[0] = '\0';
        }
        noteCount++;
      }
    }
  }

  f.close();
}

static void saveTextNotes() {
  if (!sdAvailable) return;
  File f = SD.open(TEXT_NOTES_FILENAME, FILE_WRITE);
  if (!f) return;

  f.println("#CARDPUTER_NOTES_V1");
  for (int i = 0; i < noteCount; ++i) {
    if (!textNotes[i].used) continue;
    f.println("NOTE_BEGIN");
    f.print("Text: ");
    f.println(textNotes[i].text);
    f.print("Time: ");
    if (textNotes[i].time[0]) f.println(textNotes[i].time);
    else f.println("0000-00-00 00:00:00");
    f.println("NOTE_END");
  }

  f.close();
}

// ---------- Backup Log load/save ----------

static void initBackupLog() {
  memset(backupEntries, 0, sizeof(backupEntries));
  backupCount = 0;
}

static void loadBackupLog() {
  initBackupLog();
  if (!sdAvailable) return;

  File f = SD.open(BACKUPLOG_FILENAME, FILE_READ);
  if (!f) return;

  size_t expected = sizeof(backupEntries);
  size_t readBytes = f.read((uint8_t*)backupEntries, expected);
  f.close();

  if (readBytes != expected) {
    initBackupLog();
    return;
  }

  backupCount = 0;
  for (int i = 0; i < MAX_BACKUP_ENTRIES; ++i) {
    if (backupEntries[i].used) backupCount++;
  }
}

static void saveBackupLog() {
  if (!sdAvailable) return;

  File f = SD.open(BACKUPLOG_FILENAME, FILE_WRITE);
  if (!f) return;

  f.write((const uint8_t*)backupEntries, sizeof(backupEntries));
  f.close();
}

static void deleteBackupEntryAt(int idx) {
  if (idx < 0 || idx >= backupCount) return;
  for (int i = idx; i < backupCount - 1; ++i) {
    backupEntries[i] = backupEntries[i + 1];
  }
  memset(&backupEntries[backupCount - 1], 0, sizeof(BackupEntry));
  backupCount--;
  if (backupCount < 0) backupCount = 0;
  saveBackupLog();
}

// helper similar to getProjectListItemCount
static int getBackupListItemCount() {
  if (backupCount < MAX_BACKUP_ENTRIES) return backupCount + 1;  // +1 for [New Backup]
  return backupCount;
}

// ---------- Roll / Take Tracker load/save ----------

static void initRollTracker() {
  memset(&rollTracker, 0, sizeof(rollTracker));
  rollTracker.used = true;
  rollTracker.filmType[0] = '\0';
  strncpy(rollTracker.iso, "400", sizeof(rollTracker.iso) - 1);
  rollTracker.iso[sizeof(rollTracker.iso) - 1] = '\0';
  strncpy(rollTracker.totalShots, "36", sizeof(rollTracker.totalShots) - 1);
  rollTracker.totalShots[sizeof(rollTracker.totalShots) - 1] = '\0';
  rollTracker.shotsTaken = 0;
}

static void loadRollTracker() {
  initRollTracker();

  if (!sdAvailable) return;

  File f = SD.open(ROLLTRACK_FILENAME, FILE_READ);
  if (!f) return;

  size_t expected = sizeof(rollTracker);
  size_t readBytes = f.read((uint8_t*)&rollTracker, expected);
  f.close();

  if (readBytes != expected || !rollTracker.used) {
    initRollTracker();
  }
}

static void saveRollTracker() {
  if (!sdAvailable) return;

  File f = SD.open(ROLLTRACK_FILENAME, FILE_WRITE);
  if (!f) return;

  f.write((const uint8_t*)&rollTracker, sizeof(rollTracker));
  f.close();
}

static void deleteNoteAt(int idx) {
  if (idx < 0 || idx >= noteCount) return;
  for (int i = idx; i < noteCount - 1; ++i) {
    textNotes[i] = textNotes[i + 1];
  }
  memset(&textNotes[noteCount - 1], 0, sizeof(TextNote));
  --noteCount;
  saveTextNotes();
}

// ---------- SD card factory reset ----------

static void deletePathRecursive(const String& path) {
  File dir = SD.open(path.c_str());
  if (!dir) return;

  while (true) {
    File f = dir.openNextFile();
    if (!f) break;

    String childPath = path;
    if (!childPath.endsWith("/")) childPath += "/";
    childPath += f.name();

    bool isDir = f.isDirectory();
    f.close();

    if (isDir) {
      deletePathRecursive(childPath);
      SD.rmdir(childPath.c_str());
    } else {
      SD.remove(childPath.c_str());
    }
  }

  dir.close();
}

static void performFullSdReset() {
  if (!sdAvailable) return;

  // Delete everything that is not required for operation.
  File root = SD.open("/");
  if (root) {
    while (true) {
      File f = root.openNextFile();
      if (!f) break;

      String name = f.name();
      String fullPath = "/" + name;

      bool isDir = f.isDirectory();
      f.close();

      // Keep our data files; they'll be reset below.
      if (fullPath == PROJECTS_FILENAME || fullPath == QUICKSHOTS_FILENAME || fullPath == GEARCHECK_FILENAME || fullPath == SCENES_FILENAME || fullPath == TEXT_NOTES_FILENAME || fullPath == ROLLTRACK_FILENAME || fullPath == BACKUPLOG_FILENAME) {
        continue;
      }

      // Keep the audio notes directory for now; we'll empty it explicitly.
      if (fullPath == AUDIO_NOTES_DIR) {
        File dir = SD.open(AUDIO_NOTES_DIR);
        if (dir) {
          while (true) {
            File af = dir.openNextFile();
            if (!af) break;
            String audioPath = String(AUDIO_NOTES_DIR) + "/" + af.name();
            af.close();
            SD.remove(audioPath.c_str());
          }
          dir.close();
        }
        continue;
      }

      if (isDir) {
        deletePathRecursive(fullPath);
        SD.rmdir(fullPath.c_str());
      } else {
        SD.remove(fullPath.c_str());
      }
    }
    root.close();
  }

  // Also remove any saved time stamp.
  SD.remove(TIME_DATA_FILENAME);

  // Reset all core data files to their original (empty/default) state.
  initProjects();
  saveProjects();

  resetQuickShotsToDefaults();
  saveQuickShots();

  resetGearToDefaults();
  saveGear();

  initScenes();
  saveScenes();

  initTextNotes();
  saveTextNotes();

  initBackupLog();
  saveBackupLog();

  initRollTracker();
  saveRollTracker();

  // Ensure the audio notes directory exists (now empty).
  if (!SD.exists(AUDIO_NOTES_DIR)) {
    SD.mkdir(AUDIO_NOTES_DIR);
  }
}

// ---------- Audio Notes helpers ----------

static void ensureAudioNotesDir() {
  if (!sdAvailable) return;
  if (!SD.exists(AUDIO_NOTES_DIR)) {
    SD.mkdir(AUDIO_NOTES_DIR);
  }
}

static void refreshAudioNoteList() {
  audioNoteCount = 0;
  audioSelectedIndex = 0;
  audioListScrollOffset = 0;

  if (!sdAvailable) return;

  ensureAudioNotesDir();

  File dir = SD.open(AUDIO_NOTES_DIR);
  if (!dir) {
    return;
  }

  while (true) {
    File f = dir.openNextFile();
    if (!f) break;
    if (!f.isDirectory()) {
      if (audioNoteCount < MAX_AUDIO_NOTES) {
        String fullPath = String(AUDIO_NOTES_DIR) + "/" + String(f.name());
        strncpy(audioNotes[audioNoteCount].path, fullPath.c_str(), AUDIO_NAME_LEN - 1);
        audioNotes[audioNoteCount].path[AUDIO_NAME_LEN - 1] = '\0';
        audioNoteCount++;
      }
    }
    f.close();
  }
  dir.close();
}

static String buildAudioNoteFilename() {
  time_t now = time(nullptr);
  if (now > 100000) {  // assume RTC is set
    struct tm tinfo;
    localtime_r(&now, &tinfo);
    char buf[32];
    snprintf(buf, sizeof(buf), "%04d%02d%02d_%02d%02d.wav",
             tinfo.tm_year + 1900,
             tinfo.tm_mon + 1,
             tinfo.tm_mday,
             tinfo.tm_hour,
             tinfo.tm_min);
    return String(buf);
  } else {
    char buf[32];
    snprintf(buf, sizeof(buf), "NOTE%04d.wav", ++audioNoteFallbackCounter);
    return String(buf);
  }
}

static void writeWavHeader(File& file, uint32_t sampleRate, uint32_t numSamples) {
  const uint16_t numChannels = 1;
  const uint16_t bitsPerSample = 16;
  uint32_t byteRate = sampleRate * numChannels * (bitsPerSample / 8);
  uint16_t blockAlign = numChannels * (bitsPerSample / 8);
  uint32_t subchunk2Size = numSamples * numChannels * (bitsPerSample / 8);
  uint32_t chunkSize = 36 + subchunk2Size;

  file.seek(0);
  file.write((const uint8_t*)"RIFF", 4);
  file.write((const uint8_t*)&chunkSize, 4);
  file.write((const uint8_t*)"WAVE", 4);

  file.write((const uint8_t*)"fmt ", 4);
  uint32_t subchunk1Size = 16;
  uint16_t audioFormat = 1;  // PCM
  file.write((const uint8_t*)&subchunk1Size, 4);
  file.write((const uint8_t*)&audioFormat, 2);
  file.write((const uint8_t*)&numChannels, 2);
  file.write((const uint8_t*)&sampleRate, 4);
  file.write((const uint8_t*)&byteRate, 4);
  file.write((const uint8_t*)&blockAlign, 2);
  file.write((const uint8_t*)&bitsPerSample, 2);

  file.write((const uint8_t*)"data", 4);
  file.write((const uint8_t*)&subchunk2Size, 4);
}

static void drawAudioRecordingScreen(float progress) {
  auto gfx = &M5Cardputer.Display;
  gfx->fillScreen(BLACK);
  gfx->setTextColor(WHITE, BLACK);

  gfx->setCursor(4, 4);
  gfx->setTextFont(2);
  gfx->print("Recording...");

  gfx->setTextFont(1);
  gfx->setCursor(4, 24);
  gfx->print("5 second audio note");

  int16_t barX = 4;
  int16_t barY = 44;
  int16_t barW = gfx->width() - 8;
  int16_t barH = 10;

  gfx->drawRect(barX, barY, barW, barH, WHITE);
  int16_t fillW = (int16_t)(barW * progress);
  if (fillW < 0) fillW = 0;
  if (fillW > barW) fillW = barW;
  if (fillW > 2) {
    gfx->fillRect(barX + 1, barY + 1, fillW - 2, barH - 2, GREEN);
  }
}

static void recordAudioNoteFiveSeconds() {
  if (!sdAvailable) {
    auto gfx = &M5Cardputer.Display;
    gfx->fillScreen(BLACK);
    gfx->setTextColor(RED, BLACK);
    gfx->setCursor(4, 4);
    gfx->print("SD card not available.");
    delay(1500);
    return;
  }

  ensureAudioNotesDir();

  String filename = buildAudioNoteFilename();
  String fullPath = String(AUDIO_NOTES_DIR) + "/" + filename;

  File file = SD.open(fullPath.c_str(), FILE_WRITE);
  if (!file) {
    auto gfx = &M5Cardputer.Display;
    gfx->fillScreen(BLACK);
    gfx->setTextColor(RED, BLACK);
    gfx->setCursor(4, 4);
    gfx->print("Failed to create file:");
    gfx->setCursor(4, 4 + 12 * getFontScale());
    gfx->print(filename);
    delay(1500);
    return;
  }

  uint8_t blankHeader[44] = { 0 };
  file.write(blankHeader, sizeof(blankHeader));

  const uint32_t sampleRate = 17000;
  const uint32_t secondsToRec = 5;
  const uint32_t totalSamples = sampleRate * secondsToRec;
  const size_t chunkSamples = 256;

  int16_t buffer[chunkSamples];
  uint32_t samplesWritten = 0;

  M5Cardputer.Speaker.end();
  M5Cardputer.Mic.begin();

  while (samplesWritten < totalSamples) {
    M5Cardputer.update();

    if (M5Cardputer.Mic.record(buffer, chunkSamples, sampleRate)) {
      uint32_t samplesToWrite = chunkSamples;
      if (samplesWritten + samplesToWrite > totalSamples) {
        samplesToWrite = totalSamples - samplesWritten;
      }
      file.write((uint8_t*)buffer, samplesToWrite * sizeof(int16_t));
      samplesWritten += samplesToWrite;

      float progress = (float)samplesWritten / (float)totalSamples;
      drawAudioRecordingScreen(progress);
    }
  }

  M5Cardputer.Mic.end();
  M5Cardputer.Speaker.begin();

  writeWavHeader(file, sampleRate, samplesWritten);
  file.close();

  refreshAudioNoteList();
}

static void drawAudioNotes() {
  auto gfx = &M5Cardputer.Display;

  gfx->fillScreen(BLACK);
  gfx->setTextColor(WHITE, BLACK);

  gfx->setTextFont(2);
  gfx->setCursor(4, 4);
  gfx->print("Audio Notes");

  gfx->setTextFont(1);
  gfx->setCursor(4, 20);
  gfx->print("Space: Rec  Enter/D: Del");

  gfx->setCursor(4, 32);
  gfx->print("B: Del all  A/,/Bksp: Back");

  int16_t startY = 48;
  int16_t lineHeight = 12;
  int16_t maxVisible = (M5Cardputer.Display.height() - startY - 4) / lineHeight;

  if (audioNoteCount == 0) {
    gfx->setCursor(4, startY);
    gfx->print("No audio notes yet.");
    return;
  }

  if (audioSelectedIndex < 0) audioSelectedIndex = 0;
  if (audioSelectedIndex >= audioNoteCount) audioSelectedIndex = audioNoteCount - 1;

  if (audioSelectedIndex < audioListScrollOffset) {
    audioListScrollOffset = audioSelectedIndex;
  } else if (audioSelectedIndex >= audioListScrollOffset + maxVisible) {
    audioListScrollOffset = audioSelectedIndex - maxVisible + 1;
  }

  for (int i = 0; i < maxVisible; ++i) {
    int idx = audioListScrollOffset + i;
    if (idx >= audioNoteCount) break;

    int16_t y = startY + i * lineHeight;

    gfx->setCursor(4, y);
    gfx->print((idx == audioSelectedIndex) ? ">" : " ");

    const char* fullPath = audioNotes[idx].path;
    const char* baseName = strrchr(fullPath, '/');
    if (baseName) {
      baseName++;
    } else {
      baseName = fullPath;
    }
    gfx->setCursor(14, y);
    gfx->print(baseName);
  }
}

static void deleteAudioNoteAt(int index) {
  if (!sdAvailable) return;
  if (index < 0 || index >= audioNoteCount) return;
  SD.remove(audioNotes[index].path);
  refreshAudioNoteList();
  if (audioSelectedIndex >= audioNoteCount) {
    audioSelectedIndex = audioNoteCount - 1;
  }
  if (audioSelectedIndex < 0) audioSelectedIndex = 0;
}

static void deleteAllAudioNotes() {
  if (!sdAvailable) return;
  for (int i = 0; i < audioNoteCount; ++i) {
    SD.remove(audioNotes[i].path);
  }
  refreshAudioNoteList();
}

static void enterAudioNotes() {
  refreshAudioNoteList();
  audioSelectedIndex = 0;
  audioListScrollOffset = 0;
  appState = STATE_AUDIO_NOTES;
  drawAudioNotes();
}

// ---------- Project Suggestions helpers ----------

static void generateNewSuggestion() {
  currentSuggestLocation = random(SUGGEST_LOC_COUNT);
  currentSuggestSubject = random(SUGGEST_SUBJ_COUNT);
  currentSuggestStyle = random(SUGGEST_STYLE_COUNT);
}

static int saveSuggestionAsProject() {
  suggestNoSpace = false;

  int target = -1;
  for (int i = 0; i < projectCount; ++i) {
    if (projects[i].used && strncmp(projects[i].name, "generated project", MAX_NAME_LEN) == 0) {
      target = i;
      break;
    }
  }

  if (target == -1) {
    if (projectCount < MAX_PROJECTS) {
      target = projectCount;
      projectCount++;
    } else {
      suggestNoSpace = true;
      return -1;
    }
  }

  Project& p = projects[target];
  memset(&p, 0, sizeof(Project));
  p.used = true;

  strncpy(p.name, "generated project", MAX_NAME_LEN - 1);
  p.name[MAX_NAME_LEN - 1] = '\0';

  strncpy(p.location, suggestLocations[currentSuggestLocation], MAX_LOCATION_LEN - 1);
  p.location[MAX_LOCATION_LEN - 1] = '\0';

  strncpy(p.subject, suggestSubjects[currentSuggestSubject], MAX_SUBJECT_LEN - 1);
  p.subject[MAX_SUBJECT_LEN - 1] = '\0';

  strncpy(p.style, suggestStyles[currentSuggestStyle], MAX_STYLE_LEN - 1);
  p.style[MAX_STYLE_LEN - 1] = '\0';

  p.purpose[0] = '\0';

  for (int i = 0; i < MAX_SHOTS; ++i) {
    memset(p.shots[i].label, 0, MAX_SHOT_LABEL_LEN);
    p.shots[i].done = false;
  }

  saveProjects();
  return target;
}

// ---------- Remote Shutter & Interval helpers ----------

static void triggerRemoteShutter() {
  digitalWrite(REMOTE_SHUTTER_PIN, HIGH);
  delay(REMOTE_PULSE_MS);
  digitalWrite(REMOTE_SHUTTER_PIN, LOW);
}

static void adjustInterval(bool up) {
  float v = intervalSeconds;
  if (up) {
    if (v < 5.0f) v += 0.5f;
    else if (v < 10.0f) v += 1.0f;
    else if (v < 60.0f) v += 5.0f;
  } else {
    if (v <= 0.5f) v = 0.5f;
    else if (v <= 5.0f) v -= 0.5f;
    else if (v <= 10.0f) v -= 1.0f;
    else v -= 5.0f;
  }
  if (v < 0.5f) v = 0.5f;
  if (v > 60.0f) v = 60.0f;
  intervalSeconds = v;
}

static void updateIntervalTimer() {
  if (!intervalRunning) return;
  uint32_t now = millis();
  uint32_t intervalMs = (uint32_t)(intervalSeconds * 1000.0f);
  if (now - lastIntervalMillis >= intervalMs) {
    lastIntervalMillis = now;
    triggerRemoteShutter();
  }
}

// ---------- Photography Exposure Helper math helpers ----------

static float exposureBaseK() {
  float ev = exposureEV100[exposureBrightnessIndex];
  return powf(2.0f, ev);
}

static float roundToStep(float v, float step) {
  return roundf(v / step) * step;
}

static void clampExposureValues() {
  if (exposureISO < 50.0f) exposureISO = 50.0f;
  if (exposureISO > 25600.0f) exposureISO = 25600.0f;

  if (exposureAperture < 1.0f) exposureAperture = 1.0f;
  if (exposureAperture > 32.0f) exposureAperture = 32.0f;
  exposureAperture = roundToStep(exposureAperture, 0.2f);

  if (exposureShutter < 1.0f / 8000.0f) exposureShutter = 1.0f / 8000.0f;
  if (exposureShutter > 1.0f) exposureShutter = 1.0f;

  float denom = 1.0f / exposureShutter;
  if (denom < 1.0f) denom = 1.0f;

  if (denom < 1000.0f) {
    denom = roundf(denom / 10.0f) * 10.0f;
  } else {
    denom = roundf(denom / 100.0f) * 100.0f;
  }

  if (denom < 1.0f) denom = 1.0f;
  if (denom > 8000.0f) denom = 8000.0f;

  exposureShutter = 1.0f / denom;
}

static void computeShutterFromISOAndAperture() {
  float baseK = exposureBaseK();
  float N = exposureAperture;
  float iso = exposureISO;
  if (baseK <= 0.0f || iso <= 0.0f) return;
  float t = (N * N) * iso / (baseK * 100.0f);
  exposureShutter = t;
  clampExposureValues();
}

static void computeApertureFromISOAndShutter() {
  float baseK = exposureBaseK();
  float iso = exposureISO;
  float t = exposureShutter;
  if (baseK <= 0.0f || iso <= 0.0f || t <= 0.0f) return;
  float N2 = baseK * 100.0f * t / iso;
  if (N2 <= 0.0f) return;
  exposureAperture = sqrtf(N2);
  clampExposureValues();
}

static void computeISOFromApertureAndShutter() {
  float baseK = exposureBaseK();
  float N = exposureAperture;
  float t = exposureShutter;
  if (baseK <= 0.0f || N <= 0.0f || t <= 0.0f) return;
  float iso = baseK * 100.0f * t / (N * N);
  exposureISO = iso;
  clampExposureValues();
}

static void updateExposureAfterChange(int changedField) {
  int locked = exposureLockedField;

  switch (changedField) {
    case EXP_FIELD_ISO:
      if (locked == EXP_FIELD_SHUTTER) {
        computeApertureFromISOAndShutter();
      } else {
        computeShutterFromISOAndAperture();
      }
      break;
    case EXP_FIELD_APERTURE:
      if (locked == EXP_FIELD_SHUTTER) {
        computeISOFromApertureAndShutter();
      } else {
        computeShutterFromISOAndAperture();
      }
      break;
    case EXP_FIELD_SHUTTER:
      if (locked == EXP_FIELD_APERTURE) {
        computeISOFromApertureAndShutter();
      } else {
        computeApertureFromISOAndShutter();
      }
      break;
    case EXP_FIELD_BRIGHTNESS:
    default:
      if (locked == EXP_FIELD_SHUTTER) {
        computeApertureFromISOAndShutter();
      } else {
        computeShutterFromISOAndAperture();
      }
      break;
  }

  clampExposureValues();
}

// ---------- Darkroom Timer helpers ----------

static void darkroomBeepShort() {
  M5Cardputer.Speaker.tone(2000, 80);
}

static void darkroomBeepTriple() {
  for (int i = 0; i < 3; ++i) {
    M5Cardputer.Speaker.tone(2000, 80);
    delay(150);
  }
}

static void darkroomResetTimer(DarkroomTimer& t) {
  t.running = false;
  t.finished = false;
  t.remainingSeconds = 0;
  t.lastTickMillis = 0;
  t.nextAgitationMillis = 0;
}

static void darkroomStartTimer(DarkroomTimer& t) {
  if (t.totalSeconds == 0) return;
  uint32_t now = millis();
  t.running = true;
  t.finished = false;
  t.remainingSeconds = t.totalSeconds;
  t.lastTickMillis = now;
  if (t.agitationSeconds > 0) {
    t.nextAgitationMillis = now + t.agitationSeconds * 1000UL;
  } else {
    t.nextAgitationMillis = 0;
  }
}

static void darkroomStopTimer(DarkroomTimer& t) {
  t.running = false;
}

static void updateDarkroomTimers(bool& needRedraw) {
  uint32_t now = millis();

  auto updateOne = [&](DarkroomTimer& t) {
    if (!t.running) return;
    bool changed = false;

    if (now - t.lastTickMillis >= 1000UL && t.remainingSeconds > 0) {
      uint32_t delta = (now - t.lastTickMillis) / 1000UL;
      if (delta == 0) delta = 1;
      if (delta > t.remainingSeconds) delta = t.remainingSeconds;
      t.remainingSeconds -= delta;
      t.lastTickMillis += delta * 1000UL;
      changed = true;

      if (t.remainingSeconds == 0) {
        t.running = false;
        t.finished = true;
        darkroomBeepTriple();
      }
    }

    if (t.running && t.agitationSeconds > 0 && t.nextAgitationMillis != 0) {
      if (now >= t.nextAgitationMillis && t.remainingSeconds > 0) {
        darkroomBeepShort();
        t.nextAgitationMillis += t.agitationSeconds * 1000UL;
      }
    }

    if (changed) needRedraw = true;
  };

  updateOne(darkDev);
  updateOne(darkFix);
}

// ---------- Clapper helpers ----------

static void clapperCaptureTimeString() {
  time_t now = time(NULL);
  struct tm tmstruct;
  localtime_r(&now, &tmstruct);
  snprintf(clapperLastTimeStr, sizeof(clapperLastTimeStr),
           "%02d:%02d:%02d", tmstruct.tm_hour, tmstruct.tm_min, tmstruct.tm_sec);
}

static void updateClapper() {
  if (!clapperRunning) return;
  uint32_t now = millis();

  switch (clapperPhase) {
    case CLAP_PHASE_BEEP:
      if (now - clapperPhaseStartMillis >= 1000UL) {
        clapperPhase = CLAP_PHASE_TIME;
        clapperPhaseStartMillis = now;
        clapperCaptureTimeString();
        {
          auto gfx = &M5Cardputer.Display;
          gfx->fillScreen(BLACK);
          gfx->setTextColor(WHITE, BLACK);
          gfx->setTextFont(2);
          gfx->setTextSize(3);
          int16_t w = gfx->textWidth(clapperLastTimeStr);
          int16_t x = (gfx->width() - w) / 2;
          int16_t y = (gfx->height() - 24 * 3) / 2;
          if (y < 0) y = 0;
          gfx->setCursor(x, y);
          gfx->print(clapperLastTimeStr);
          gfx->setTextSize(1);
        }
      }
      break;

    case CLAP_PHASE_TIME:
      if (now - clapperPhaseStartMillis >= 1000UL) {
        if (clapperCurrentClap + 1 < clapperNumClaps) {
          clapperCurrentClap++;
          clapperPhase = CLAP_PHASE_BEEP;
          clapperPhaseStartMillis = now;
          M5Cardputer.Speaker.tone(2000, 1000);
          {
            auto gfx = &M5Cardputer.Display;
            gfx->fillScreen(0xF800);  // Red clap frame
          }
        } else {
          clapperPhase = CLAP_PHASE_DONE;
        }
      }
      break;

    case CLAP_PHASE_DONE:
    case CLAP_PHASE_IDLE:
    default:
      break;
  }
}

// ---------- Prototypes ----------

// Drawing
static void drawSplash();
static void drawMainMenu();
static void drawSubMenu();
static void drawFeaturePlaceholder();

// Projects
static void drawProjectList();
static void drawProjectEdit();
static void drawTextInput();
static void drawShotsList();
static void drawQuickShotsList();
static void drawGearChecklist();
static void drawProjectSuggest();

// Shooting tools
static void drawRemoteShutter();
static void drawIntervalTimer();
static void drawExposureHelper();

// Timing & Sync
static void drawDarkroomTimer();
static void drawClapperIdle();

// Notes & Logs
static void drawTextNotesList();
static void drawTextNoteView();
static void drawAudioNotes();
static void drawRollTracker();
static void drawBackupLogList();
static void drawBackupLogEdit();
static void drawSetDateTime();
static void drawFontSizeScreen();
static void drawAboutScreen();

// Audio Notes input
static void handleAudioNotesInput();

// Settings Checker (Scenes)
static void drawScenesList();
static void drawSceneEdit();
static void drawSceneSettingsList();
static void drawSceneSettingEdit();

// Power
static void drawSoftSleepScreen();

// Word-wrap helper
static int drawWrappedText(M5GFX* gfx, const char* text, int16_t x, int16_t y,
                           int16_t maxWidth, int16_t lineHeight);

// Input handlers
static void handleSplashInput();
static void handleMainMenuInput();
static void handleSubMenuInput();
static void handleFeaturePlaceholderInput();
static void handleSoftSleepInput();

static void handleProjectListInput();
static void handleProjectEditInput();
static void handleTextInput();
static void handleShotsListInput();
static void handleQuickShotsListInput();
static void handleGearChecklistInput();
static void handleProjectSuggestInput();

static void handleRemoteShutterInput();
static void handleIntervalTimerInput();
static void handleExposureHelperInput();
static void handleDarkroomTimerInput();
static void handleClapperInput();

static void handleTextNotesListInput();
static void handleTextNoteViewInput();
static void handleRollTrackerInput();
static void handleBackupLogListInput();
static void handleBackupLogEditInput();
static void handleSetDateTimeInput();
static void handleFontSizeInput();
static void handleAboutInput();

static void handleScenesListInput();
static void handleSceneEditInput();
static void handleSceneSettingsListInput();
static void handleSceneSettingEditInput();

// Audio Notes helpers
static void enterAudioNotes();

// ---------- Helpers ----------

static int getProjectListItemCount() {
  if (projectCount < MAX_PROJECTS) return projectCount + 1;
  return projectCount;
}

static void beginTextEdit(const char* title, char* buf, int maxLen, int returnState) {
  currentEditTitle = title;
  currentEditBuffer = buf;
  currentEditMaxLen = maxLen;
  currentEditLength = strlen(buf);
  textReturnState = (AppState)returnState;
  appState = STATE_TEXT_INPUT;
  drawTextInput();
}

static int drawWrappedText(M5GFX* gfx, const char* text, int16_t x, int16_t y,
                           int16_t maxWidth, int16_t lineHeight) {
  char line[256];
  int lineLen = 0;
  line[0] = '\0';

  const char* p = text;

  auto flushLine = [&](bool evenIfEmpty) {
    if (lineLen > 0 || evenIfEmpty) {
      gfx->setCursor(x, y);
      gfx->print(line);
      y += lineHeight;
      lineLen = 0;
      line[0] = '\0';
    }
  };

  while (*p) {
    if (*p == '\n') {
      flushLine(false);
      ++p;
      continue;
    }

    char word[64];
    int wLen = 0;
    while (*p && *p != ' ' && *p != '\n') {
      if (wLen < (int)sizeof(word) - 1) {
        word[wLen++] = *p;
      }
      ++p;
    }
    if (*p == ' ') {
      ++p;
    }
    word[wLen] = '\0';

    char candidate[256];
    if (lineLen == 0) {
      strncpy(candidate, word, sizeof(candidate) - 1);
      candidate[sizeof(candidate) - 1] = '\0';
    } else {
      snprintf(candidate, sizeof(candidate), "%s %s", line, word);
    }

    int16_t tw = gfx->textWidth(candidate);
    if (tw <= maxWidth || lineLen == 0) {
      if (lineLen == 0) {
        strncpy(line, word, sizeof(line) - 1);
        line[sizeof(line) - 1] = '\0';
        lineLen = strlen(line);
      } else {
        if (lineLen + 1 < (int)sizeof(line) - 1) {
          line[lineLen++] = ' ';
          line[lineLen] = '\0';
        }
        strncat(line, word, sizeof(line) - 1 - lineLen);
        line[sizeof(line) - 1] = '\0';
        lineLen = strlen(line);
      }
    } else {
      flushLine(false);
      strncpy(line, word, sizeof(line) - 1);
      line[sizeof(line) - 1] = '\0';
      lineLen = strlen(line);
    }
  }

  if (lineLen > 0) {
    flushLine(false);
  }

  return y;
}

// ---------- Drawing ----------

static void drawSplash() {
  showSplashScreen();
}

void showSplashScreen() {
  // Draw the placeholder image full-screen
  drawLandingScreenImage();

  // Optionally overlay the "Press any key" text on top
  M5Cardputer.Display.setTextColor(TFT_WHITE, TFT_BLACK);
  M5Cardputer.Display.setTextSize(1);  // or whatever you’re using
  M5Cardputer.Display.setCursor(10, 115);
  M5Cardputer.Display.println("Press any key to start");
}

static void drawMainMenu() {
  auto gfx = &M5Cardputer.Display;
  gfx->fillScreen(BLACK);
  gfx->setTextColor(WHITE, BLACK);
  gfx->setTextFont(1);
  gfx->setCursor(4, 4);
  gfx->print("Cardputer Camera Companion");
  gfx->setCursor(4, 4 + 12 * getFontScale());
  gfx->print("Arrow keys to navigate");

  const int startY = 32;
  const int lh = 12 * getFontScale();

  for (int i = 0; i < MAIN_MENU_COUNT; ++i) {
    int y = startY + i * lh;
    gfx->setCursor(4, y);
    gfx->print(i == selectedMenuIndex ? ">" : " ");
    gfx->setCursor(14, y);
    gfx->print(mainMenuItems[i]);
  }
}

static void drawSubMenu() {
  auto gfx = &M5Cardputer.Display;
  gfx->fillScreen(BLACK);
  gfx->setTextColor(WHITE, BLACK);

  const char** items;
  int count;
  getSubMenuFor(currentMainMenuIndex, &items, &count);

  gfx->setTextFont(1);
  gfx->setCursor(4, 4);
  gfx->print(mainMenuItems[currentMainMenuIndex]);
  gfx->setCursor(4, 4 + 12 * getFontScale());
  gfx->print("Arrow keys to navigate");

  const int startY = 32;
  const int lh = 12 * getFontScale();

  for (int i = 0; i < count; ++i) {
    int y = startY + i * lh;
    gfx->setCursor(4, y);
    gfx->print(i == selectedSubIndex ? ">" : " ");
    gfx->setCursor(14, y);
    gfx->print(items[i]);
  }
}

static void drawSoftSleepScreen() {
  auto gfx = &M5Cardputer.Display;
  gfx->fillScreen(BLACK);
  // Backlight is turned off in enterSoftSleep()
}


static void drawFeaturePlaceholder() {
  auto gfx = &M5Cardputer.Display;
  gfx->fillScreen(BLACK);
  gfx->setTextColor(WHITE, BLACK);

  const char** items;
  int count;
  getSubMenuFor(currentMainMenuIndex, &items, &count);

  if (selectedSubIndex < 0) selectedSubIndex = 0;
  if (selectedSubIndex >= count) selectedSubIndex = count - 1;

  gfx->setTextFont(2);
  gfx->setCursor(10, 20);
  gfx->print(mainMenuItems[currentMainMenuIndex]);
  gfx->setTextFont(1);
  gfx->setCursor(10, 40);
  gfx->print(items[selectedSubIndex]);
  gfx->setCursor(10, 60);
  gfx->print("Feature coming soon!");
  gfx->setCursor(10, 80);
  gfx->print("Enter / Right to confirm");
}

static void drawAboutScreen() {
  auto gfx = &M5Cardputer.Display;
  gfx->fillScreen(BLACK);
  gfx->setTextColor(WHITE, BLACK);

  int lh = 12 * getFontScale();

  if (aboutPage < 0) aboutPage = 0;
  if (aboutPage >= ABOUT_PAGE_COUNT) aboutPage = ABOUT_PAGE_COUNT - 1;

  if (aboutPage == 0) {
    // Page 1: app + credits
    gfx->setTextFont(2);
    gfx->setCursor(4, 4);
    gfx->print("Cardputer");
    gfx->setCursor(4, 4 + 16);
    gfx->print("Camera Companion");

    gfx->setTextFont(1);
    int y = 4 + 16 + 16;

    gfx->setCursor(4, y);
    gfx->print("Version ");
    gfx->print(APP_VERSION);
    y += lh;

    gfx->setCursor(4, y);
    gfx->print(APP_AUTHOR);
    y += lh;

    gfx->setCursor(4, y);
    gfx->print("Pocket assistant for");
    y += lh;

    gfx->setCursor(4, y);
    gfx->print("photo and video work.");
    y += lh;

    gfx->setCursor(4, y);
    gfx->print("Track shoots, notes and");
    y += lh;

    gfx->setCursor(4, y);
    gfx->print("timing in one tiny device.");
  } else if (aboutPage == 1) {
    // Page 2: controls cheat sheet
    gfx->setTextFont(1);
    gfx->setCursor(4, 4);
    gfx->print("Controls (most screens)");

    int y = 4 + 2 * lh;

    gfx->setCursor(4, y);
    gfx->print("E / S   Up / Down");
    y += lh;

    gfx->setCursor(4, y);
    gfx->print("A / D   Left / Right");
    y += lh;

    gfx->setCursor(4, y);
    gfx->print("Enter   Confirm / Start");
    y += lh;

    gfx->setCursor(4, y);
    gfx->print("Space   Confirm / Start");
    y += lh;

    gfx->setCursor(4, y);
    gfx->print("A / , / Del   Back");
    y += lh;

    gfx->setCursor(4, y);
    gfx->print("Opt + `   Soft sleep");
  } else {
    // Page 3: features + SD / reset info
    gfx->setTextFont(1);
    gfx->setCursor(4, 4);
    gfx->print("Main features");

    int y = 4 + 2 * lh;

    gfx->setCursor(4, y);
    gfx->print("Projects and shot logs");
    y += lh;

    gfx->setCursor(4, y);
    gfx->print("Shooting tools & timers");
    y += lh;

    gfx->setCursor(4, y);
    gfx->print("Notes, rolls, backups");
    y += lh;

    gfx->setCursor(4, y);
    gfx->print("Settings & SD reset");
    y += lh;

    gfx->setCursor(4, y);
    gfx->print("Reset SD Card wipes");
    y += lh;

    gfx->setCursor(4, y);
    gfx->print("all app data and audio.");
    y += lh;

    gfx->setCursor(4, y);
    gfx->print("Back up your card first.");
    y += lh;

    gfx->setCursor(4, y);
    gfx->print("No warranty. Use at own");
    y += lh;

    gfx->setCursor(4, y);
    gfx->print("risk.");
  }
}

// ----- Project Planner drawing -----

static void drawProjectList() {
  auto gfx = &M5Cardputer.Display;
  gfx->fillScreen(BLACK);
  gfx->setTextColor(WHITE, BLACK);
  gfx->setTextFont(1);
  gfx->setCursor(4, 4);
  gfx->print("Project Planner");
  gfx->setCursor(4, 4 + 12 * getFontScale());
  gfx->print("Arrow keys to navigate");

  const int startY = 32;
  const int lh = 12 * getFontScale();

  int itemCount = getProjectListItemCount();
  if (selectedProjectIndex >= itemCount) selectedProjectIndex = itemCount - 1;
  if (selectedProjectIndex < 0 && itemCount > 0) selectedProjectIndex = 0;

  for (int i = 0; i < itemCount; ++i) {
    int y = startY + i * lh;
    gfx->setCursor(4, y);
    gfx->print(i == selectedProjectIndex ? ">" : " ");
    gfx->setCursor(14, y);
    if (i < projectCount) {
      const char* name = projects[i].name;
      gfx->print(name[0] == '\0' ? "(Untitled project)" : name);
    } else {
      gfx->print("[New Project]");
    }
  }

  if (itemCount == 0) {
    gfx->setCursor(4, startY);
    gfx->print("No projects yet.");
  }
}

static void drawProjectEdit() {
  auto gfx = &M5Cardputer.Display;
  gfx->fillScreen(BLACK);
  gfx->setTextColor(WHITE, BLACK);

  if (editingProjectIndex < 0 || editingProjectIndex >= projectCount) {
    gfx->setCursor(4, 4);
    gfx->print("No project selected");
    return;
  }

  Project& p = projects[editingProjectIndex];

  gfx->setTextFont(1);
  gfx->setCursor(4, 4);
  gfx->print("Edit Project");
  gfx->setCursor(4, 4 + 12 * getFontScale());
  gfx->print("Arrow keys to navigate");

  const int startY = 32;
  const int lh = 12 * getFontScale();
  const int ITEM_COUNT = 9;

  if (projectEditSelection < 0) projectEditSelection = 0;
  if (projectEditSelection >= ITEM_COUNT) projectEditSelection = ITEM_COUNT - 1;

  int doneCount = 0;
  for (int i = 0; i < MAX_SHOTS; ++i)
    if (p.shots[i].done) doneCount++;

  for (int i = 0; i < ITEM_COUNT; ++i) {
    int y = startY + i * lh;
    gfx->setCursor(4, y);
    gfx->print(i == projectEditSelection ? ">" : " ");
    gfx->setCursor(14, y);

    switch (i) {
      case 0:
        gfx->print("Name: ");
        gfx->print(p.name[0] == '\0' ? "(none)" : p.name);
        break;
      case 1:
        gfx->print("Location: ");
        gfx->print(p.location[0] == '\0' ? "(none)" : p.location);
        break;
      case 2:
        gfx->print("Subject: ");
        gfx->print(p.subject[0] == '\0' ? "(none)" : p.subject);
        break;
      case 3:
        gfx->print("Style: ");
        gfx->print(p.style[0] == '\0' ? "(none)" : p.style);
        break;
      case 4:
        gfx->print("Purpose: ");
        gfx->print(p.purpose[0] == '\0' ? "(none)" : p.purpose);
        break;
      case 5:
        gfx->print("[Essential Shots ");
        gfx->print(doneCount);
        gfx->print("/");
        gfx->print(MAX_SHOTS);
        gfx->print("]");
        break;
      case 6:
        gfx->print("[Save]");
        break;
      case 7:
        gfx->print("[Delete Project]");
        break;
      case 8:
        gfx->print("[Back]");
        break;
    }
  }
}

static void drawShotsList() {
  auto gfx = &M5Cardputer.Display;
  gfx->fillScreen(BLACK);
  gfx->setTextColor(WHITE, BLACK);

  if (editingProjectIndex < 0 || editingProjectIndex >= projectCount) {
    gfx->setCursor(4, 4);
    gfx->print("No project selected");
    return;
  }

  Project& p = projects[editingProjectIndex];

  gfx->setTextFont(1);
  gfx->setCursor(4, 4);
  gfx->print("Essential Shots");
  gfx->setCursor(4, 4 + 12 * getFontScale());
  gfx->print("Arrows: move, Space: rename");
  gfx->setCursor(4, 4 + 2 * 12 * getFontScale());
  gfx->print("Enter/right: toggle, Back: A/,/Del");

  const int startY = 44;
  const int lh = 12 * getFontScale();

  if (selectedShotIndex < 0) selectedShotIndex = 0;
  if (selectedShotIndex >= MAX_SHOTS) selectedShotIndex = MAX_SHOTS - 1;

  for (int i = 0; i < MAX_SHOTS; ++i) {
    int y = startY + i * lh;
    gfx->setCursor(4, y);
    gfx->print(i == selectedShotIndex ? ">" : " ");
    gfx->setCursor(14, y);
    gfx->print(p.shots[i].done ? "[x] " : "[ ] ");
    if (p.shots[i].label[0]) {
      gfx->print(p.shots[i].label);
    } else {
      gfx->print("Shot ");
      gfx->print(i + 1);
    }
  }
}

// ----- Quick Shot Lists drawing -----

static void drawQuickShotsList() {
  auto gfx = &M5Cardputer.Display;
  gfx->fillScreen(BLACK);
  gfx->setTextColor(WHITE, BLACK);

  gfx->setTextFont(1);
  gfx->setCursor(4, 4);
  gfx->print("Quick Shot Lists");
  gfx->setCursor(4, 4 + 12 * getFontScale());
  gfx->print("Arrows: move, Space: rename");
  gfx->setCursor(4, 4 + 2 * 12 * getFontScale());
  gfx->print("Enter/right: toggle/save/reset");

  const int startY = 44;
  const int lh = 12 * getFontScale();
  const int TOTAL_ITEMS = QUICK_SHOTS_COUNT + 2;

  int maxRows = (gfx->height() - startY) / lh;
  if (maxRows < 1) maxRows = 1;

  if (quickShotSelection < 0) quickShotSelection = 0;
  if (quickShotSelection >= TOTAL_ITEMS) quickShotSelection = TOTAL_ITEMS - 1;

  if (quickShotSelection < quickShotScroll) quickShotScroll = quickShotSelection;
  else if (quickShotSelection >= quickShotScroll + maxRows)
    quickShotScroll = quickShotSelection - maxRows + 1;

  if (quickShotScroll < 0) quickShotScroll = 0;
  int maxScroll = TOTAL_ITEMS - maxRows;
  if (maxScroll < 0) maxScroll = 0;
  if (quickShotScroll > maxScroll) quickShotScroll = maxScroll;

  for (int row = 0; row < maxRows; ++row) {
    int idx = quickShotScroll + row;
    if (idx >= TOTAL_ITEMS) break;

    int y = startY + row * lh;

    gfx->setCursor(4, y);
    gfx->print(idx == quickShotSelection ? ">" : " ");
    gfx->setCursor(14, y);

    if (idx < QUICK_SHOTS_COUNT) {
      gfx->print(quickShots[idx].done ? "[x] " : "[ ] ");
      if (quickShots[idx].label[0]) {
        gfx->print(quickShots[idx].label);
      } else {
        gfx->print("Shot ");
        gfx->print(idx + 1);
      }
    } else if (idx == QUICK_SHOTS_COUNT) {
      gfx->print("[Save]");
    } else {
      gfx->print("[Reset defaults]");
    }
  }
}

// ----- Gear Checklist drawing -----

static void drawGearChecklist() {
  auto gfx = &M5Cardputer.Display;
  gfx->fillScreen(BLACK);
  gfx->setTextColor(WHITE, BLACK);

  gfx->setTextFont(1);
  gfx->setCursor(4, 4);
  gfx->print("Gear Checklist");
  gfx->setCursor(4, 4 + 12 * getFontScale());
  gfx->print("Arrows: move, Space: rename");
  gfx->setCursor(4, 4 + 2 * 12 * getFontScale());
  gfx->print("Enter/right: toggle/save/reset");

  const int startY = 44;
  const int lh = 12 * getFontScale();
  const int TOTAL_ITEMS = GEAR_COUNT + 2;

  int maxRows = (gfx->height() - startY) / lh;
  if (maxRows < 1) maxRows = 1;

  if (gearSelection < 0) gearSelection = 0;
  if (gearSelection >= TOTAL_ITEMS) gearSelection = TOTAL_ITEMS - 1;

  if (gearSelection < gearScroll) gearScroll = gearSelection;
  else if (gearSelection >= gearScroll + maxRows)
    gearScroll = gearSelection - maxRows + 1;

  if (gearScroll < 0) gearScroll = 0;
  int maxScroll = TOTAL_ITEMS - maxRows;
  if (maxScroll < 0) maxScroll = 0;
  if (gearScroll > maxScroll) gearScroll = maxScroll;

  for (int row = 0; row < maxRows; ++row) {
    int idx = gearScroll + row;
    if (idx >= TOTAL_ITEMS) break;

    int y = startY + row * lh;

    gfx->setCursor(4, y);
    gfx->print(idx == gearSelection ? ">" : " ");
    gfx->setCursor(14, y);

    if (idx < GEAR_COUNT) {
      gfx->print(gearItems[idx].done ? "[x] " : "[ ] ");
      if (gearItems[idx].label[0]) {
        gfx->print(gearItems[idx].label);
      } else {
        gfx->print("Item ");
        gfx->print(idx + 1);
      }
    } else if (idx == GEAR_COUNT) {
      gfx->print("[Save]");
    } else {
      gfx->print("[Reset defaults]");
    }
  }
}

// ----- Project Suggestions drawing -----

static void drawProjectSuggest() {
  auto gfx = &M5Cardputer.Display;
  gfx->fillScreen(BLACK);
  gfx->setTextColor(WHITE, BLACK);

  gfx->setTextFont(1);
  gfx->setCursor(4, 4);
  gfx->print("Project Suggestions");
  gfx->setCursor(4, 4 + 12 * getFontScale());
  gfx->print("Space: new suggestion");
  gfx->setCursor(4, 4 + 2 * 12 * getFontScale());
  gfx->print("Enter: save as project");

  char sentence[256];
  snprintf(sentence, sizeof(sentence),
           "go to %s to take pictures of %s in the style of %s",
           suggestLocations[currentSuggestLocation],
           suggestSubjects[currentSuggestSubject],
           suggestStyles[currentSuggestStyle]);

  int y = 44;
  y = drawWrappedText(gfx, sentence, 4, y, gfx->width() - 8, 12 * getFontScale());

  if (suggestNoSpace) {
    y += 8;
    gfx->setCursor(4, y);
    gfx->print("No free project slots.");
  }
}

// ----- Remote Shutter drawing -----

static void drawRemoteShutter() {
  auto gfx = &M5Cardputer.Display;
  gfx->fillScreen(BLACK);
  gfx->setTextColor(WHITE, BLACK);

  gfx->setTextFont(1);
  gfx->setCursor(4, 4);
  gfx->print("Remote Shutter");
  gfx->setCursor(4, 4 + 12 * getFontScale());
  gfx->print("Space/Enter: trigger");
  gfx->setCursor(4, 4 + 2 * 12 * getFontScale());
  gfx->print("Back: A / , / Del");
  gfx->setCursor(4, 44);
  gfx->print("Use Grove pin ");
  gfx->print(REMOTE_SHUTTER_PIN);
  gfx->setCursor(4, 60);
  gfx->print("CUSTOM CABLE REQUIRED");
}

// ----- Interval Timer drawing -----

static void drawIntervalTimer() {
  auto gfx = &M5Cardputer.Display;
  gfx->fillScreen(BLACK);
  gfx->setTextColor(WHITE, BLACK);

  gfx->setTextFont(1);
  gfx->setCursor(4, 4);
  gfx->print("Interval Timer");
  gfx->setCursor(4, 4 + 12 * getFontScale());
  gfx->print("Up/Down: change interval");
  gfx->setCursor(4, 4 + 2 * 12 * getFontScale());
  gfx->print("Space/Enter: start/stop");
  gfx->setCursor(4, 4 + 3 * 12 * getFontScale());
  gfx->print("Back: A / , / Del");

  gfx->setCursor(4, 56);
  gfx->print("Interval: ");
  gfx->print(intervalSeconds, 1);
  gfx->print(" s");

  gfx->setCursor(4, 70);
  gfx->print("State: ");
  gfx->print(intervalRunning ? "Running" : "Stopped");

  gfx->setCursor(4, 86);
  gfx->print("CUSTOM CABLE REQUIRED");
}

// ----- Photography Exposure Helper drawing -----

static void drawExposureHelper() {
  auto gfx = &M5Cardputer.Display;
  gfx->fillScreen(BLACK);
  gfx->setTextColor(WHITE, BLACK);
  gfx->setTextFont(1);

  gfx->setCursor(4, 4);
  gfx->print("Photography Exposure Helper");
  gfx->setCursor(4, 4 + 12 * getFontScale());
  gfx->print("Arrows: move  Enter: lock");
  gfx->setCursor(4, 4 + 2 * 12 * getFontScale());
  gfx->print("Space: edit value  Back: A/,/Del");

  int y = 44;
  const int lh = 12 * getFontScale();

  int shutterDenom = 0;
  if (exposureShutter > 0.0f) {
    shutterDenom = (int)roundf(1.0f / exposureShutter);
    if (shutterDenom < 1) shutterDenom = 1;
  }

  for (int field = 0; field < EXP_FIELD_COUNT; ++field) {
    char marker = (exposureSelectedField == field) ? '>' : ' ';
    gfx->setCursor(4, y);
    gfx->print(marker);
    gfx->setCursor(14, y);

    bool isLocked = (field == exposureLockedField);
    bool isEditingThisField = (exposureEditing && exposureSelectedField == field);

    if (field == EXP_FIELD_BRIGHTNESS) {
      gfx->print("Brightness: ");
      gfx->print(exposureBrightnessNames[exposureBrightnessIndex]);
    } else if (field == EXP_FIELD_ISO) {
      gfx->print("ISO: ");
      if (isEditingThisField) {
        if (exposureEditLength > 0) {
          gfx->print(exposureEditBuffer);
        }
      } else {
        gfx->print((int)roundf(exposureISO));
      }
      if (isLocked) gfx->print(" [L]");
      if (isEditingThisField) gfx->print(" (edit)");
    } else if (field == EXP_FIELD_APERTURE) {
      gfx->print("Aperture: f/");
      if (isEditingThisField) {
        if (exposureEditLength > 0) {
          gfx->print(exposureEditBuffer);
        }
      } else {
        gfx->print(exposureAperture, 1);
      }
      if (isLocked) gfx->print(" [L]");
      if (isEditingThisField) gfx->print(" (edit)");
    } else if (field == EXP_FIELD_SHUTTER) {
      gfx->print("Shutter: 1/");
      if (isEditingThisField) {
        if (exposureEditLength > 0) {
          gfx->print(exposureEditBuffer);
        }
      } else {
        gfx->print(shutterDenom);
      }
      gfx->print(" s");
      if (isLocked) gfx->print(" [L]");
      if (isEditingThisField) gfx->print(" (edit)");
    } else if (field == EXP_FIELD_BACK) {
      gfx->print("[Back]");
    }

    y += lh;
  }
}

// ----- Darkroom Timer drawing -----

static void drawDarkroomTimer() {
  auto gfx = &M5Cardputer.Display;
  gfx->fillScreen(BLACK);
  gfx->setTextColor(WHITE, BLACK);
  gfx->setTextFont(1);

  gfx->setCursor(4, 4);
  gfx->print("Darkroom Timer");
  gfx->setCursor(4, 4 + 12 * getFontScale());
  gfx->print("E/S: move  Space: edit");
  gfx->setCursor(4, 4 + 2 * 12 * getFontScale());
  gfx->print("Enter/D//: start/stop, Back: A/,/Del");

  int y = 44;
  const int lh = 12 * getFontScale();

  auto printMMSS = [&](uint32_t secs) {
    uint32_t m = secs / 60;
    uint32_t s = secs % 60;
    char buf[6];
    snprintf(buf, sizeof(buf), "%02u:%02u", (unsigned)m, (unsigned)s);
    M5Cardputer.Display.print(buf);
  };

  auto printEditMMSS = [&]() {
    uint32_t val = 0;
    for (int i = 0; i < darkroomEditCount; ++i) {
      val = val * 10 + (uint32_t)(darkroomEditDigits[i] - '0');
    }
    uint32_t m = val / 100;
    uint32_t s = val % 100;
    if (s > 59) s = 59;
    char buf[6];
    snprintf(buf, sizeof(buf), "%02u:%02u", (unsigned)m, (unsigned)s);
    M5Cardputer.Display.print(buf);
  };

  uint32_t devShowSecs = (darkDev.running || darkDev.remainingSeconds > 0)
                           ? darkDev.remainingSeconds
                           : darkDev.totalSeconds;
  uint32_t fixShowSecs = (darkFix.running || darkFix.remainingSeconds > 0)
                           ? darkFix.remainingSeconds
                           : darkFix.totalSeconds;

  for (int i = 0; i < 5; ++i) {
    char marker = (darkroomSelection == i) ? '>' : ' ';
    M5Cardputer.Display.setCursor(4, y);
    M5Cardputer.Display.print(marker);
    M5Cardputer.Display.setCursor(14, y);

    bool isEditingThis = (darkroomEditing && darkroomEditingField == i);

    switch (i) {
      case 0:
        M5Cardputer.Display.print("Dev Time: ");
        if (isEditingThis && darkroomEditCount > 0) {
          printEditMMSS();
        } else {
          printMMSS(devShowSecs);
        }
        break;
      case 1:
        M5Cardputer.Display.print("Dev Agitate: ");
        if (isEditingThis && darkroomEditCount > 0) {
          printEditMMSS();
        } else {
          printMMSS(darkDev.agitationSeconds);
        }
        break;
      case 2:
        M5Cardputer.Display.print("Fix Time: ");
        if (isEditingThis && darkroomEditCount > 0) {
          printEditMMSS();
        } else {
          printMMSS(fixShowSecs);
        }
        break;
      case 3:
        M5Cardputer.Display.print("Fix Agitate: ");
        if (isEditingThis && darkroomEditCount > 0) {
          printEditMMSS();
        } else {
          printMMSS(darkFix.agitationSeconds);
        }
        break;
      case 4:
        M5Cardputer.Display.print("[Back]");
        break;
    }

    y += lh;
  }

  y += 4;
  M5Cardputer.Display.setCursor(4, y);
  M5Cardputer.Display.print("Dev: ");
  M5Cardputer.Display.print(darkDev.running ? "running" : "stopped");
  y += lh;
  M5Cardputer.Display.setCursor(4, y);
  M5Cardputer.Display.print("Fix: ");
  M5Cardputer.Display.print(darkFix.running ? "running" : "stopped");
}

// ----- Clapper drawing -----

static void drawClapperIdle() {
  auto gfx = &M5Cardputer.Display;
  gfx->fillScreen(BLACK);
  gfx->setTextColor(WHITE, BLACK);
  gfx->setTextFont(1);
  gfx->setTextSize(getFontScale());

  gfx->setCursor(4, 4);
  gfx->print("Clapper");
  gfx->setCursor(4, 4 + 12 * getFontScale());
  gfx->print("Arrow keys to navigate");

  gfx->setCursor(4, 32);
  gfx->print("Number of claps: ");
  gfx->print(clapperNumClaps);

  gfx->setCursor(4, 48);
  gfx->print("Space/Enter: start");
  gfx->setCursor(4, 60);
  gfx->print("Back: A / , / Del");
}

// ----- Text Notes drawing -----

static void drawTextNotesList() {
  auto gfx = &M5Cardputer.Display;
  gfx->fillScreen(BLACK);
  gfx->setTextColor(WHITE, BLACK);
  gfx->setTextFont(1);

  gfx->setCursor(4, 4);
  gfx->print("Text Notes");
  gfx->setCursor(4, 4 + 12 * getFontScale());
  gfx->print("E/S: move  Enter: open");
  gfx->setCursor(4, 4 + 2 * 12 * getFontScale());
  gfx->print("Space: new note  Back: A/,/Del");

  const int startY = 44;
  const int lh = 12 * getFontScale();
  const int TOTAL_ITEMS = noteCount + 2;  // notes + [New Note] + [Back]

  int maxRows = (gfx->height() - startY) / lh;
  if (maxRows < 1) maxRows = 1;

  if (selectedNoteIndex < 0) selectedNoteIndex = 0;
  if (selectedNoteIndex >= TOTAL_ITEMS) selectedNoteIndex = TOTAL_ITEMS - 1;

  if (selectedNoteIndex < noteScroll) noteScroll = selectedNoteIndex;
  else if (selectedNoteIndex >= noteScroll + maxRows)
    noteScroll = selectedNoteIndex - maxRows + 1;

  if (noteScroll < 0) noteScroll = 0;
  int maxScroll = TOTAL_ITEMS - maxRows;
  if (maxScroll < 0) maxScroll = 0;
  if (noteScroll > maxScroll) noteScroll = maxScroll;

  for (int row = 0; row < maxRows; ++row) {
    int idx = noteScroll + row;
    if (idx >= TOTAL_ITEMS) break;

    int y = startY + row * lh;
    gfx->setCursor(4, y);
    gfx->print(idx == selectedNoteIndex ? ">" : " ");
    gfx->setCursor(14, y);

    if (idx < noteCount) {
      TextNote& n = textNotes[idx];
      gfx->print("Note ");
      gfx->print(idx + 1);
      gfx->print(": ");
      char preview[32];
      strncpy(preview, n.text, sizeof(preview) - 1);
      preview[sizeof(preview) - 1] = '\0';
      if (strlen(preview) > 20) {
        preview[20] = '.';
        preview[21] = '.';
        preview[22] = '.';
        preview[23] = '\0';
      }
      gfx->print(preview);
    } else if (idx == noteCount) {
      gfx->print("[New Note]");
    } else {
      gfx->print("[Back]");
    }
  }
}

static void drawTextNoteView() {
  auto gfx = &M5Cardputer.Display;
  gfx->fillScreen(BLACK);
  gfx->setTextColor(WHITE, BLACK);
  gfx->setTextFont(1);

  if (currentNoteViewIndex < 0 || currentNoteViewIndex >= noteCount) {
    gfx->setCursor(4, 4);
    gfx->print("No note selected");
    return;
  }

  TextNote& n = textNotes[currentNoteViewIndex];

  gfx->setCursor(4, 4);
  gfx->print("Text Note");
  gfx->setCursor(4, 4 + 12 * getFontScale());
  gfx->print("Time: ");
  gfx->print(n.time[0] ? n.time : "(no time)");

  int y = 32;
  gfx->setCursor(4, y);
  gfx->print("Note:");
  y += 12 * getFontScale();

  y = drawWrappedText(gfx, n.text, 4, y, gfx->width() - 8, 12 * getFontScale());
  y += 4;

  const int lh = 12 * getFontScale();
  if (noteViewSelection < 0) noteViewSelection = 0;
  if (noteViewSelection > 2) noteViewSelection = 2;

  gfx->setCursor(4, y);
  gfx->print(noteViewSelection == 0 ? ">" : " ");
  gfx->setCursor(14, y);
  gfx->print("[Edit text]");
  y += lh;

  gfx->setCursor(4, y);
  gfx->print(noteViewSelection == 1 ? ">" : " ");
  gfx->setCursor(14, y);
  gfx->print("[Delete note]");
  y += lh;

  gfx->setCursor(4, y);
  gfx->print(noteViewSelection == 2 ? ">" : " ");
  gfx->setCursor(14, y);
  gfx->print("[Back]");
}

// ----- Text input drawing -----

static void drawTextInput() {
  auto gfx = &M5Cardputer.Display;
  gfx->fillScreen(BLACK);
  gfx->setTextColor(WHITE, BLACK);

  gfx->setTextFont(1);
  gfx->setCursor(4, 4);
  gfx->print("Edit ");
  if (currentEditTitle) gfx->print(currentEditTitle);

  gfx->setCursor(4, 20);
  gfx->print(currentEditBuffer);

  gfx->setCursor(4, 4 + 3 * 12 * getFontScale());
  gfx->print("Type text, Backspace deletes");
  gfx->setCursor(4, 52);
  gfx->print("Enter: done");
}

// ----- Scenes (Settings Checker) drawing -----

static void drawScenesList() {
  auto gfx = &M5Cardputer.Display;
  gfx->fillScreen(BLACK);
  gfx->setTextColor(WHITE, BLACK);

  gfx->setTextFont(1);
  gfx->setCursor(4, 4);
  gfx->print("Settings Checker");
  gfx->setCursor(4, 4 + 12 * getFontScale());
  gfx->print("Arrow keys to navigate");

  const int startY = 32;
  const int lh = 12 * getFontScale();

  int itemCount = (sceneCount < MAX_SCENES) ? (sceneCount + 1) : sceneCount;

  if (itemCount == 0) {
    gfx->setCursor(4, startY);
    gfx->print("No scenes yet.");
    return;
  }

  if (selectedSceneIndex < 0) selectedSceneIndex = 0;
  if (selectedSceneIndex >= itemCount) selectedSceneIndex = itemCount - 1;

  for (int i = 0; i < itemCount; ++i) {
    int y = startY + i * lh;
    gfx->setCursor(4, y);
    gfx->print(i == selectedSceneIndex ? ">" : " ");
    gfx->setCursor(14, y);
    if (i < sceneCount) {
      Scene& s = scenes[i];
      gfx->print(s.name[0] == '\0' ? "(Untitled scene)" : s.name);
    } else {
      gfx->print("[New Scene]");
    }
  }
}

static void drawSceneEdit() {
  auto gfx = &M5Cardputer.Display;
  gfx->fillScreen(BLACK);
  gfx->setTextColor(WHITE, BLACK);

  if (editingSceneIndex < 0 || editingSceneIndex >= sceneCount) {
    gfx->setCursor(4, 4);
    gfx->print("No scene selected");
    return;
  }

  Scene& s = scenes[editingSceneIndex];

  gfx->setTextFont(1);
  gfx->setCursor(4, 4);
  gfx->print("Edit Scene");
  gfx->setCursor(4, 4 + 12 * getFontScale());
  gfx->print("Arrow keys to navigate");

  const int startY = 32;
  const int lh = 12 * getFontScale();
  const int ITEM_COUNT = 6;

  if (sceneEditSelection < 0) sceneEditSelection = 0;
  if (sceneEditSelection >= ITEM_COUNT) sceneEditSelection = ITEM_COUNT - 1;

  for (int i = 0; i < ITEM_COUNT; ++i) {
    int y = startY + i * lh;
    gfx->setCursor(4, y);
    gfx->print(i == sceneEditSelection ? ">" : " ");
    gfx->setCursor(14, y);

    switch (i) {
      case 0:
        gfx->print("Name: ");
        gfx->print(s.name[0] == '\0' ? "(none)" : s.name);
        break;
      case 1:
        gfx->print("[Settings (");
        gfx->print(s.settingCount);
        gfx->print(")]");
        break;
      case 2:
        gfx->print("[Duplicate Scene]");
        break;
      case 3:
        gfx->print("[Save Scene]");
        break;
      case 4:
        gfx->print("[Delete Scene]");
        break;
      case 5:
      default:
        gfx->print("[Back]");
        break;
    }
  }
}

static void drawSceneSettingsList() {
  auto gfx = &M5Cardputer.Display;
  gfx->fillScreen(BLACK);
  gfx->setTextColor(WHITE, BLACK);

  if (editingSceneIndex < 0 || editingSceneIndex >= sceneCount) {
    gfx->setCursor(4, 4);
    gfx->print("No scene selected");
    return;
  }

  Scene& s = scenes[editingSceneIndex];

  gfx->setTextFont(1);
  gfx->setCursor(4, 4);
  gfx->print("Scene Settings");
  gfx->setCursor(4, 4 + 12 * getFontScale());
  gfx->print("Arrow keys to navigate");

  const int startY = 32;
  const int lh = 12 * getFontScale();

  int count = s.settingCount;
  int itemCount = count;
  if (count < MAX_SCENE_SETTINGS) itemCount = count + 1;

  if (itemCount == 0) {
    gfx->setCursor(4, startY);
    gfx->print("[Add new setting]");
    return;
  }

  if (selectedSceneSettingIndex < 0) selectedSceneSettingIndex = 0;
  if (selectedSceneSettingIndex >= itemCount) selectedSceneSettingIndex = itemCount - 1;

  for (int i = 0; i < itemCount; ++i) {
    int y = startY + i * lh;
    gfx->setCursor(4, y);
    gfx->print(i == selectedSceneSettingIndex ? ">" : " ");
    gfx->setCursor(14, y);

    if (i < count) {
      SceneSetting& st = s.settings[i];
      if (st.name[0]) {
        gfx->print(st.name);
      } else {
        gfx->print("Setting ");
        gfx->print(i + 1);
      }
      gfx->print(" - ");
      if (st.value[0]) {
        gfx->print(st.value);
      } else {
        gfx->print("(unset)");
      }
    } else {
      gfx->print("[Add new setting]");
    }
  }
}

static void drawSceneSettingEdit() {
  auto gfx = &M5Cardputer.Display;
  gfx->fillScreen(BLACK);
  gfx->setTextColor(WHITE, BLACK);

  if (editingSceneIndex < 0 || editingSceneIndex >= sceneCount) {
    gfx->setCursor(4, 4);
    gfx->print("No scene selected");
    return;
  }

  Scene& s = scenes[editingSceneIndex];

  if (selectedSceneSettingIndex < 0 || selectedSceneSettingIndex >= s.settingCount) {
    gfx->setCursor(4, 4);
    gfx->print("No setting selected");
    return;
  }

  SceneSetting& st = s.settings[selectedSceneSettingIndex];

  gfx->setTextFont(1);
  gfx->setCursor(4, 4);
  gfx->print("Edit Setting");
  gfx->setCursor(4, 4 + 12 * getFontScale());
  gfx->print("Arrow keys to navigate");

  const int startY = 32;
  const int lh = 12 * getFontScale();
  const int ITEM_COUNT = 5;

  if (sceneSettingEditSelection < 0) sceneSettingEditSelection = 0;
  if (sceneSettingEditSelection >= ITEM_COUNT) sceneSettingEditSelection = ITEM_COUNT - 1;

  for (int i = 0; i < ITEM_COUNT; ++i) {
    int y = startY + i * lh;
    gfx->setCursor(4, y);
    gfx->print(i == sceneSettingEditSelection ? ">" : " ");
    gfx->setCursor(14, y);

    switch (i) {
      case 0:
        gfx->print("Name: ");
        gfx->print(st.name[0] == '\0' ? "(none)" : st.name);
        break;
      case 1:
        gfx->print("Choice: ");
        gfx->print(st.value[0] == '\0' ? "(none)" : st.value);
        break;
      case 2:
        gfx->print("[Save]");
        break;
      case 3:
        gfx->print("[Delete]");
        break;
      case 4:
      default:
        gfx->print("[Back]");
        break;
    }
  }
}

// ----- Reset SD Card confirm drawing -----

static void drawResetSdConfirm() {
  auto gfx = &M5Cardputer.Display;
  gfx->fillScreen(BLACK);
  gfx->setTextColor(WHITE, BLACK);

  gfx->setTextFont(2);
  gfx->setCursor(10, 10);
  gfx->print("Reset SD Card");

  gfx->setTextFont(1);
  gfx->setCursor(10, 30);
  gfx->print("ALL DATA WILL BE ERASED");
  gfx->setCursor(10, 42);
  gfx->print("This cannot be undone.");
  gfx->setCursor(10, 60);
  gfx->print("Are you sure?");

  int y = 84;
  gfx->setCursor(10, y);
  gfx->print(resetSdSelection == 0 ? ">" : " ");
  gfx->print(" Yes");
  y += 12 * getFontScale();
  gfx->setCursor(10, y);
  gfx->print(resetSdSelection == 1 ? ">" : " ");
  gfx->print(" No");
}

// ----- Set Date & Time drawing -----

static void drawSetDateTime() {
  auto gfx = &M5Cardputer.Display;
  gfx->fillScreen(BLACK);
  gfx->setTextColor(WHITE, BLACK);

  gfx->setTextFont(2);
  gfx->setCursor(10, 10);
  gfx->print("Set Date & Time");

  gfx->setTextFont(1);
  gfx->setCursor(10, 28);
  gfx->print("Up/Down: field");
  gfx->setCursor(10, 40);
  gfx->print("Left/Right: +/-");
  gfx->setCursor(10, 52);
  gfx->print("Enter: save   Del: back");

  int y = 70;

  auto drawField = [&](int fieldIndex, const char* label, int value, int width) {
    gfx->setCursor(10, y);
    if (dtSelectedField == fieldIndex) {
      gfx->print(">");
    } else {
      gfx->print(" ");
    }
    gfx->print(label);
    gfx->print(": ");

    char buf[8];
    if (width == 4) {
      snprintf(buf, sizeof(buf), "%04d", value);
    } else {
      snprintf(buf, sizeof(buf), "%02d", value);
    }
    gfx->print(buf);
    y += 12 * getFontScale();
  };

  drawField(DT_FIELD_YEAR, "Year", dtYear, 4);
  drawField(DT_FIELD_MONTH, "Month", dtMonth, 2);
  drawField(DT_FIELD_DAY, "Day", dtDay, 2);
  drawField(DT_FIELD_HOUR, "Hour", dtHour, 2);
  drawField(DT_FIELD_MINUTE, "Minute", dtMinute, 2);
}

static void drawFontSizeScreen() {
  auto gfx = &M5Cardputer.Display;
  gfx->fillScreen(BLACK);
  gfx->setTextColor(WHITE, BLACK);

  gfx->setTextFont(2);
  gfx->setCursor(10, 10);
  gfx->print("Font Size");

  gfx->setTextFont(1);
  gfx->setCursor(10, 28);
  gfx->print("Small or Large");

  int lh = 12 * getFontScale();
  int y = 48;

  gfx->setCursor(10, y);
  gfx->print(fontSizeSelection == 0 ? ">" : " ");
  gfx->print(" Small");
  if (uiFontSize == 0) {
    gfx->print(" (current)");
  }

  y += lh;
  gfx->setCursor(10, y);
  gfx->print(fontSizeSelection == 1 ? ">" : " ");
  gfx->print(" Large");
  if (uiFontSize == 1) {
    gfx->print(" (current)");
  }
}

// ----- Backup Log drawing -----

static void drawBackupLogList() {
  auto gfx = &M5Cardputer.Display;
  gfx->fillScreen(BLACK);
  gfx->setTextColor(WHITE, BLACK);
  gfx->setTextFont(1);

  gfx->setCursor(4, 4);
  gfx->print("Backup Log");
  gfx->setCursor(4, 4 + 12 * getFontScale());
  gfx->print("E/S: move  Enter: open");
  gfx->setCursor(4, 4 + 2 * 12 * getFontScale());
  gfx->print("Space: new  Back: A/,/Del");

  const int startY = 44;
  const int lh = 12 * getFontScale();

  int itemCount = getBackupListItemCount();
  if (itemCount == 0) {
    gfx->setCursor(4, startY);
    gfx->print("No backups yet.");
    return;
  }

  if (backupSelectedIndex < 0) backupSelectedIndex = 0;
  if (backupSelectedIndex >= itemCount) backupSelectedIndex = itemCount - 1;

  for (int i = 0; i < itemCount; ++i) {
    int y = startY + i * lh;
    gfx->setCursor(4, y);
    gfx->print(i == backupSelectedIndex ? ">" : " ");
    gfx->setCursor(14, y);

    if (i < backupCount) {
      BackupEntry& b = backupEntries[i];
      // date + location preview
      gfx->print(b.date[0] ? b.date : "YYYY/MM/DD");
      gfx->print(" - ");
      if (b.location[0]) {
        char loc[22];
        strncpy(loc, b.location, sizeof(loc) - 1);
        loc[sizeof(loc) - 1] = '\0';
        if (strlen(loc) > 16) {
          loc[16] = '.';
          loc[17] = '.';
          loc[18] = '.';
          loc[19] = '\0';
        }
        gfx->print(loc);
      } else {
        gfx->print("(no location)");
      }
    } else {
      gfx->print("[New Backup]");
    }
  }
}

static void drawBackupLogEdit() {
  auto gfx = &M5Cardputer.Display;
  gfx->fillScreen(BLACK);
  gfx->setTextColor(WHITE, BLACK);
  gfx->setTextFont(1);

  if (editingBackupIndex < 0 || editingBackupIndex >= backupCount) {
    gfx->setCursor(4, 4);
    gfx->print("No entry selected");
    return;
  }

  BackupEntry& b = backupEntries[editingBackupIndex];

  gfx->setCursor(4, 4);
  gfx->print("Edit Backup Entry");
  gfx->setCursor(4, 4 + 12 * getFontScale());
  gfx->print("Arrow keys to navigate");

  const int startY = 32;
  const int lh = 12 * getFontScale();
  const int ITEM_COUNT = 6;

  if (backupEditSelection < 0) backupEditSelection = 0;
  if (backupEditSelection >= ITEM_COUNT) backupEditSelection = ITEM_COUNT - 1;

  for (int i = 0; i < ITEM_COUNT; ++i) {
    int y = startY + i * lh;
    gfx->setCursor(4, y);
    gfx->print(i == backupEditSelection ? ">" : " ");
    gfx->setCursor(14, y);

    switch (i) {
      case 0:
        gfx->print("Date (YYYY/MM/DD): ");
        gfx->print(b.date[0] ? b.date : "(none)");
        break;
      case 1:
        gfx->print("Location: ");
        gfx->print(b.location[0] ? b.location : "(none)");
        break;
      case 2:
        gfx->print("Notes: ");
        if (b.notes[0]) {
          char preview[26];
          strncpy(preview, b.notes, sizeof(preview) - 1);
          preview[sizeof(preview) - 1] = '\0';
          if (strlen(preview) > 20) {
            preview[20] = '.';
            preview[21] = '.';
            preview[22] = '.';
            preview[23] = '\0';
          }
          gfx->print(preview);
        } else {
          gfx->print("(none)");
        }
        break;
      case 3:
        gfx->print("[Save]");
        break;
      case 4:
        gfx->print("[Delete Backup]");
        break;
      case 5:
      default:
        gfx->print("[Back]");
        break;
    }
  }
}

// ----- Roll / Take Tracker drawing -----

static void drawRollTracker() {
  auto gfx = &M5Cardputer.Display;
  gfx->fillScreen(BLACK);
  gfx->setTextColor(WHITE, BLACK);
  gfx->setTextFont(1);

  gfx->setCursor(4, 4);
  gfx->print("Roll / Take Tracker");
  gfx->setCursor(4, 4 + 12 * getFontScale());
  gfx->print("E/S: move  Space: +1 shot");
  gfx->setCursor(4, 4 + 2 * 12 * getFontScale());
  gfx->print("Enter/D//: edit/activate");
  gfx->setCursor(4, 4 + 3 * 12 * getFontScale());
  gfx->print("Back: A/,/Del");

  const int startY = 56;
  const int lh = 12 * getFontScale();
  const int ITEM_COUNT = 6;  // Film, ISO, Total, Taken, Reset, Back

  if (rollTrackerSelection < 0) rollTrackerSelection = 0;
  if (rollTrackerSelection >= ITEM_COUNT) rollTrackerSelection = ITEM_COUNT - 1;

  for (int i = 0; i < ITEM_COUNT; ++i) {
    int y = startY + i * lh;
    gfx->setCursor(4, y);
    gfx->print(i == rollTrackerSelection ? ">" : " ");
    gfx->setCursor(14, y);

    switch (i) {
      case 0:
        gfx->print("Film: ");
        if (rollTracker.filmType[0]) gfx->print(rollTracker.filmType);
        else gfx->print("(none)");
        break;
      case 1:
        gfx->print("ISO: ");
        if (rollTracker.iso[0]) gfx->print(rollTracker.iso);
        else gfx->print("(none)");
        break;
      case 2:
        gfx->print("Total shots: ");
        if (rollTracker.totalShots[0]) gfx->print(rollTracker.totalShots);
        else gfx->print("(none)");
        break;
      case 3:
        gfx->print("Shots taken: ");
        gfx->print(rollTracker.shotsTaken);
        break;
      case 4:
        gfx->print("[Reset counter]");
        break;
      case 5:
        gfx->print("[Back]");
        break;
    }
  }
}

// ---------- Input handling ----------

static void handleSplashInput() {
  bool keyAct = M5Cardputer.Keyboard.isChange();
  bool btn = M5Cardputer.BtnA.wasPressed();
  if (!keyAct && !btn) return;

  appState = STATE_MAIN_MENU;
  selectedMenuIndex = 0;
  drawMainMenu();
}

static void handleMainMenuInput() {
  bool keyAct = M5Cardputer.Keyboard.isChange();
  bool btn = M5Cardputer.BtnA.wasPressed();
  if (!keyAct && !btn) return;

  auto ks = M5Cardputer.Keyboard.keysState();
  bool moved = false;

  for (auto c : ks.word) {
    if (isUpChar(c)) {
      selectedMenuIndex--;
      if (selectedMenuIndex < 0) selectedMenuIndex = MAIN_MENU_COUNT - 1;
      moved = true;
    } else if (isDownChar(c)) {
      selectedMenuIndex++;
      if (selectedMenuIndex >= MAIN_MENU_COUNT) selectedMenuIndex = 0;
      moved = true;
    } else if (isForwardChar(c)) {
      // If "Sleep" is selected, go straight into soft sleep
      if (selectedMenuIndex == MAIN_MENU_SLEEP_INDEX) {
        enterSoftSleep();
      } else {
        currentMainMenuIndex = selectedMenuIndex;
        selectedSubIndex = 0;
        appState = STATE_SUB_MENU;
        drawSubMenu();
      }
      return;
    }
  }

  if (moved) drawMainMenu();

  if (ks.enter || btn) {
    if (selectedMenuIndex == MAIN_MENU_SLEEP_INDEX) {
      enterSoftSleep();
      return;
    }

    currentMainMenuIndex = selectedMenuIndex;
    selectedSubIndex = 0;
    appState = STATE_SUB_MENU;
    drawSubMenu();
  }
}

static void handleSubMenuInput() {
  bool keyAct = M5Cardputer.Keyboard.isChange();
  bool btn = M5Cardputer.BtnA.wasPressed();
  if (!keyAct && !btn) return;

  auto ks = M5Cardputer.Keyboard.keysState();

  const char** items;
  int count;
  getSubMenuFor(currentMainMenuIndex, &items, &count);

  bool moved = false;
  bool goBack = false;
  bool goForward = false;

  for (auto c : ks.word) {
    if (isUpChar(c)) {
      selectedSubIndex--;
      if (selectedSubIndex < 0) selectedSubIndex = count - 1;
      moved = true;
    } else if (isDownChar(c)) {
      selectedSubIndex++;
      if (selectedSubIndex >= count) selectedSubIndex = 0;
      moved = true;
    } else if (isBackChar(c)) {
      goBack = true;
    } else if (isForwardChar(c)) {
      goForward = true;
    }
  }

  if (ks.del) goBack = true;

  if (goBack) {
    appState = STATE_MAIN_MENU;
    drawMainMenu();
    return;
  }

  if (moved) drawSubMenu();

  if (goForward || ks.enter || btn) {
    if (currentMainMenuIndex == 0) {
      // Projects
      if (selectedSubIndex == 0) {
        appState = STATE_PROJECT_LIST;
        selectedProjectIndex = 0;
        drawProjectList();
      } else if (selectedSubIndex == 1) {
        appState = STATE_PROJECT_SUGGEST;
        suggestNoSpace = false;
        generateNewSuggestion();
        drawProjectSuggest();
      } else if (selectedSubIndex == 2) {
        appState = STATE_QUICK_SHOTS_LIST;
        quickShotSelection = 0;
        quickShotScroll = 0;
        drawQuickShotsList();
      } else if (selectedSubIndex == 3) {
        appState = STATE_GEAR_CHECKLIST;
        gearSelection = 0;
        gearScroll = 0;
        drawGearChecklist();
      } else {
        appState = STATE_FEATURE_PLACEHOLDER;
        drawFeaturePlaceholder();
      }
    } else if (currentMainMenuIndex == 1) {
      // Shooting Tools
      if (selectedSubIndex == 0) {
        appState = STATE_REMOTE_SHUTTER;
        drawRemoteShutter();
      } else if (selectedSubIndex == 1) {
        intervalRunning = false;
        intervalJustEntered = true;
        appState = STATE_INTERVAL_TIMER;
        drawIntervalTimer();
      } else if (selectedSubIndex == 2) {
        appState = STATE_SCENES_LIST;
        selectedSceneIndex = 0;
        drawScenesList();
      } else if (selectedSubIndex == 3) {
        exposureSelectedField = EXP_FIELD_BRIGHTNESS;
        exposureLockedField = -1;
        exposureEditing = false;
        updateExposureAfterChange(EXP_FIELD_ISO);
        appState = STATE_EXPOSURE_HELPER;
        drawExposureHelper();
      } else {
        appState = STATE_FEATURE_PLACEHOLDER;
        drawFeaturePlaceholder();
      }
    } else if (currentMainMenuIndex == 2) {
      // Timing & Sync
      if (selectedSubIndex == 0) {
        // Darkroom Timer
        darkDev.totalSeconds = 0;
        darkDev.remainingSeconds = 0;
        darkDev.agitationSeconds = 0;
        darkDev.running = false;
        darkDev.finished = false;
        darkDev.lastTickMillis = 0;
        darkDev.nextAgitationMillis = 0;

        darkFix.totalSeconds = 0;
        darkFix.remainingSeconds = 0;
        darkFix.agitationSeconds = 0;
        darkFix.running = false;
        darkFix.finished = false;
        darkFix.lastTickMillis = 0;
        darkFix.nextAgitationMillis = 0;

        darkroomSelection = 0;
        darkroomEditing = false;
        darkroomEditingField = 0;
        darkroomEditCount = 0;
        darkroomEditDigits[0] = '\0';

        appState = STATE_DARKROOM_TIMER;
        drawDarkroomTimer();
      } else if (selectedSubIndex == 1) {
        // Clapper
        clapperNumClaps = 1;
        clapperRunning = false;
        clapperCurrentClap = 0;
        clapperPhase = CLAP_PHASE_IDLE;
        clapperPhaseStartMillis = 0;
        strcpy(clapperLastTimeStr, "00:00:00");
        appState = STATE_CLAPPER;
        drawClapperIdle();
      } else {
        appState = STATE_FEATURE_PLACEHOLDER;
        drawFeaturePlaceholder();
      }
    } else if (currentMainMenuIndex == 3) {
      // Notes & Logs
      if (selectedSubIndex == 0) {
        // Text Notes
        appState = STATE_TEXT_NOTES_LIST;
        selectedNoteIndex = 0;
        noteScroll = 0;
        drawTextNotesList();
      } else if (selectedSubIndex == 1) {
        // Audio Notes
        appState = STATE_AUDIO_NOTES;
        drawAudioNotes();
      } else if (selectedSubIndex == 2) {
        // Roll / Take Tracker
        appState = STATE_ROLL_TRACKER;
        rollTrackerSelection = 0;
        drawRollTracker();
      } else if (selectedSubIndex == 3) {
        // Backup Log
        appState = STATE_BACKUP_LOG_LIST;
        backupSelectedIndex = 0;
        backupEditSelection = 0;
        editingBackupIndex = -1;
        drawBackupLogList();
      } else {
        appState = STATE_FEATURE_PLACEHOLDER;
        drawFeaturePlaceholder();
      }
    } else if (currentMainMenuIndex == 4) {
      // Settings
      if (selectedSubIndex == 0) {
        // Set Date & Time
        loadCurrentDateTimeIntoFields();
        appState = STATE_SET_DATETIME;
        drawSetDateTime();
      } else if (selectedSubIndex == 1) {
        // Reset SD Card
        resetSdSelection = 1;  // default to "No"
        appState = STATE_RESET_SD_CONFIRM;
        drawResetSdConfirm();
      } else if (selectedSubIndex == 2) {
        // Deep Sleep (full power off)
        enterDeepSleep();
      } else if (selectedSubIndex == 3) {
        // About
        aboutPage = 0;
        appState = STATE_ABOUT;
        drawAboutScreen();
      } else {
        appState = STATE_FEATURE_PLACEHOLDER;
        drawFeaturePlaceholder();
      }
    }


    else {
      // Utilities or unknown -> placeholder for now
      appState = STATE_FEATURE_PLACEHOLDER;
      drawFeaturePlaceholder();
    }
  }
}

static void handleSoftSleepInput() {
  // Look at the current keyboard state
  auto ks = M5Cardputer.Keyboard.keysState();
  bool anyKeyDown = !ks.word.empty();

  bool keyAct = M5Cardputer.Keyboard.isChange();
  bool btn = M5Cardputer.BtnA.wasPressed();

  // When we *first* enter soft sleep, we want to ignore:
  // - The keypress that triggered it (Opt + `), and
  // - The release of that combo.
  //
  // So we stay in this "just entered" phase until there are
  // no keys held down at all once.
  if (softSleepJustEntered) {
    if (!anyKeyDown) {
      // All keys released at least once; next press can wake us.
      softSleepJustEntered = false;
    }
    return;
  }

  // After that, we only want to wake on an actual press:
  // - There must be some *new* activity (keyAct or BtnA),
  // - And there must be either:
  //   - At least one key currently down, or
  //   - BtnA pressed.
  //
  // That way we don't wake on pure "nothing changed" frames
  // or a release-only event.
  if (!keyAct && !btn) return;
  if (!anyKeyDown && !btn) return;

  // Wake back to the previous state
  appState = softSleepReturnState;
  M5Cardputer.Display.setBrightness(normalBrightness);

  // Redraw the screen for the state we’re returning to
  switch (appState) {
    case STATE_SPLASH:
      drawSplash();
      break;

    case STATE_MAIN_MENU:
      drawMainMenu();
      break;

    case STATE_SUB_MENU:
      drawSubMenu();
      break;

    case STATE_PROJECT_LIST:
      drawProjectList();
      break;

    case STATE_PROJECT_EDIT:
      drawProjectEdit();
      break;

    case STATE_TEXT_INPUT:
      drawTextInput();
      break;

    case STATE_SHOTS_LIST:
      drawShotsList();
      break;

    case STATE_QUICK_SHOTS_LIST:
      drawQuickShotsList();
      break;

    case STATE_GEAR_CHECKLIST:
      drawGearChecklist();
      break;

    case STATE_PROJECT_SUGGEST:
      drawProjectSuggest();
      break;

    case STATE_REMOTE_SHUTTER:
      drawRemoteShutter();
      break;

    case STATE_INTERVAL_TIMER:
      drawIntervalTimer();
      break;

    case STATE_EXPOSURE_HELPER:
      drawExposureHelper();
      break;

    case STATE_DARKROOM_TIMER:
      drawDarkroomTimer();
      break;

    case STATE_CLAPPER:
      drawClapperIdle();
      break;

    case STATE_TEXT_NOTES_LIST:
      drawTextNotesList();
      break;

    case STATE_TEXT_NOTE_VIEW:
      drawTextNoteView();
      break;

    case STATE_AUDIO_NOTES:
      drawAudioNotes();
      break;

    case STATE_ROLL_TRACKER:
      drawRollTracker();
      break;

    case STATE_BACKUP_LOG_LIST:
      drawBackupLogList();
      break;

    case STATE_BACKUP_LOG_EDIT:
      drawBackupLogEdit();
      break;

    case STATE_SET_DATETIME:
      drawSetDateTime();
      break;

    case STATE_RESET_SD_CONFIRM:
      drawResetSdConfirm();
      break;

    case STATE_FONT_SIZE:
      drawFontSizeScreen();
      break;

    case STATE_ABOUT:
      drawAboutScreen();
      break;

    case STATE_SCENES_LIST:
      drawScenesList();
      break;

    case STATE_SCENE_EDIT:
      drawSceneEdit();
      break;

    case STATE_SCENE_SETTINGS_LIST:
      drawSceneSettingsList();
      break;

    case STATE_SCENE_SETTING_EDIT:
      drawSceneSettingEdit();
      break;

    case STATE_SOFT_SLEEP:
      // Shouldn't happen, but avoid recursion
      drawSoftSleepScreen();
      break;
  }
}


static void handleFeaturePlaceholderInput() {
  bool keyAct = M5Cardputer.Keyboard.isChange();
  bool btn = M5Cardputer.BtnA.wasPressed();
  if (!keyAct && !btn) return;

  auto ks = M5Cardputer.Keyboard.keysState();
  bool goBack = false;

  for (auto c : ks.word)
    if (isBackChar(c)) goBack = true;
  if (ks.del) goBack = true;

  if (goBack || ks.enter || btn) {
    appState = STATE_SUB_MENU;
    drawSubMenu();
  }
}

static void handleAboutInput() {
  bool keyAct = M5Cardputer.Keyboard.isChange();
  bool btn = M5Cardputer.BtnA.wasPressed();
  if (!keyAct && !btn) return;

  auto ks = M5Cardputer.Keyboard.keysState();

  bool moved = false;
  bool goBack = false;

  for (auto c : ks.word) {
    if (isUpChar(c)) {
      aboutPage--;
      if (aboutPage < 0) aboutPage = ABOUT_PAGE_COUNT - 1;
      moved = true;
    } else if (isDownChar(c)) {
      aboutPage++;
      if (aboutPage >= ABOUT_PAGE_COUNT) aboutPage = 0;
      moved = true;
    } else if (isBackChar(c)) {
      goBack = true;
    }
  }

  if (ks.del) goBack = true;
  if (ks.enter) goBack = true;
  if (btn) goBack = true;

  if (goBack) {
    appState = STATE_SUB_MENU;
    drawSubMenu();
    return;
  }

  if (moved) {
    drawAboutScreen();
  }
}

// ----- Project Planner input -----

static void handleProjectListInput() {
  bool keyAct = M5Cardputer.Keyboard.isChange();
  bool btn = M5Cardputer.BtnA.wasPressed();
  if (!keyAct && !btn) return;

  auto ks = M5Cardputer.Keyboard.keysState();
  int itemCount = getProjectListItemCount();

  bool moved = false;
  bool goBack = false;
  bool goForward = false;

  for (auto c : ks.word) {
    if (isUpChar(c)) {
      selectedProjectIndex--;
      if (selectedProjectIndex < 0) selectedProjectIndex = itemCount - 1;
      moved = true;
    } else if (isDownChar(c)) {
      selectedProjectIndex++;
      if (selectedProjectIndex >= itemCount) selectedProjectIndex = 0;
      moved = true;
    } else if (isBackChar(c)) {
      goBack = true;
    } else if (isForwardChar(c)) {
      goForward = true;
    }
  }

  if (ks.del) goBack = true;

  if (goBack) {
    currentMainMenuIndex = 0;
    selectedSubIndex = 0;
    appState = STATE_SUB_MENU;
    drawSubMenu();
    return;
  }

  if (moved) drawProjectList();

  if (goForward || ks.enter || btn) {
    if (itemCount == 0) {
      if (projectCount < MAX_PROJECTS) {
        Project& p = projects[projectCount];
        memset(&p, 0, sizeof(Project));
        p.used = true;
        editingProjectIndex = projectCount;
        projectCount++;
        projectEditSelection = 0;
        appState = STATE_PROJECT_EDIT;
        drawProjectEdit();
      }
      return;
    }

    if (selectedProjectIndex < projectCount) {
      editingProjectIndex = selectedProjectIndex;
      projectEditSelection = 0;
      appState = STATE_PROJECT_EDIT;
      drawProjectEdit();
    } else {
      if (projectCount < MAX_PROJECTS) {
        Project& p = projects[projectCount];
        memset(&p, 0, sizeof(Project));
        p.used = true;
        editingProjectIndex = projectCount;
        projectCount++;
        projectEditSelection = 0;
        appState = STATE_PROJECT_EDIT;
        drawProjectEdit();
      }
    }
  }
}

static void handleProjectEditInput() {
  bool keyAct = M5Cardputer.Keyboard.isChange();
  bool btn = M5Cardputer.BtnA.wasPressed();
  if (!keyAct && !btn) return;

  auto ks = M5Cardputer.Keyboard.keysState();

  if (editingProjectIndex < 0 || editingProjectIndex >= projectCount) {
    appState = STATE_PROJECT_LIST;
    drawProjectList();
    return;
  }

  Project& p = projects[editingProjectIndex];
  const int ITEM_COUNT = 9;

  bool moved = false;
  bool goBack = false;
  bool goForward = false;

  for (auto c : ks.word) {
    if (isUpChar(c)) {
      projectEditSelection--;
      if (projectEditSelection < 0) projectEditSelection = ITEM_COUNT - 1;
      moved = true;
    } else if (isDownChar(c)) {
      projectEditSelection++;
      if (projectEditSelection >= ITEM_COUNT) projectEditSelection = 0;
      moved = true;
    } else if (isBackChar(c)) {
      goBack = true;
    } else if (isForwardChar(c)) {
      goForward = true;
    }
  }

  if (ks.del) goBack = true;

  if (goBack) {
    appState = STATE_PROJECT_LIST;
    drawProjectList();
    return;
  }

  if (moved) drawProjectEdit();

  if (goForward || ks.enter || btn) {
    switch (projectEditSelection) {
      case 0:
        beginTextEdit("Name", p.name, MAX_NAME_LEN, STATE_PROJECT_EDIT);
        return;
      case 1:
        beginTextEdit("Location", p.location, MAX_LOCATION_LEN, STATE_PROJECT_EDIT);
        return;
      case 2:
        beginTextEdit("Subject", p.subject, MAX_SUBJECT_LEN, STATE_PROJECT_EDIT);
        return;
      case 3:
        beginTextEdit("Style", p.style, MAX_STYLE_LEN, STATE_PROJECT_EDIT);
        return;
      case 4:
        beginTextEdit("Purpose", p.purpose, MAX_PURPOSE_LEN, STATE_PROJECT_EDIT);
        return;
      case 5:
        selectedShotIndex = 0;
        appState = STATE_SHOTS_LIST;
        drawShotsList();
        return;
      case 6:
        saveProjects();
        appState = STATE_PROJECT_LIST;
        drawProjectList();
        return;
      case 7:
        deleteProjectAt(editingProjectIndex);
        appState = STATE_PROJECT_LIST;
        selectedProjectIndex = 0;
        drawProjectList();
        return;
      case 8:
      default:
        appState = STATE_PROJECT_LIST;
        drawProjectList();
        return;
    }
  }
}

static void handleTextInput() {
  bool keyAct = M5Cardputer.Keyboard.isChange();
  bool btn = M5Cardputer.BtnA.wasPressed();
  if (!keyAct && !btn) return;

  auto ks = M5Cardputer.Keyboard.keysState();
  bool redraw = false;
  bool done = false;

  for (auto c : ks.word) {
    if (c >= 32 && c <= 126) {
      if (currentEditLength < currentEditMaxLen - 1) {
        currentEditBuffer[currentEditLength++] = c;
        currentEditBuffer[currentEditLength] = '\0';
        redraw = true;
      }
    }
  }

  if (ks.del) {
    if (currentEditLength > 0) {
      currentEditLength--;
      currentEditBuffer[currentEditLength] = '\0';
      redraw = true;
    }
  }

  if (ks.enter || btn) done = true;

  if (done) {
    appState = textReturnState;
    switch (textReturnState) {
      case STATE_PROJECT_EDIT: drawProjectEdit(); break;
      case STATE_SHOTS_LIST: drawShotsList(); break;
      case STATE_QUICK_SHOTS_LIST: drawQuickShotsList(); break;
      case STATE_GEAR_CHECKLIST: drawGearChecklist(); break;
      case STATE_SCENE_EDIT: drawSceneEdit(); break;
      case STATE_SCENE_SETTING_EDIT: drawSceneSettingEdit(); break;
      case STATE_ROLL_TRACKER: drawRollTracker(); break;
      case STATE_SCENES_LIST: drawScenesList(); break;
      case STATE_BACKUP_LOG_EDIT: drawBackupLogEdit(); break;
      case STATE_TEXT_NOTE_VIEW:
        {
          if (editingNoteIndex >= 0 && editingNoteIndex < noteCount) {
            TextNote& n = textNotes[editingNoteIndex];
            if (n.time[0] == '\0') {
              formatCurrentTimestamp(n.time, NOTE_TIME_MAX);
            }
            saveTextNotes();
            currentNoteViewIndex = editingNoteIndex;
            noteViewSelection = 0;
            drawTextNoteView();
          } else {
            appState = STATE_TEXT_NOTES_LIST;
            drawTextNotesList();
          }
          break;
        }
      default:
        appState = STATE_PROJECT_LIST;
        drawProjectList();
        break;
    }
    return;
  }

  if (redraw) drawTextInput();
}

static void handleShotsListInput() {
  bool keyAct = M5Cardputer.Keyboard.isChange();
  bool btn = M5Cardputer.BtnA.wasPressed();
  if (!keyAct && !btn) return;

  auto ks = M5Cardputer.Keyboard.keysState();

  if (editingProjectIndex < 0 || editingProjectIndex >= projectCount) {
    appState = STATE_PROJECT_EDIT;
    drawProjectEdit();
    return;
  }

  Project& p = projects[editingProjectIndex];

  bool moved = false;
  bool goBack = false;
  bool toggle = false;
  bool rename = false;

  for (auto c : ks.word) {
    if (isUpChar(c)) {
      selectedShotIndex--;
      if (selectedShotIndex < 0) selectedShotIndex = MAX_SHOTS - 1;
      moved = true;
    } else if (isDownChar(c)) {
      selectedShotIndex++;
      if (selectedShotIndex >= MAX_SHOTS) selectedShotIndex = MAX_SHOTS - 1;
      moved = true;
    } else if (isBackChar(c)) {
      goBack = true;
    } else if (isForwardChar(c)) {
      toggle = true;
    } else if (c == ' ') {
      rename = true;
    }
  }

  if (ks.del) goBack = true;

  if (goBack) {
    appState = STATE_PROJECT_EDIT;
    drawProjectEdit();
    return;
  }

  if (rename) {
    if (selectedShotIndex < 0) selectedShotIndex = 0;
    if (selectedShotIndex >= MAX_SHOTS) selectedShotIndex = MAX_SHOTS - 1;
    beginTextEdit("Shot", p.shots[selectedShotIndex].label, MAX_SHOT_LABEL_LEN, STATE_SHOTS_LIST);
    return;
  }

  if (toggle || ks.enter || btn) {
    if (selectedShotIndex < 0) selectedShotIndex = 0;
    if (selectedShotIndex >= MAX_SHOTS) selectedShotIndex = MAX_SHOTS - 1;
    p.shots[selectedShotIndex].done = !p.shots[selectedShotIndex].done;
    drawShotsList();
    return;
  }

  if (moved) drawShotsList();
}

static void handleQuickShotsListInput() {
  bool keyAct = M5Cardputer.Keyboard.isChange();
  bool btn = M5Cardputer.BtnA.wasPressed();
  if (!keyAct && !btn) return;

  auto ks = M5Cardputer.Keyboard.keysState();
  const int TOTAL_ITEMS = QUICK_SHOTS_COUNT + 2;

  bool moved = false;
  bool goBack = false;
  bool activate = false;
  bool rename = false;

  for (auto c : ks.word) {
    if (isUpChar(c)) {
      quickShotSelection--;
      if (quickShotSelection < 0) quickShotSelection = TOTAL_ITEMS - 1;
      moved = true;
    } else if (isDownChar(c)) {
      quickShotSelection++;
      if (quickShotSelection >= TOTAL_ITEMS) quickShotSelection = 0;
      moved = true;
    } else if (isBackChar(c)) {
      goBack = true;
    } else if (isForwardChar(c)) {
      activate = true;
    } else if (c == ' ') {
      rename = true;
    }
  }

  if (ks.del) goBack = true;

  if (goBack) {
    currentMainMenuIndex = 0;
    selectedSubIndex = 2;
    appState = STATE_SUB_MENU;
    drawSubMenu();
    return;
  }

  if (moved) drawQuickShotsList();

  if (rename && quickShotSelection < QUICK_SHOTS_COUNT) {
    beginTextEdit("Quick Shot", quickShots[quickShotSelection].label, MAX_SHOT_LABEL_LEN, STATE_QUICK_SHOTS_LIST);
    return;
  }

  if (ks.enter || btn) activate = true;

  if (activate) {
    if (quickShotSelection < QUICK_SHOTS_COUNT) {
      quickShots[quickShotSelection].done = !quickShots[quickShotSelection].done;
      drawQuickShotsList();
    } else if (quickShotSelection == QUICK_SHOTS_COUNT) {
      saveQuickShots();
      drawQuickShotsList();
    } else {
      resetQuickShotsToDefaults();
      saveQuickShots();
      drawQuickShotsList();
    }
  }
}

static void handleGearChecklistInput() {
  bool keyAct = M5Cardputer.Keyboard.isChange();
  bool btn = M5Cardputer.BtnA.wasPressed();
  if (!keyAct && !btn) return;

  auto ks = M5Cardputer.Keyboard.keysState();
  const int TOTAL_ITEMS = GEAR_COUNT + 2;

  bool moved = false;
  bool goBack = false;
  bool activate = false;
  bool rename = false;

  for (auto c : ks.word) {
    if (isUpChar(c)) {
      gearSelection--;
      if (gearSelection < 0) gearSelection = TOTAL_ITEMS - 1;
      moved = true;
    } else if (isDownChar(c)) {
      gearSelection++;
      if (gearSelection >= TOTAL_ITEMS) gearSelection = 0;
      moved = true;
    } else if (isBackChar(c)) {
      goBack = true;
    } else if (isForwardChar(c)) {
      activate = true;
    } else if (c == ' ') {
      rename = true;
    }
  }

  if (ks.del) goBack = true;

  if (goBack) {
    currentMainMenuIndex = 0;
    selectedSubIndex = 3;
    appState = STATE_SUB_MENU;
    drawSubMenu();
    return;
  }

  if (moved) drawGearChecklist();

  if (rename && gearSelection < GEAR_COUNT) {
    beginTextEdit("Gear", gearItems[gearSelection].label, MAX_SHOT_LABEL_LEN, STATE_GEAR_CHECKLIST);
    return;
  }

  if (ks.enter || btn) activate = true;

  if (activate) {
    if (gearSelection < GEAR_COUNT) {
      gearItems[gearSelection].done = !gearItems[gearSelection].done;
      drawGearChecklist();
    } else if (gearSelection == GEAR_COUNT) {
      saveGear();
      drawGearChecklist();
    } else {
      resetGearToDefaults();
      saveGear();
      drawGearChecklist();
    }
  }
}

static void handleProjectSuggestInput() {
  bool keyAct = M5Cardputer.Keyboard.isChange();
  bool btn = M5Cardputer.BtnA.wasPressed();
  if (!keyAct && !btn) return;

  auto ks = M5Cardputer.Keyboard.keysState();

  bool goBack = false;
  bool regen = false;
  bool save = false;

  for (auto c : ks.word) {
    if (isBackChar(c)) {
      goBack = true;
    } else if (c == ' ') {
      regen = true;
    } else if (isForwardChar(c)) {
      save = true;
    }
  }

  if (ks.del) goBack = true;
  if (ks.enter || btn) save = true;

  if (goBack) {
    currentMainMenuIndex = 0;
    selectedSubIndex = 1;
    appState = STATE_SUB_MENU;
    drawSubMenu();
    return;
  }

  if (regen) {
    generateNewSuggestion();
    suggestNoSpace = false;
    drawProjectSuggest();
    return;
  }

  if (save) {
    int idx = saveSuggestionAsProject();
    if (idx >= 0) {
      editingProjectIndex = idx;
      projectEditSelection = 0;
      appState = STATE_PROJECT_EDIT;
      drawProjectEdit();
    } else {
      drawProjectSuggest();
    }
  }
}

// ----- Remote Shutter input -----

static void handleRemoteShutterInput() {
  bool keyAct = M5Cardputer.Keyboard.isChange();
  bool btn = M5Cardputer.BtnA.wasPressed();
  if (!keyAct && !btn) return;

  auto ks = M5Cardputer.Keyboard.keysState();

  bool goBack = false;
  bool trigger = false;

  for (auto c : ks.word) {
    if (isBackChar(c)) {
      goBack = true;
    } else if (c == ' ' || isForwardChar(c)) {
      trigger = true;
    }
  }

  if (ks.del) goBack = true;
  if (ks.enter || btn) trigger = true;

  if (goBack) {
    currentMainMenuIndex = 1;
    selectedSubIndex = 0;
    appState = STATE_SUB_MENU;
    drawSubMenu();
    return;
  }

  if (trigger) {
    triggerRemoteShutter();
    drawRemoteShutter();
  }
}

// ----- Interval Timer input -----

static void handleIntervalTimerInput() {
  bool keyAct = M5Cardputer.Keyboard.isChange();
  bool btn = M5Cardputer.BtnA.wasPressed();
  auto ks = M5Cardputer.Keyboard.keysState();

  bool goBack = false;
  bool changed = false;
  bool toggle = false;

  if (intervalJustEntered) {
    if (keyAct || btn || ks.del) {
      intervalJustEntered = false;
    }
    return;
  }

  if (!keyAct && !btn && !ks.del) return;

  for (auto c : ks.word) {
    if (isBackChar(c)) {
      goBack = true;
    } else if (isUpChar(c)) {
      adjustInterval(true);
      changed = true;
    } else if (isDownChar(c)) {
      adjustInterval(false);
      changed = true;
    } else if (c == ' ') {
      toggle = true;
    } else if (isForwardChar(c)) {
      toggle = true;
    }
  }

  if (ks.del) goBack = true;
  if (ks.enter || btn) toggle = true;

  if (goBack) {
    intervalRunning = false;
    intervalJustEntered = false;
    currentMainMenuIndex = 1;
    selectedSubIndex = 1;
    appState = STATE_SUB_MENU;
    drawSubMenu();
    return;
  }

  if (toggle) {
    intervalRunning = !intervalRunning;
    lastIntervalMillis = millis();
    drawIntervalTimer();
    return;
  }

  if (changed) {
    drawIntervalTimer();
  }
}

// ----- Photography Exposure Helper input -----

static void handleExposureHelperInput() {
  bool keyAct = M5Cardputer.Keyboard.isChange();
  bool btn = M5Cardputer.BtnA.wasPressed();
  auto ks = M5Cardputer.Keyboard.keysState();

  if (exposureEditing) {
    if (!keyAct && !btn && !ks.del) return;

    bool confirm = false;
    bool changed = false;

    for (auto c : ks.word) {
      if ((c >= '0' && c <= '9') || c == '.') {
        if (exposureEditLength < (int)sizeof(exposureEditBuffer) - 1) {
          exposureEditBuffer[exposureEditLength++] = c;
          exposureEditBuffer[exposureEditLength] = '\0';
          changed = true;
        }
      } else if (c == ' ') {
        confirm = true;
      }
    }

    if (ks.del) {
      if (exposureEditLength > 0) {
        exposureEditLength--;
        exposureEditBuffer[exposureEditLength] = '\0';
        changed = true;
      }
    }

    if (ks.enter || btn) confirm = true;

    if (confirm) {
      if (exposureEditLength > 0) {
        float v = atof(exposureEditBuffer);
        if (v > 0.0f) {
          if (exposureSelectedField == EXP_FIELD_ISO) {
            exposureISO = v;
            clampExposureValues();
            updateExposureAfterChange(EXP_FIELD_ISO);
          } else if (exposureSelectedField == EXP_FIELD_APERTURE) {
            exposureAperture = v;
            clampExposureValues();
            updateExposureAfterChange(EXP_FIELD_APERTURE);
          } else if (exposureSelectedField == EXP_FIELD_SHUTTER) {
            float t = 1.0f / v;
            exposureShutter = t;
            clampExposureValues();
            updateExposureAfterChange(EXP_FIELD_SHUTTER);
          }
        }
      }
      exposureEditing = false;
      exposureEditLength = 0;
      exposureEditBuffer[0] = '\0';
      drawExposureHelper();
      return;
    }

    if (changed) {
      drawExposureHelper();
    }

    return;
  }

  if (!keyAct && !btn && !ks.del) return;

  bool moved = false;
  bool goBack = false;
  bool doLock = false;
  bool doEdit = false;
  bool actBackRow = false;
  bool changeBrightness = false;

  for (auto c : ks.word) {
    if (isUpChar(c)) {
      exposureSelectedField--;
      if (exposureSelectedField < 0) exposureSelectedField = EXP_FIELD_COUNT - 1;
      moved = true;
    } else if (isDownChar(c)) {
      exposureSelectedField++;
      if (exposureSelectedField >= EXP_FIELD_COUNT) exposureSelectedField = 0;
      moved = true;
    } else if (isBackChar(c)) {
      goBack = true;
    } else if (isForwardChar(c)) {
      if (exposureSelectedField == EXP_FIELD_BRIGHTNESS) {
        changeBrightness = true;
      } else if (exposureSelectedField == EXP_FIELD_BACK) {
        actBackRow = true;
      } else {
        doLock = true;
      }
    } else if (c == ' ') {
      if (exposureSelectedField == EXP_FIELD_ISO || exposureSelectedField == EXP_FIELD_APERTURE || exposureSelectedField == EXP_FIELD_SHUTTER) {
        doEdit = true;
      } else if (exposureSelectedField == EXP_FIELD_BRIGHTNESS) {
        changeBrightness = true;
      } else if (exposureSelectedField == EXP_FIELD_BACK) {
        actBackRow = true;
      }
    }
  }

  if (ks.del) goBack = true;
  if (ks.enter || btn) {
    if (exposureSelectedField == EXP_FIELD_BRIGHTNESS) {
      changeBrightness = true;
    } else if (exposureSelectedField == EXP_FIELD_BACK) {
      actBackRow = true;
    } else {
      doLock = true;
    }
  }

  if (goBack || actBackRow) {
    currentMainMenuIndex = 1;
    selectedSubIndex = 3;
    appState = STATE_SUB_MENU;
    drawSubMenu();
    return;
  }

  if (moved) {
    drawExposureHelper();
    return;
  }

  if (changeBrightness && exposureSelectedField == EXP_FIELD_BRIGHTNESS) {
    exposureBrightnessIndex++;
    if (exposureBrightnessIndex > 3) exposureBrightnessIndex = 0;
    updateExposureAfterChange(EXP_FIELD_BRIGHTNESS);
    drawExposureHelper();
    return;
  }

  if (doLock && (exposureSelectedField == EXP_FIELD_ISO || exposureSelectedField == EXP_FIELD_APERTURE || exposureSelectedField == EXP_FIELD_SHUTTER)) {
    if (exposureLockedField == exposureSelectedField) {
      exposureLockedField = -1;
    } else {
      exposureLockedField = exposureSelectedField;
    }
    drawExposureHelper();
    return;
  }

  if (doEdit && (exposureSelectedField == EXP_FIELD_ISO || exposureSelectedField == EXP_FIELD_APERTURE || exposureSelectedField == EXP_FIELD_SHUTTER)) {
    exposureEditing = true;
    exposureEditLength = 0;
    exposureEditBuffer[0] = '\0';
    drawExposureHelper();
    return;
  }
}

// ----- Darkroom Timer input -----

static void handleDarkroomTimerInput() {
  bool keyAct = M5Cardputer.Keyboard.isChange();
  bool btn = M5Cardputer.BtnA.wasPressed();
  auto ks = M5Cardputer.Keyboard.keysState();

  if (darkroomEditing) {
    if (!keyAct && !btn && !ks.del) return;

    bool commit = false;
    bool changed = false;

    for (auto c : ks.word) {
      if (c >= '0' && c <= '9') {
        if (darkroomEditCount < 4) {
          darkroomEditDigits[darkroomEditCount++] = c;
          darkroomEditDigits[darkroomEditCount] = '\0';
          changed = true;
          if (darkroomEditCount == 4) commit = true;
        }
      }
    }

    if (ks.del) {
      if (darkroomEditCount > 0) {
        darkroomEditCount--;
        darkroomEditDigits[darkroomEditCount] = '\0';
        changed = true;
      }
    }

    if (ks.enter || btn) commit = true;

    if (commit && darkroomEditCount > 0) {
      uint32_t val = 0;
      for (int i = 0; i < darkroomEditCount; ++i) {
        val = val * 10 + (uint32_t)(darkroomEditDigits[i] - '0');
      }
      uint32_t m = val / 100;
      uint32_t s = val % 100;
      if (s > 59) s = 59;
      uint32_t total = m * 60 + s;

      if (darkroomEditingField == 0) {
        darkDev.totalSeconds = total;
        darkDev.remainingSeconds = total;
        darkDev.finished = false;
        darkDev.running = false;
      } else if (darkroomEditingField == 1) {
        darkDev.agitationSeconds = total;
      } else if (darkroomEditingField == 2) {
        darkFix.totalSeconds = total;
        darkFix.remainingSeconds = total;
        darkFix.finished = false;
        darkFix.running = false;
      } else if (darkroomEditingField == 3) {
        darkFix.agitationSeconds = total;
      }
    }

    if (commit) {
      darkroomEditing = false;
      darkroomEditCount = 0;
      darkroomEditDigits[0] = '\0';
      drawDarkroomTimer();
      return;
    }

    if (changed) {
      drawDarkroomTimer();
    }

    return;
  }

  if (!keyAct && !btn && !ks.del) return;

  bool moved = false;
  bool goBack = false;
  bool doEdit = false;
  bool toggle = false;

  for (auto c : ks.word) {
    if (isUpChar(c)) {
      darkroomSelection--;
      if (darkroomSelection < 0) darkroomSelection = 4;
      moved = true;
    } else if (isDownChar(c)) {
      darkroomSelection++;
      if (darkroomSelection > 4) darkroomSelection = 0;
      moved = true;
    } else if (isBackChar(c)) {
      goBack = true;
    } else if (c == ' ') {
      if (darkroomSelection >= 0 && darkroomSelection <= 3) {
        doEdit = true;
      }
    } else if (isForwardChar(c)) {
      if (darkroomSelection <= 3) toggle = true;
      else if (darkroomSelection == 4) goBack = true;
    }
  }

  if (ks.del) goBack = true;
  if (ks.enter || btn) {
    if (darkroomSelection <= 3) toggle = true;
    else if (darkroomSelection == 4) goBack = true;
  }

  if (goBack) {
    darkroomStopTimer(darkDev);
    darkroomStopTimer(darkFix);
    currentMainMenuIndex = 2;
    selectedSubIndex = 0;
    appState = STATE_SUB_MENU;
    drawSubMenu();
    return;
  }

  if (moved) {
    drawDarkroomTimer();
    return;
  }

  if (doEdit) {
    darkroomEditing = true;
    darkroomEditingField = darkroomSelection;
    darkroomEditCount = 0;
    darkroomEditDigits[0] = '\0';
    drawDarkroomTimer();
    return;
  }

  if (toggle) {
    if (darkroomSelection == 0 || darkroomSelection == 1) {
      if (darkDev.running) {
        darkroomStopTimer(darkDev);
      } else {
        darkroomStartTimer(darkDev);
      }
    } else if (darkroomSelection == 2 || darkroomSelection == 3) {
      if (darkFix.running) {
        darkroomStopTimer(darkFix);
      } else {
        darkroomStartTimer(darkFix);
      }
    }
    drawDarkroomTimer();
  }
}

// ----- Clapper input -----

static void handleClapperInput() {
  bool keyAct = M5Cardputer.Keyboard.isChange();
  bool btn = M5Cardputer.BtnA.wasPressed();
  auto ks = M5Cardputer.Keyboard.keysState();

  if (clapperRunning) {
    if (clapperPhase == CLAP_PHASE_DONE && (keyAct || btn || ks.del)) {
      clapperRunning = false;
      clapperPhase = CLAP_PHASE_IDLE;
      drawClapperIdle();
    }
    return;
  }

  if (!keyAct && !btn && !ks.del) return;

  bool moved = false;
  bool goBack = false;
  bool startClap = false;

  for (auto c : ks.word) {
    if (isUpChar(c)) {
      clapperNumClaps--;
      if (clapperNumClaps < 1) clapperNumClaps = 5;
      moved = true;
    } else if (isDownChar(c)) {
      clapperNumClaps++;
      if (clapperNumClaps > 5) clapperNumClaps = 1;
      moved = true;
    } else if (isBackChar(c)) {
      goBack = true;
    } else if (c == ' ' || isForwardChar(c)) {
      startClap = true;
    }
  }

  if (ks.del) goBack = true;
  if (ks.enter || btn) startClap = true;

  if (goBack) {
    currentMainMenuIndex = 2;
    selectedSubIndex = 1;
    appState = STATE_SUB_MENU;
    drawSubMenu();
    return;
  }

  if (moved) {
    drawClapperIdle();
  }

  if (startClap) {
    clapperRunning = true;
    clapperCurrentClap = 0;
    clapperPhase = CLAP_PHASE_BEEP;
    clapperPhaseStartMillis = millis();
    M5Cardputer.Speaker.tone(2000, 1000);
    auto gfx = &M5Cardputer.Display;
    gfx->fillScreen(0xF800);  // red screen
  }
}

// ----- Text Notes input -----

static void handleTextNotesListInput() {
  bool keyAct = M5Cardputer.Keyboard.isChange();
  bool btn = M5Cardputer.BtnA.wasPressed();
  if (!keyAct && !btn) return;

  auto ks = M5Cardputer.Keyboard.keysState();
  const int TOTAL_ITEMS = noteCount + 2;

  bool moved = false;
  bool goBack = false;
  bool select = false;
  bool newNote = false;

  for (auto c : ks.word) {
    if (isUpChar(c)) {
      selectedNoteIndex--;
      if (selectedNoteIndex < 0) selectedNoteIndex = TOTAL_ITEMS - 1;
      moved = true;
    } else if (isDownChar(c)) {
      selectedNoteIndex++;
      if (selectedNoteIndex >= TOTAL_ITEMS) selectedNoteIndex = 0;
      moved = true;
    } else if (isBackChar(c)) {
      goBack = true;
    } else if (isForwardChar(c)) {
      select = true;
    } else if (c == ' ') {
      newNote = true;
    }
  }

  if (ks.del) goBack = true;
  if (ks.enter || btn) select = true;

  if (goBack) {
    currentMainMenuIndex = 3;
    selectedSubIndex = 0;
    appState = STATE_SUB_MENU;
    drawSubMenu();
    return;
  }

  if (moved) {
    drawTextNotesList();
  }

  if (newNote) {
    if (noteCount < MAX_NOTES) {
      editingNoteIndex = noteCount;
      TextNote& n = textNotes[editingNoteIndex];
      memset(&n, 0, sizeof(TextNote));
      n.used = true;
      n.text[0] = '\0';
      n.time[0] = '\0';
      noteCount++;
      beginTextEdit("Note", n.text, NOTE_TEXT_MAX, STATE_TEXT_NOTE_VIEW);
    }
    return;
  }

  if (select) {
    if (selectedNoteIndex < noteCount) {
      currentNoteViewIndex = selectedNoteIndex;
      noteViewSelection = 0;
      appState = STATE_TEXT_NOTE_VIEW;
      drawTextNoteView();
    } else if (selectedNoteIndex == noteCount) {
      if (noteCount < MAX_NOTES) {
        editingNoteIndex = noteCount;
        TextNote& n = textNotes[editingNoteIndex];
        memset(&n, 0, sizeof(TextNote));
        n.used = true;
        n.text[0] = '\0';
        n.time[0] = '\0';
        noteCount++;
        beginTextEdit("Note", n.text, NOTE_TEXT_MAX, STATE_TEXT_NOTE_VIEW);
      }
    } else {
      currentMainMenuIndex = 3;
      selectedSubIndex = 0;
      appState = STATE_SUB_MENU;
      drawSubMenu();
    }
  }
}

static void handleTextNoteViewInput() {
  bool keyAct = M5Cardputer.Keyboard.isChange();
  bool btn = M5Cardputer.BtnA.wasPressed();
  if (!keyAct && !btn) return;

  auto ks = M5Cardputer.Keyboard.keysState();

  if (currentNoteViewIndex < 0 || currentNoteViewIndex >= noteCount) {
    appState = STATE_TEXT_NOTES_LIST;
    drawTextNotesList();
    return;
  }

  bool moved = false;
  bool goBack = false;
  bool select = false;

  for (auto c : ks.word) {
    if (isUpChar(c)) {
      noteViewSelection--;
      if (noteViewSelection < 0) noteViewSelection = 2;
      moved = true;
    } else if (isDownChar(c)) {
      noteViewSelection++;
      if (noteViewSelection > 2) noteViewSelection = 0;
      moved = true;
    } else if (isBackChar(c)) {
      goBack = true;
    } else if (isForwardChar(c)) {
      select = true;
    }
  }

  if (ks.del) goBack = true;
  if (ks.enter || btn) select = true;

  if (goBack) {
    appState = STATE_TEXT_NOTES_LIST;
    drawTextNotesList();
    return;
  }

  if (moved) {
    drawTextNoteView();
    return;
  }

  if (select) {
    if (noteViewSelection == 0) {
      editingNoteIndex = currentNoteViewIndex;
      beginTextEdit("Note", textNotes[editingNoteIndex].text, NOTE_TEXT_MAX, STATE_TEXT_NOTE_VIEW);
    } else if (noteViewSelection == 1) {
      deleteNoteAt(currentNoteViewIndex);
      if (noteCount == 0) {
        appState = STATE_TEXT_NOTES_LIST;
        selectedNoteIndex = 0;
        noteScroll = 0;
        drawTextNotesList();
      } else {
        if (currentNoteViewIndex >= noteCount) currentNoteViewIndex = noteCount - 1;
        appState = STATE_TEXT_NOTES_LIST;
        selectedNoteIndex = currentNoteViewIndex;
        drawTextNotesList();
      }
    } else {
      appState = STATE_TEXT_NOTES_LIST;
      drawTextNotesList();
    }
  }
}

// ----- Audio Notes input -----

static void handleAudioNotesInput() {
  bool keyActivity = M5Cardputer.Keyboard.isChange();
  bool buttonPressed = M5Cardputer.BtnA.wasPressed();

  if (!keyActivity && !buttonPressed) {
    auto ks_idle = M5Cardputer.Keyboard.keysState();
    if (!ks_idle.del) return;
  }

  auto ks = M5Cardputer.Keyboard.keysState();

  bool moved = false;
  bool goBack = false;

  for (auto c : ks.word) {
    if (isUpChar(c)) {
      if (audioNoteCount > 0) {
        audioSelectedIndex--;
        if (audioSelectedIndex < 0) {
          audioSelectedIndex = audioNoteCount - 1;
        }
      }
      moved = true;
    } else if (isDownChar(c)) {
      if (audioNoteCount > 0) {
        audioSelectedIndex++;
        if (audioSelectedIndex >= audioNoteCount) {
          audioSelectedIndex = 0;
        }
      }
      moved = true;
    } else if (c == ' ') {
      recordAudioNoteFiveSeconds();
      moved = true;
    } else if (isForwardChar(c)) {
      if (audioNoteCount > 0) {
        deleteAudioNoteAt(audioSelectedIndex);
        moved = true;
      }
    } else if (c == 'b' || c == 'B') {
      deleteAllAudioNotes();
      moved = true;
    } else if (isBackChar(c)) {
      goBack = true;
    }
  }

  if (ks.enter) {
    if (audioNoteCount > 0) {
      deleteAudioNoteAt(audioSelectedIndex);
      moved = true;
    }
  }

  if (ks.del) {
    goBack = true;
  }

  if (buttonPressed) {
    goBack = true;
  }

  if (goBack) {
    appState = STATE_SUB_MENU;
    drawSubMenu();
    return;
  }

  if (moved) {
    drawAudioNotes();
  }
}

// ----- Scenes (Settings Checker) input -----

static void handleScenesListInput() {
  bool keyAct = M5Cardputer.Keyboard.isChange();
  bool btn = M5Cardputer.BtnA.wasPressed();
  if (!keyAct && !btn) return;

  auto ks = M5Cardputer.Keyboard.keysState();
  int itemCount = (sceneCount < MAX_SCENES) ? (sceneCount + 1) : sceneCount;

  bool moved = false;
  bool goBack = false;
  bool goForward = false;

  for (auto c : ks.word) {
    if (isUpChar(c)) {
      selectedSceneIndex--;
      if (selectedSceneIndex < 0 && itemCount > 0) selectedSceneIndex = itemCount - 1;
      moved = true;
    } else if (isDownChar(c)) {
      selectedSceneIndex++;
      if (selectedSceneIndex >= itemCount && itemCount > 0) selectedSceneIndex = 0;
      moved = true;
    } else if (isBackChar(c)) {
      goBack = true;
    } else if (isForwardChar(c)) {
      goForward = true;
    }
  }

  if (ks.del) goBack = true;

  if (goBack) {
    currentMainMenuIndex = 1;
    selectedSubIndex = 2;
    appState = STATE_SUB_MENU;
    drawSubMenu();
    return;
  }

  if (moved) drawScenesList();

  if (goForward || ks.enter || btn) {
    if (itemCount == 0) {
      if (sceneCount < MAX_SCENES) {
        Scene& s = scenes[0];
        memset(&s, 0, sizeof(Scene));
        s.used = true;
        s.settingCount = 0;
        sceneCount = 1;
        editingSceneIndex = 0;
        sceneEditSelection = 0;
        appState = STATE_SCENE_EDIT;
        drawSceneEdit();
      }
      return;
    }

    if (selectedSceneIndex < sceneCount) {
      editingSceneIndex = selectedSceneIndex;
      sceneEditSelection = 0;
      appState = STATE_SCENE_EDIT;
      drawSceneEdit();
    } else {
      if (sceneCount < MAX_SCENES) {
        Scene& s = scenes[sceneCount];
        memset(&s, 0, sizeof(Scene));
        s.used = true;
        s.settingCount = 0;
        editingSceneIndex = sceneCount;
        sceneCount++;
        sceneEditSelection = 0;
        appState = STATE_SCENE_EDIT;
        drawSceneEdit();
      }
    }
  }
}

static void handleSceneEditInput() {
  bool keyAct = M5Cardputer.Keyboard.isChange();
  bool btn = M5Cardputer.BtnA.wasPressed();
  if (!keyAct && !btn) return;

  auto ks = M5Cardputer.Keyboard.keysState();

  if (editingSceneIndex < 0 || editingSceneIndex >= sceneCount) {
    appState = STATE_SCENES_LIST;
    drawScenesList();
    return;
  }

  const int ITEM_COUNT = 6;

  bool moved = false;
  bool goBack = false;
  bool goForward = false;

  for (auto c : ks.word) {
    if (isUpChar(c)) {
      sceneEditSelection--;
      if (sceneEditSelection < 0) sceneEditSelection = ITEM_COUNT - 1;
      moved = true;
    } else if (isDownChar(c)) {
      sceneEditSelection++;
      if (sceneEditSelection >= ITEM_COUNT) sceneEditSelection = 0;
      moved = true;
    } else if (isBackChar(c)) {
      goBack = true;
    } else if (isForwardChar(c)) {
      goForward = true;
    }
  }

  if (ks.del) goBack = true;

  if (goBack) {
    appState = STATE_SCENES_LIST;
    drawScenesList();
    return;
  }

  if (moved) drawSceneEdit();

  if (goForward || ks.enter || btn) {
    Scene& s = scenes[editingSceneIndex];

    switch (sceneEditSelection) {
      case 0:
        beginTextEdit("Scene Name", s.name, MAX_SCENE_NAME_LEN, STATE_SCENE_EDIT);
        return;
      case 1:
        selectedSceneSettingIndex = 0;
        sceneSettingEditSelection = 0;
        appState = STATE_SCENE_SETTINGS_LIST;
        drawSceneSettingsList();
        return;
      case 2:
        if (sceneCount < MAX_SCENES) {
          int newIdx = sceneCount;
          scenes[newIdx] = s;
          scenes[newIdx].used = true;
          sceneCount++;
          editingSceneIndex = newIdx;
          saveScenes();
          drawSceneEdit();
        }
        return;
      case 3:
        saveScenes();
        appState = STATE_SCENES_LIST;
        drawScenesList();
        return;
      case 4:
        deleteSceneAt(editingSceneIndex);
        appState = STATE_SCENES_LIST;
        selectedSceneIndex = 0;
        drawScenesList();
        return;
      case 5:
      default:
        appState = STATE_SCENES_LIST;
        drawScenesList();
        return;
    }
  }
}

static void handleSceneSettingsListInput() {
  bool keyAct = M5Cardputer.Keyboard.isChange();
  bool btn = M5Cardputer.BtnA.wasPressed();
  if (!keyAct && !btn) return;

  auto ks = M5Cardputer.Keyboard.keysState();

  if (editingSceneIndex < 0 || editingSceneIndex >= sceneCount) {
    appState = STATE_SCENE_EDIT;
    drawSceneEdit();
    return;
  }

  Scene& s = scenes[editingSceneIndex];

  int count = s.settingCount;
  int itemCount = count;
  if (count < MAX_SCENE_SETTINGS) itemCount = count + 1;

  bool moved = false;
  bool goBack = false;
  bool goForward = false;

  for (auto c : ks.word) {
    if (isUpChar(c)) {
      selectedSceneSettingIndex--;
      if (selectedSceneSettingIndex < 0 && itemCount > 0)
        selectedSceneSettingIndex = itemCount - 1;
      moved = true;
    } else if (isDownChar(c)) {
      selectedSceneSettingIndex++;
      if (selectedSceneSettingIndex >= itemCount && itemCount > 0)
        selectedSceneSettingIndex = 0;
      moved = true;
    } else if (isBackChar(c)) {
      goBack = true;
    } else if (isForwardChar(c)) {
      goForward = true;
    }
  }

  if (ks.del) goBack = true;

  if (goBack) {
    appState = STATE_SCENE_EDIT;
    drawSceneEdit();
    return;
  }

  if (moved) drawSceneSettingsList();

  if (goForward || ks.enter || btn) {
    if (itemCount == 0) {
      if (s.settingCount < MAX_SCENE_SETTINGS) {
        SceneSetting& st = s.settings[0];
        memset(&st, 0, sizeof(SceneSetting));
        s.settingCount = 1;
        selectedSceneSettingIndex = 0;
        sceneSettingEditSelection = 0;
        appState = STATE_SCENE_SETTING_EDIT;
        drawSceneSettingEdit();
      }
      return;
    }

    if (selectedSceneSettingIndex < s.settingCount) {
      sceneSettingEditSelection = 0;
      appState = STATE_SCENE_SETTING_EDIT;
      drawSceneSettingEdit();
    } else {
      if (s.settingCount < MAX_SCENE_SETTINGS) {
        int idx = s.settingCount;
        SceneSetting& st = s.settings[idx];
        memset(&st, 0, sizeof(SceneSetting));
        s.settingCount++;
        selectedSceneSettingIndex = idx;
        sceneSettingEditSelection = 0;
        appState = STATE_SCENE_SETTING_EDIT;
        drawSceneSettingEdit();
      }
    }
  }
}

static void handleSceneSettingEditInput() {
  bool keyAct = M5Cardputer.Keyboard.isChange();
  bool btn = M5Cardputer.BtnA.wasPressed();
  if (!keyAct && !btn) return;

  auto ks = M5Cardputer.Keyboard.keysState();

  if (editingSceneIndex < 0 || editingSceneIndex >= sceneCount) {
    appState = STATE_SCENE_SETTINGS_LIST;
    drawSceneSettingsList();
    return;
  }

  Scene& s = scenes[editingSceneIndex];

  if (selectedSceneSettingIndex < 0 || selectedSceneSettingIndex >= s.settingCount) {
    appState = STATE_SCENE_SETTINGS_LIST;
    drawSceneSettingsList();
    return;
  }

  const int ITEM_COUNT = 5;

  bool moved = false;
  bool goBack = false;
  bool goForward = false;

  for (auto c : ks.word) {
    if (isUpChar(c)) {
      sceneSettingEditSelection--;
      if (sceneSettingEditSelection < 0) sceneSettingEditSelection = ITEM_COUNT - 1;
      moved = true;
    } else if (isDownChar(c)) {
      sceneSettingEditSelection++;
      if (sceneSettingEditSelection >= ITEM_COUNT) sceneSettingEditSelection = 0;
      moved = true;
    } else if (isBackChar(c)) {
      goBack = true;
    } else if (isForwardChar(c)) {
      goForward = true;
    }
  }

  if (ks.del) goBack = true;

  if (goBack) {
    appState = STATE_SCENE_SETTINGS_LIST;
    drawSceneSettingsList();
    return;
  }

  if (moved) drawSceneSettingEdit();

  if (goForward || ks.enter || btn) {
    SceneSetting& st = s.settings[selectedSceneSettingIndex];

    switch (sceneSettingEditSelection) {
      case 0:
        beginTextEdit("Setting Name", st.name, MAX_SETTING_NAME_LEN, STATE_SCENE_SETTING_EDIT);
        return;
      case 1:
        beginTextEdit("Setting Choice", st.value, MAX_SETTING_VALUE_LEN, STATE_SCENE_SETTING_EDIT);
        return;
      case 2:
        saveScenes();
        appState = STATE_SCENE_SETTINGS_LIST;
        drawSceneSettingsList();
        return;
      case 3:
        for (int i = selectedSceneSettingIndex; i < s.settingCount - 1; ++i) {
          s.settings[i] = s.settings[i + 1];
        }
        if (s.settingCount > 0) {
          memset(&s.settings[s.settingCount - 1], 0, sizeof(SceneSetting));
          s.settingCount--;
        }
        if (s.settingCount == 0) {
          selectedSceneSettingIndex = 0;
        } else {
          if (selectedSceneSettingIndex >= s.settingCount)
            selectedSceneSettingIndex = s.settingCount - 1;
        }
        saveScenes();
        appState = STATE_SCENE_SETTINGS_LIST;
        drawSceneSettingsList();
        return;
      case 4:
      default:
        appState = STATE_SCENE_SETTINGS_LIST;
        drawSceneSettingsList();
        return;
    }
  }
}

// ----- Roll / Take Tracker input -----

static void handleRollTrackerInput() {
  bool keyAct = M5Cardputer.Keyboard.isChange();
  bool btn = M5Cardputer.BtnA.wasPressed();
  if (!keyAct && !btn) return;

  auto ks = M5Cardputer.Keyboard.keysState();

  const int ITEM_COUNT = 6;

  bool moved = false;
  bool goBack = false;
  bool select = false;
  bool increment = false;

  for (auto c : ks.word) {
    if (isUpChar(c)) {
      rollTrackerSelection--;
      if (rollTrackerSelection < 0) rollTrackerSelection = ITEM_COUNT - 1;
      moved = true;
    } else if (isDownChar(c)) {
      rollTrackerSelection++;
      if (rollTrackerSelection >= ITEM_COUNT) rollTrackerSelection = 0;
      moved = true;
    } else if (isBackChar(c)) {
      goBack = true;
    } else if (isForwardChar(c)) {
      select = true;
    } else if (c == ' ') {
      // Space always advances the counter when not in text-edit mode
      increment = true;
    }
  }

  if (ks.del) goBack = true;
  if (ks.enter || btn) select = true;

  if (goBack) {
    // Return to Notes & Logs sub-menu, Roll / Take Tracker item
    currentMainMenuIndex = 3;
    selectedSubIndex = 2;
    appState = STATE_SUB_MENU;
    drawSubMenu();
    return;
  }

  if (increment) {
    rollTracker.shotsTaken++;
    if (rollTracker.shotsTaken < 0) rollTracker.shotsTaken = 0;  // paranoia
    saveRollTracker();
    drawRollTracker();
    return;
  }

  if (moved) {
    drawRollTracker();
  }

  if (select) {
    switch (rollTrackerSelection) {
      case 0:
        // Film type
        beginTextEdit("Film Type",
                      rollTracker.filmType,
                      sizeof(rollTracker.filmType),
                      STATE_ROLL_TRACKER);
        return;
      case 1:
        // ISO (free text, user can put whatever they like)
        beginTextEdit("ISO",
                      rollTracker.iso,
                      sizeof(rollTracker.iso),
                      STATE_ROLL_TRACKER);
        return;
      case 2:
        // Total shots (also free text: 24, 36, 72, "bulk", etc.)
        beginTextEdit("Total Shots",
                      rollTracker.totalShots,
                      sizeof(rollTracker.totalShots),
                      STATE_ROLL_TRACKER);
        return;
      case 3:
        // Shots taken row – no direct edit for now (Space increments)
        // We could allow manual override later if you like.
        break;
      case 4:
        // Reset counter
        rollTracker.shotsTaken = 0;
        saveRollTracker();
        drawRollTracker();
        return;
      case 5:
      default:
        currentMainMenuIndex = 3;
        selectedSubIndex = 2;
        appState = STATE_SUB_MENU;
        drawSubMenu();
        return;
    }
  }
}

// ----- Backup Log list input -----

static void handleBackupLogListInput() {
  bool keyAct = M5Cardputer.Keyboard.isChange();
  bool btn = M5Cardputer.BtnA.wasPressed();
  if (!keyAct && !btn) return;

  auto ks = M5Cardputer.Keyboard.keysState();
  int itemCount = getBackupListItemCount();

  bool moved = false;
  bool goBack = false;
  bool select = false;
  bool newEntry = false;

  for (auto c : ks.word) {
    if (isUpChar(c)) {
      backupSelectedIndex--;
      if (backupSelectedIndex < 0 && itemCount > 0)
        backupSelectedIndex = itemCount - 1;
      moved = true;
    } else if (isDownChar(c)) {
      backupSelectedIndex++;
      if (backupSelectedIndex >= itemCount && itemCount > 0)
        backupSelectedIndex = 0;
      moved = true;
    } else if (isBackChar(c)) {
      goBack = true;
    } else if (isForwardChar(c)) {
      select = true;
    } else if (c == ' ') {
      newEntry = true;
    }
  }

  if (ks.del) goBack = true;
  if (ks.enter || btn) select = true;

  if (goBack) {
    currentMainMenuIndex = 3;
    selectedSubIndex = 3;  // Backup Log entry in Notes & Logs
    appState = STATE_SUB_MENU;
    drawSubMenu();
    return;
  }

  if (moved) {
    drawBackupLogList();
  }

  // Space always means "new backup" (if there is room)
  if (newEntry && backupCount < MAX_BACKUP_ENTRIES) {
    editingBackupIndex = backupCount;
    BackupEntry& b = backupEntries[editingBackupIndex];
    memset(&b, 0, sizeof(BackupEntry));
    b.used = true;
    backupCount++;
    backupEditSelection = 0;
    appState = STATE_BACKUP_LOG_EDIT;
    drawBackupLogEdit();
    return;
  }

  if (select) {
    if (itemCount == 0) return;

    if (backupSelectedIndex < backupCount) {
      editingBackupIndex = backupSelectedIndex;
      backupEditSelection = 0;
      appState = STATE_BACKUP_LOG_EDIT;
      drawBackupLogEdit();
    } else {
      // [New Backup]
      if (backupCount < MAX_BACKUP_ENTRIES) {
        editingBackupIndex = backupCount;
        BackupEntry& b = backupEntries[editingBackupIndex];
        memset(&b, 0, sizeof(BackupEntry));
        b.used = true;
        backupCount++;
        backupEditSelection = 0;
        appState = STATE_BACKUP_LOG_EDIT;
        drawBackupLogEdit();
      }
    }
  }
}

static void handleFontSizeInput() {
  bool keyAct = M5Cardputer.Keyboard.isChange();
  bool btn = M5Cardputer.BtnA.wasPressed();
  if (!keyAct && !btn) return;

  auto ks = M5Cardputer.Keyboard.keysState();

  bool moved = false;
  bool confirm = false;
  bool goBack = false;

  for (auto c : ks.word) {
    if (isUpChar(c) || isDownChar(c)) {
      fontSizeSelection = (fontSizeSelection == 0) ? 1 : 0;
      moved = true;
    } else if (isForwardChar(c)) {
      confirm = true;
    } else if (isBackChar(c)) {
      goBack = true;
    }
  }

  if (ks.enter) confirm = true;
  if (ks.del) goBack = true;
  if (btn) confirm = true;

  if (goBack) {
    appState = STATE_SUB_MENU;
    drawSubMenu();
    return;
  }

  if (moved) {
    drawFontSizeScreen();
  }

  if (confirm) {
    uiFontSize = fontSizeSelection;

    // tiny beep
    M5Cardputer.Speaker.tone(2000, 80);
    delay(100);

    appState = STATE_SUB_MENU;
    drawSubMenu();
  }
}


// ----- Set Date & Time input -----

static void handleSetDateTimeInput() {
  bool keyAct = M5Cardputer.Keyboard.isChange();
  bool btn = M5Cardputer.BtnA.wasPressed();
  if (!keyAct && !btn) return;

  auto ks = M5Cardputer.Keyboard.keysState();

  bool movedField = false;
  bool changedValue = false;
  bool goBack = false;
  bool commit = false;

  for (auto c : ks.word) {
    if (isUpChar(c)) {
      dtSelectedField--;
      if (dtSelectedField < 0) dtSelectedField = DT_FIELD_COUNT - 1;
      movedField = true;
    } else if (isDownChar(c)) {
      dtSelectedField++;
      if (dtSelectedField >= DT_FIELD_COUNT) dtSelectedField = 0;
      movedField = true;
    } else if (isForwardChar(c)) {
      // Increment value
      switch (dtSelectedField) {
        case DT_FIELD_YEAR: dtYear++; break;
        case DT_FIELD_MONTH: dtMonth++; break;
        case DT_FIELD_DAY: dtDay++; break;
        case DT_FIELD_HOUR: dtHour++; break;
        case DT_FIELD_MINUTE: dtMinute++; break;
      }
      changedValue = true;
    } else if (isBackChar(c)) {
      // Decrement value
      switch (dtSelectedField) {
        case DT_FIELD_YEAR: dtYear--; break;
        case DT_FIELD_MONTH: dtMonth--; break;
        case DT_FIELD_DAY: dtDay--; break;
        case DT_FIELD_HOUR: dtHour--; break;
        case DT_FIELD_MINUTE: dtMinute--; break;
      }
      changedValue = true;
    }
  }

  if (ks.del) {
    goBack = true;
  }
  if (ks.enter || btn) {
    commit = true;
  }

  if (changedValue) {
    normaliseDateTimeFields();
  }

  if (goBack) {
    appState = STATE_SUB_MENU;
    drawSubMenu();
    return;
  }

  if (commit) {
    applyDateTimeFromFields();
    // Tiny confirm beep
    M5Cardputer.Speaker.tone(2000, 100);
    delay(120);
    appState = STATE_SUB_MENU;
    drawSubMenu();
    return;
  }

  if (movedField || changedValue) {
    drawSetDateTime();
  }
}

// ----- Reset SD Card confirm input -----

static void handleResetSdConfirmInput() {
  bool keyAct = M5Cardputer.Keyboard.isChange();
  bool btn = M5Cardputer.BtnA.wasPressed();
  if (!keyAct && !btn) return;

  auto ks = M5Cardputer.Keyboard.keysState();

  bool moved = false;
  bool confirm = false;
  bool goBack = false;

  for (auto c : ks.word) {
    if (isUpChar(c) || isDownChar(c)) {
      // Toggle between Yes (0) and No (1)
      resetSdSelection = (resetSdSelection == 0) ? 1 : 0;
      moved = true;
    } else if (isForwardChar(c)) {
      confirm = true;
    } else if (isBackChar(c)) {
      goBack = true;
    }
  }

  if (ks.enter) confirm = true;
  if (ks.del) goBack = true;
  if (btn) confirm = true;

  if (goBack) {
    appState = STATE_SUB_MENU;
    drawSubMenu();
    return;
  }

  if (moved) {
    drawResetSdConfirm();
  }

  if (confirm) {
    if (resetSdSelection == 1) {
      // "No" selected -> just go back
      appState = STATE_SUB_MENU;
      drawSubMenu();
      return;
    }

    // "Yes" selected -> perform the reset
    auto gfx = &M5Cardputer.Display;
    gfx->fillScreen(BLACK);
    gfx->setTextColor(WHITE, BLACK);
    gfx->setTextFont(2);
    gfx->setCursor(10, 10);
    gfx->print("Resetting...");
    gfx->setTextFont(1);
    gfx->setCursor(10, 30);
    gfx->print("Erasing SD card data");
    gfx->display();

    performFullSdReset();

    // Small confirm beep
    M5Cardputer.Speaker.tone(2000, 120);
    delay(150);

    appState = STATE_SUB_MENU;
    drawSubMenu();
  }
}

// ----- Backup Log edit input -----

static void handleBackupLogEditInput() {
  bool keyAct = M5Cardputer.Keyboard.isChange();
  bool btn = M5Cardputer.BtnA.wasPressed();
  if (!keyAct && !btn) return;

  auto ks = M5Cardputer.Keyboard.keysState();

  if (editingBackupIndex < 0 || editingBackupIndex >= backupCount) {
    appState = STATE_BACKUP_LOG_LIST;
    drawBackupLogList();
    return;
  }

  const int ITEM_COUNT = 6;

  bool moved = false;
  bool goBack = false;
  bool goForward = false;

  for (auto c : ks.word) {
    if (isUpChar(c)) {
      backupEditSelection--;
      if (backupEditSelection < 0) backupEditSelection = ITEM_COUNT - 1;
      moved = true;
    } else if (isDownChar(c)) {
      backupEditSelection++;
      if (backupEditSelection >= ITEM_COUNT) backupEditSelection = 0;
      moved = true;
    } else if (isBackChar(c)) {
      goBack = true;
    } else if (isForwardChar(c)) {
      goForward = true;
    }
  }

  if (ks.del) goBack = true;
  if (ks.enter || btn) goForward = true;

  if (goBack) {
    appState = STATE_BACKUP_LOG_LIST;
    drawBackupLogList();
    return;
  }

  if (moved) {
    drawBackupLogEdit();
    return;
  }

  if (goForward) {
    BackupEntry& b = backupEntries[editingBackupIndex];

    switch (backupEditSelection) {
      case 0:
        // Date
        beginTextEdit("Backup Date", b.date, MAX_BACKUP_DATE_LEN, STATE_BACKUP_LOG_EDIT);
        return;
      case 1:
        // Location
        beginTextEdit("Location", b.location, MAX_BACKUP_LOCATION_LEN, STATE_BACKUP_LOG_EDIT);
        return;
      case 2:
        // Notes
        beginTextEdit("Notes", b.notes, MAX_BACKUP_NOTES_LEN, STATE_BACKUP_LOG_EDIT);
        return;
      case 3:
        // Save
        saveBackupLog();
        appState = STATE_BACKUP_LOG_LIST;
        drawBackupLogList();
        return;
      case 4:
        // Delete backup
        deleteBackupEntryAt(editingBackupIndex);
        appState = STATE_BACKUP_LOG_LIST;
        backupSelectedIndex = 0;
        drawBackupLogList();
        return;
      case 5:
      default:
        // Back without explicit save
        appState = STATE_BACKUP_LOG_LIST;
        drawBackupLogList();
        return;
    }
  }
}

// ---------- Arduino setup & loop ----------

void setup() {
  auto cfg = M5.config();
  M5Cardputer.begin(cfg, true);

  M5Cardputer.Display.setTextWrap(false);
  normalBrightness = M5Cardputer.Display.getBrightness();

  randomSeed((uint32_t)micros());

  pinMode(REMOTE_SHUTTER_PIN, OUTPUT);
  digitalWrite(REMOTE_SHUTTER_PIN, LOW);

  initSD();
  loadSavedTimeFromSd();
  loadProjects();
  loadQuickShots();
  loadGear();
  loadScenes();
  loadTextNotes();
  loadRollTracker();
  loadBackupLog();


  clampExposureValues();
  computeShutterFromISOAndAperture();

  darkroomResetTimer(darkDev);
  darkroomResetTimer(darkFix);

  appState = STATE_SPLASH;
  drawSplash();
}

void loop() {
  M5Cardputer.update();

  M5Cardputer.Display.setTextSize(getFontScale());

  checkGlobalSleepShortcut();

  switch (appState) {
    case STATE_SPLASH:
      handleSplashInput();
      break;

    case STATE_MAIN_MENU:
      handleMainMenuInput();
      break;

    case STATE_SUB_MENU:
      handleSubMenuInput();
      break;

    case STATE_FEATURE_PLACEHOLDER:
      handleFeaturePlaceholderInput();
      break;

    // Projects
    case STATE_PROJECT_LIST:
      handleProjectListInput();
      break;

    case STATE_PROJECT_EDIT:
      handleProjectEditInput();
      break;

    case STATE_TEXT_INPUT:
      handleTextInput();
      break;

    case STATE_SHOTS_LIST:
      handleShotsListInput();
      break;

    case STATE_QUICK_SHOTS_LIST:
      handleQuickShotsListInput();
      break;

    case STATE_GEAR_CHECKLIST:
      handleGearChecklistInput();
      break;

    case STATE_PROJECT_SUGGEST:
      handleProjectSuggestInput();
      break;

    // Shooting tools
    case STATE_REMOTE_SHUTTER:
      handleRemoteShutterInput();
      break;

    case STATE_INTERVAL_TIMER:
      updateIntervalTimer();
      handleIntervalTimerInput();
      break;

    case STATE_EXPOSURE_HELPER:
      handleExposureHelperInput();
      break;

    // Timing & Sync
    case STATE_DARKROOM_TIMER:
      {
        bool needRedraw = false;
        updateDarkroomTimers(needRedraw);
        handleDarkroomTimerInput();
        if (needRedraw && appState == STATE_DARKROOM_TIMER) {
          drawDarkroomTimer();
        }
        break;
      }

    case STATE_CLAPPER:
      updateClapper();
      handleClapperInput();
      break;

    // Notes & Logs
    case STATE_TEXT_NOTES_LIST:
      handleTextNotesListInput();
      break;

    case STATE_TEXT_NOTE_VIEW:
      handleTextNoteViewInput();
      break;

    case STATE_AUDIO_NOTES:
      handleAudioNotesInput();
      break;

    case STATE_ROLL_TRACKER:
      handleRollTrackerInput();
      break;

    case STATE_BACKUP_LOG_LIST:
      handleBackupLogListInput();
      break;

    case STATE_BACKUP_LOG_EDIT:
      handleBackupLogEditInput();
      break;

    // Settings
    case STATE_SET_DATETIME:
      handleSetDateTimeInput();
      break;

    case STATE_FONT_SIZE:
      handleFontSizeInput();
      break;

    case STATE_ABOUT:
      handleAboutInput();
      break;

    case STATE_RESET_SD_CONFIRM:
      handleResetSdConfirmInput();
      break;

    case STATE_SOFT_SLEEP:
      handleSoftSleepInput();
      break;

    // Settings Checker (Scenes)
    case STATE_SCENES_LIST:
      handleScenesListInput();
      break;

    case STATE_SCENE_EDIT:
      handleSceneEditInput();
      break;

    case STATE_SCENE_SETTINGS_LIST:
      handleSceneSettingsListInput();
      break;

    case STATE_SCENE_SETTING_EDIT:
      handleSceneSettingEditInput();
      break;
  }

  delay(10);
}