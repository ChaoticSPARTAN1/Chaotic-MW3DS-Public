#include "controls.h"
#include <3ds.h>
#include <citro2d.h>
#include <citro3d.h>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <malloc.h>
#include <string>
#include <unordered_set>
#include <sys/stat.h>
#include <vector>
#include <chrono>
#include <thread>

#include "audio.h"
#include "distant.h"
#include "linear.h"
#include "log.h"
#include "player.h"
#include "renderer.h"
#include "screenshot.h"
#include "testdrive.h"
#include "zfile.h"
#ifdef MW3DS_NATIVE_LUA
#include "lua_runtime.h"
#include "lua_scripts.h"
#endif
#include "saves.h"
#include "session.h"
#include "ui.h"
#include "loading_screen.h"
#include "exterior_stream_budget.h"
#include "datapath.h"

extern u32 nativeTargetChecksum(C3D_RenderTarget*, int, int, int, int);

extern "C" u32 __ctru_heap_size, __ctru_linear_heap_size;

// Game data: SD card copy wins (fast dev loop), else the copy packed into the CIA RomFS
static const char* kSdDataDir = "sdmc:/3ds/mw3ds/data";
static const char* kRomfsDataDir = "romfs:/data";

#define DISPLAY_TRANSFER_FLAGS \
	(GX_TRANSFER_FLIP_VERT(0) | GX_TRANSFER_OUT_TILED(0) | GX_TRANSFER_RAW_COPY(0) | \
	GX_TRANSFER_IN_FORMAT(GX_TRANSFER_FMT_RGBA8) | GX_TRANSFER_OUT_FORMAT(GX_TRANSFER_FMT_RGB8) | \
	GX_TRANSFER_SCALING(GX_TRANSFER_SCALE_NO))

// ---- Test harness
// sdmc:/3ds/chaotic-mw3ds-integration/autocam.txt: "x y z yawDeg pitchDeg" or "spawn" per line -> shot_NN.bmp each, then "autocam done".
// sdmc:/3ds/chaotic-mw3ds-integration/autoinput.txt: "seconds moveX moveY lookX [jump] [KEYS]" per line, KEYS like A, B+DOWN,
//   TAP:x:y (touch) - replayed as input; logs the player every 0.25 s and ends with shot.bmp.
// sdmc:/3ds/chaotic-mw3ds-integration/autoshot: shot.bmp after 3 s.

struct ScriptedInput
{
	float secs, moveX, moveY, lookX;
	int jump;
	u32 keys;
	int tapX = -1, tapY = -1;
	bool drag = false;                // DRAG:dx:dy: a finger dragged that far across the touch screen this step's first frame
	int dragX = 0, dragY = 0;
	int touchX = -1, touchY = -1;     // TOUCH:x:y: a finger held at x, y the whole step (slid there from the last step's)
	bool teleport = false;
	bool tpInside = false;     // TPIN: to that spot in the interior the player is in (TP from inside goes out)
	float tp[4];            // x y z yawDegrees
	bool waitMessage = false;   // MSG: wait up to `secs` for a message box, then press A on it
	std::string topic;          // TOPIC:name (underscores for spaces): pick a dialogue topic
	std::string door;           // DOOR:id (underscores for spaces): use that door in the current cell
	std::string place;          // PLACE:id:dist: move that actor dist units in front of the player, facing them
	float placeDist = 150.0f;
	int giveCount = 0;                // GIVE:id:count
	int boost = 0;              // BOOST:n: combat skills and attributes to n, health / fatigue / magicka full
	std::string give;           // GIVE:id: add the item (ammunition: 50) and equip it
	std::string gotoCell;       // GOTO:cell: enter that cell through a door that leads there
	std::string journal;        // JOURNAL:quest:index: set a journal stage
	int journalIndex = 0;
	int choice = 0;             // CHOICE:n: answer the open dialogue's choice n
	int choiceValue = 0;        // CHOICEVAL:v: answer the choice whose value is v (what conditions test)
	int skillUp = -1, skillUps = 0;   // SKILLUP:skill:n: raise a skill n points (level progress)
	int evict = -1;                   // EVICT:n: keep at most n objects in memory (drop far cells now)
	std::string check;                // CHECK:id: log that object's state
	std::string follow;               // FOLLOW:id: that NPC follows the player (AI package)
	std::string placePC;              // PLACEPC:id: PlaceAtPC id 1 256 0
	std::string hit;                  // HIT:id: the player's weapon strikes it (a blow that lands)
	bool jail = false;                // JAIL: the player goes to jail (as after an arrest)
	bool enchant = false;             // ENCHANT: the enchanting screen, by the player's own hand
	bool repair = false;              // REPAIR: the repair screen with the first repair tool carried
	std::string wear;                 // WEAR:id:condition: that carried item is worn down to it
	int wearTo = 1;
	std::string tool;                 // TOOL:id: the equipped lockpick / probe is used on it
	std::string brew;                 // BREW:a:b[:c[:d]]: alchemy with those ingredients
	std::string soulKill;             // SOULKILL:id: Soultrap on it, then it dies
	std::string cast;                 // CAST:spell or CAST:item:id: selects it and casts
	std::string join;                 // JOIN:faction[:rank]: the player joins it (rank 0)
	int joinRank = 0;
	std::string talk;                 // TALK:id: step up to that NPC (in memory) and open talk, disposition 100
	std::string setGlobal;            // SETGLOBAL:name:value
	float globalValue = 0.0f;
	std::string recharge;             // RECHARGE:item: with the first soul gem holding a soul
	int persuade = -1;                // PERSUADE:k: in a talk, admire 0 / intimidate 1 / taunt 2 / bribe 3..5
	int weather = -1;                 // WEATHER:k: the current region's weather becomes k (at once)
	int level = 0;                    // LEVEL:n: the player's level becomes n
	int sleepUntil = -1;              // SLEEPUNTIL:h: rest until game hour h comes round (the rest menu's hour picker)
	int sleep = 0, sleepForce = 0;    // SLEEP:h[:1|2]: sleep h hours here (1: a creature is sure to come, 2: none comes)
	std::string moveTo;               // MOVETO:id: that reference moves 200 in front of the player (PositionCell)
	int effect = -1, effectMag = 0, effectSecs = 0, effectAttr = -1;   // EFFECT:id:magnitude:seconds[:attribute]
	float hour = -1.0f;               // HOUR:h: the time of day
	int days = 0;                     // DAYS:n: n days pass
	std::string spell;                // SPELL:id: the player gets it (AddSpell: diseases, abilities)
	std::string quickSet;             // QUICKSET:k:entry: quick key k set (inv:<item> / magic:<spell>)
	std::string drop;                 // DROP:id: the player drops one on the floor in front
	std::string setLocal;             // SETLOCAL:id:var:value: a script local of that reference
	int rep = -1;                     // REP:n: the player's reputation
	float stickY = 0.0f;              // STICKDOWN / STICKUP: the C-stick pushed down (1) / up (-1) in a menu's text pane
	bool shot = false;                // SHOT: a screenshot (shot_step_NN.bmp) as this step starts
	bool chain = false;               // CHAIN: from here JOURNAL setup only raises (chained chapter runs)
	bool legit = false;               // LEGIT: from here only a player's own actions (TestDriver::playerToken)
	std::vector<std::string> actions; // GOD / WALKTO / KILL / ACTIVATE / PICKUP / EQUIP / EXPECT (testdrive.h)
	std::string startScript;          // STARTSCRIPT:name: a global script an earlier chapter would have started
	std::string saveAs, loadFrom;     // SAVE:name / LOAD:name: sdmc:/3ds/chaotic-mw3ds-integration/test_<name>.sav (the sweeps
	                                  // start every quest from the same state)
};

// How far (pixels) a finger may wander between press and release and still tap
static const int kTapSlop = 12;

// Set by the first LEGIT step: every later token must be a player's own action (uber quest tests)
static bool s_legitParsed = false;

static u32 parseKeys(const char* s, int* tapX, int* tapY, ScriptedInput* step)
{
	static const struct { const char* name; u32 key; } names[] = {
		{ "A", KEY_A }, { "B", KEY_B }, { "X", KEY_X }, { "Y", KEY_Y }, { "L", KEY_L }, { "R", KEY_R },
		{ "UP", KEY_DUP }, { "DOWN", KEY_DDOWN }, { "LEFT", KEY_DLEFT }, { "RIGHT", KEY_DRIGHT },
		{ "SELECT", KEY_SELECT }, { "START", KEY_START }, { "ZL", KEY_ZL }, { "ZR", KEY_ZR },
	};
	u32 keys = 0;
	char buf[1024];
	strncpy(buf, s, sizeof(buf) - 1);
	buf[sizeof(buf) - 1] = 0;
	for (char* tok = strtok(buf, "+"); tok; tok = strtok(nullptr, "+"))
	{
		// '%' stands for a space in ids that also have underscores ("bk_Boethiah's%Glory_unique")
		for (char* c = tok; *c; c++)
			if (*c == '%')
				*c = ' ';
		if (strcmp(tok, "LEGIT") == 0)
			step->legit = s_legitParsed = true;
		else if (s_legitParsed && !TestDriver::playerToken(tok))
			logf("drive: FAIL %s: not a player action (after LEGIT)", tok);
		if (sscanf(tok, "TAP:%d:%d", tapX, tapY) == 2)
			continue;
		if (sscanf(tok, "TOUCH:%d:%d", &step->touchX, &step->touchY) == 2)
			continue;
		if (sscanf(tok, "DRAG:%d:%d", &step->dragX, &step->dragY) == 2)
		{
			step->drag = true;
			continue;
		}
		if (sscanf(tok, "TP:%f:%f:%f:%f", &step->tp[0], &step->tp[1], &step->tp[2], &step->tp[3]) == 4)
		{
			step->teleport = true;
			continue;
		}
		if (sscanf(tok, "TPIN:%f:%f:%f:%f", &step->tp[0], &step->tp[1], &step->tp[2], &step->tp[3]) == 4)
		{
			step->teleport = step->tpInside = true;
			continue;
		}
		if (strcmp(tok, "MSG") == 0)
			step->waitMessage = true;
		if (strcmp(tok, "JAIL") == 0)
			step->jail = true;
		if (strcmp(tok, "SHOT") == 0)
			step->shot = true;
		if (strcmp(tok, "STICKDOWN") == 0)
			step->stickY = 1.0f;
		if (strcmp(tok, "STICKUP") == 0)
			step->stickY = -1.0f;
		if (strcmp(tok, "CHAIN") == 0)
			step->chain = true;
		if (strncmp(tok, "SAVE:", 5) == 0)
			step->saveAs = tok + 5;
		if (strncmp(tok, "STARTSCRIPT:", 12) == 0)
			step->startScript = tok + 12;
		if (strncmp(tok, "LOAD:", 5) == 0)
			step->loadFrom = tok + 5;
		for (const char* verb : { "GOD", "EXPECT:", "WALKTO:", "FLYTO:", "HOPTO:", "ESCORT:", "KILL:", "ACTIVATE:", "PICKUP:", "EQUIP:", "DOORTO:", "LOOT:", "PUT:", "STRIKE:",
				"SNAP:", "SAY:", "TESTHIT:", "CLASS:", "BIRTHSIGN:", "SETSKILL:", "SETATTR:", "SKILLPROG:", "LEVELPROG:", "ENCHANTAT:", "ENCHITEM:", "ENCHGEM:",
				"ENCHTYPE:", "ADDEFFECT:", "CONFIRM", "SPELLMAKE:", "TRAIN:", "BUY:", "SELL:", "LEVELUP:", "READ:", "FACE:",
				"CASTAT:", "SCREEN:", "PHYS:", "MAKESPELL:", "USEMADE", "EQUIPMADE", "RECHARGEMADE", "ATTRUPS:", "FILL", "DRINKBREWED", "CASTMADESPELL", "PROBE:", "ACTIVE:", "SETFATIGUE:", "SETREP:", "SETDISP:", "KNOW:", "SETBOUNTY:", "JOURNALADD:", "SETJOURNALINDEX:", "ADVANCE:", "ENABLE:", "DISABLE:", "ALARM:", "ROLL:", "MOVIE:", "BARTER:", "BARTERSEL:", "TRAVEL:", "SAVESEL:", "SETWEATHER:", "CHANGEWEATHER:", "MODREGION:", "SETITEM:", "SETHEALTH:", "SETALARM:", "SETITEMHEALTH:", "SETITEMCHARGE:", "SETDEAD:", "MAPPLACES:", "SETTALKED:", "SETRACE:", "KNOCKDOWN:", "SNEAK", "WEREWOLF", "CLOTHVALUE:", "FATIGUEREGEN:", "GIVEPOTION:", "USE:", "USELOCKPICK:", "USEPROBE:", "SEED:", "PCNAME:", "PCRACE:", "PCSEX:", "TYPE:", "TOPICLOG:", "NOTIFY:", "MSGBOX:", "MEMHOLD:", "HEAPHOLD:", "UNSEEN", "ENHANCEV2", "MAKEITEM:", "UNTIL:", "FLOAT:", "HIDE:" })
			if (strncmp(tok, verb, strlen(verb)) == 0)
				step->actions.push_back(tok);
		if (strcmp(tok, "ENCHANT") == 0)
			step->enchant = true;
		if (strcmp(tok, "REPAIR") == 0)
			step->repair = true;
		if (strncmp(tok, "WEAR:", 5) == 0)
		{
			std::string a = tok + 5;
			size_t colon = a.find(':');
			step->wear = a.substr(0, colon);
			step->wearTo = colon == std::string::npos ? 1 : atoi(a.c_str() + colon + 1);
			for (auto& ch : step->wear)
				ch = ch == '_' ? ' ' : tolower(ch);
			continue;
		}
		if (sscanf(tok, "PERSUADE:%d", &step->persuade) == 1)
			continue;
		if (sscanf(tok, "WEATHER:%d", &step->weather) == 1)
			continue;
		if (sscanf(tok, "LEVEL:%d", &step->level) == 1)
			continue;
		if (sscanf(tok, "SLEEPUNTIL:%d", &step->sleepUntil) == 1)
			continue;
		if (sscanf(tok, "SLEEP:%d:%d", &step->sleep, &step->sleepForce) >= 1)
			continue;
		if (sscanf(tok, "BOOST:%d", &step->boost) == 1)
			continue;
		if (sscanf(tok, "CHOICEVAL:%d", &step->choiceValue) == 1)
			continue;
		if (sscanf(tok, "CHOICE:%d", &step->choice) == 1)
			continue;
		if (sscanf(tok, "SKILLUP:%d:%d", &step->skillUp, &step->skillUps) == 2)
			continue;
		if (sscanf(tok, "EVICT:%d", &step->evict) == 1)
			continue;
		if (strncmp(tok, "CHECK:", 6) == 0)
		{
			step->check = tok + 6;
			continue;
		}
		if (sscanf(tok, "EFFECT:%d:%d:%d:%d", &step->effect, &step->effectMag, &step->effectSecs, &step->effectAttr) >= 3)
			continue;
		if (sscanf(tok, "HOUR:%f", &step->hour) == 1)
			continue;
		if (sscanf(tok, "DAYS:%d", &step->days) == 1)
			continue;
		if (strncmp(tok, "SPELL:", 6) == 0)
		{
			step->spell = tok + 6;       // (the id as given: a '_' is read as a space only when no spell has the id so)
			continue;
		}
		if (strncmp(tok, "MOVETO:", 7) == 0)
		{
			step->moveTo = tok + 7;
			continue;
		}
		if (strncmp(tok, "HIT:", 4) == 0)
		{
			step->hit = tok + 4;
			continue;
		}
		if (strncmp(tok, "RECHARGE:", 9) == 0)
		{
			step->recharge = tok + 9;
			for (auto& ch : step->recharge)
				ch = ch == '_' ? ' ' : tolower(ch);
			continue;
		}
		if (strncmp(tok, "JOIN:", 5) == 0)
		{
			step->join = tok + 5;
			size_t colon = step->join.find(':');
			if (colon != std::string::npos)
			{
				step->joinRank = atoi(step->join.c_str() + colon + 1);
				step->join.resize(colon);
			}
			for (auto& ch : step->join)
				ch = ch == '_' ? ' ' : tolower(ch);
			continue;
		}
		if (strncmp(tok, "TALK:", 5) == 0)
		{
			step->talk = tok + 5;
			continue;
		}
		if (strncmp(tok, "SETGLOBAL:", 10) == 0)
		{
			step->setGlobal = tok + 10;
			size_t colon = step->setGlobal.find(':');
			if (colon != std::string::npos)
			{
				step->globalValue = atof(step->setGlobal.c_str() + colon + 1);
				step->setGlobal.resize(colon);
			}
			for (auto& ch : step->setGlobal)
				ch = tolower(ch);
			continue;
		}
		if (strncmp(tok, "CAST:", 5) == 0)
		{
			step->cast = tok + 5;
			continue;
		}
		if (strncmp(tok, "SOULKILL:", 9) == 0)
		{
			step->soulKill = tok + 9;
			continue;
		}
		if (strncmp(tok, "BREW:", 5) == 0)
		{
			step->brew = tok + 5;
			continue;
		}
		if (strncmp(tok, "TOOL:", 5) == 0)
		{
			step->tool = tok + 5;
			continue;
		}
		if (strncmp(tok, "PLACEPC:", 8) == 0)
		{
			step->placePC = tok + 8;
			continue;
		}
		if (strncmp(tok, "FOLLOW:", 7) == 0)
		{
			step->follow = tok + 7;
			continue;
		}
		if (strncmp(tok, "GOTO:", 5) == 0 || strncmp(tok, "JOURNAL:", 8) == 0)
		{
			std::string v = strchr(tok, ':') + 1;
			for (auto& ch : v)
				if (ch == '_' && tok[0] == 'G')
					ch = ' ';
			if (tok[0] == 'G')
				step->gotoCell = v;
			else
			{
				size_t colon = v.rfind(':');
				step->journal = v.substr(0, colon);
				step->journalIndex = colon == std::string::npos ? 0 : atoi(v.c_str() + colon + 1);
			}
			continue;
		}
		if (strncmp(tok, "SETLOCAL:", 9) == 0)
		{
			step->setLocal = tok + 9;
			continue;
		}
		if (strncmp(tok, "REP:", 4) == 0)
		{
			step->rep = atoi(tok + 4);
			continue;
		}
		if (strncmp(tok, "DROP:", 5) == 0)
		{
			step->drop = tok + 5;
			continue;
		}
		if (strncmp(tok, "QUICKSET:", 9) == 0)
		{
			step->quickSet = tok + 9;
			continue;
		}
		if (strncmp(tok, "PLACE:", 6) == 0 || strncmp(tok, "GIVE:", 5) == 0)
		{
			std::string& out = tok[0] == 'P' ? step->place : step->give;
			out = strchr(tok, ':') + 1;
			size_t colon = out.find(':');
			if (colon != std::string::npos)
			{
				step->placeDist = atof(out.c_str() + colon + 1);
				step->giveCount = atoi(out.c_str() + colon + 1);
				out.resize(colon);
			}
			continue;
		}
		if (strncmp(tok, "TOPIC:", 6) == 0 || strncmp(tok, "DOOR:", 5) == 0)
		{
			std::string& out = tok[0] == 'T' ? step->topic : step->door;
			out = strchr(tok, ':') + 1;
			// Topics have spaces; object ids may have underscores (tried both ways when used)
			for (auto& ch : out)
				if (ch == '_' && tok[0] == 'T')
					ch = ' ';
		}
		for (auto& n : names)
			if (strcmp(tok, n.name) == 0)
				keys |= n.key;
	}
	return keys;
}

static std::vector<ScriptedInput> loadAutoinput()
{
	std::vector<ScriptedInput> steps;
	FILE* f = fopen("sdmc:/3ds/chaotic-mw3ds-integration/autoinput.txt", "r");
	if (!f)
		return steps;
	char line[1024];
	while (fgets(line, sizeof(line), f))
	{
		ScriptedInput s = {};
		s.tapX = s.tapY = -1;
		char keys[1024] = {};
		int n = sscanf(line, "%f %f %f %f %d %1023s", &s.secs, &s.moveX, &s.moveY, &s.lookX, &s.jump, keys);
		if (n >= 4)
		{
			if (n >= 6)
				s.keys = parseKeys(keys, &s.tapX, &s.tapY, &s);
			steps.push_back(s);
		}
	}
	fclose(f);
	logf("autoinput: %d steps", (int)steps.size());
	return steps;
}

struct CamPose
{
	RenderCamera cam;
	std::string cell;          // "" = stay in the current cell
};

static std::vector<CamPose> loadAutocam(const RenderCamera& spawn)
{
	std::vector<CamPose> poses;
	std::string cell;
	FILE* f = fopen("sdmc:/3ds/chaotic-mw3ds-integration/autocam.txt", "r");
	if (!f)
		return poses;
	char line[128];
	while (fgets(line, sizeof(line), f))
	{
		RenderCamera c;
		float yawDeg, pitchDeg;
		line[strcspn(line, "\r\n")] = 0;
		if (line[0] == '@')
			cell = line + 1;
		else if (strncmp(line, "spawn", 5) == 0)
			poses.push_back({ spawn, cell });
		else if (sscanf(line, "%f %f %f %f %f", &c.pos[0], &c.pos[1], &c.pos[2], &yawDeg, &pitchDeg) == 5)
		{
			c.yaw = C3D_AngleFromDegrees(yawDeg);
			c.pitch = C3D_AngleFromDegrees(pitchDeg);
			poses.push_back({ c, cell });
		}
	}
	fclose(f);
	logf("autocam: %d poses", (int)poses.size());
	return poses;
}

// The C-stick up / down for the menus' text panes: -1 (up) to 1 (down), nothing inside the dead zone
static float readStickScroll()
{
	circlePosition cs;
	hidCstickRead(&cs);
	return fabsf(cs.dy) > 20 ? fmaxf(-1.0f, fminf(1.0f, -cs.dy / 150.0f)) : 0.0f;
}

// Two button layouts (Options > Controls; START and SELECT the same in both):
//   Xbox (Morrowind on the Xbox): R attack, L cast, X ready / put away the weapon, Y jump, B run,
//     ZL sneak (down when levitating), ZR up when levitating, D-pad quick keys
//   Classic: X attack, Y cast, B jump, ZR run, L sneak, ZL + D-pad quick keys, D-pad look, ZL + X put away
static PlayerInput readInput(u32 held, u32 down)
{
	circlePosition cp, cs;
	hidCircleRead(&cp); hidCstickRead(&cs);
	return lookPreferences(playerInputFor(held, down, cp, cs, g_controlLayout == CONTROLS_XBOX), g_lookSpeed, g_invertY);
}

static u32 remapFaceButtons(u32 keys) { return mapFaceButtons(keys, g_faceButtonsSwapped); }

// Loading screens show one of Morrowind's splash pictures (a new one for each load)
static void drawLoading(C3D_RenderTarget* top, C3D_RenderTarget* bottom, const char* text,
	const char* detail = nullptr, float seconds = -1.0f, int step = 0, const char* stage = nullptr)
{
	loadingScreenDraw(top, bottom, text, detail, seconds, step, stage);
}

// While a load runs, each log line the main thread writes redraws the loading screen with it
// (a few times a second at most)
static struct
{
	C3D_RenderTarget *top, *bottom;
	std::string title;
	u64 start, drawn;
	u32 mainThread;
	std::string last;
} s_progress;

static void loadingProgress(const char* line)
{
	u32 id = 0;
	svcGetThreadId(&id, CUR_THREAD_HANDLE);
	if (id != s_progress.mainThread)
		return;
	s_progress.last = line;
	u64 now = osGetTime();
	if (now - s_progress.drawn < 150)
		return;
	s_progress.drawn = now;
	drawLoading(s_progress.top, s_progress.bottom, s_progress.title.c_str(), line, (now - s_progress.start) / 1000.0f);
}

struct LoadingProgress
{
	LoadingProgress(C3D_RenderTarget* top, C3D_RenderTarget* bottom, const std::string& title)
	{
		s_progress.top = top;
		s_progress.bottom = bottom;
		s_progress.title = title;
		s_progress.start = s_progress.drawn = osGetTime();
		svcGetThreadId(&s_progress.mainThread, CUR_THREAD_HANDLE);
		logSetHook(loadingProgress);
	}
	// The last step, whatever the throttle skipped, and that the first frame comes next: if the
	// screen stays like this, the first frame hung (the GPU)
	~LoadingProgress()
	{
		logSetHook(nullptr);
		std::string text = s_progress.last + "\n\nLoaded. Starting the first frame...";
		drawLoading(s_progress.top, s_progress.bottom, s_progress.title.c_str(), text.c_str(),
			(osGetTime() - s_progress.start) / 1000.0f);
	}
};

// Title screen: new game or any save. Returns the save path, "" for a new game, "quit" on START.
static std::string titleScreen(C3D_RenderTarget* top, C3D_RenderTarget* bottom, const char* dataDir)
{
	std::vector<SaveInfo> saves = savesList(dataDir);
	if (saves.empty())
		return "";
	UiList list;
	int focus = 1;
	bool wasTouching = false, dragged = false;
	int lastX = 0, lastY = 0, pressX = 0, pressY = 0;
	// Test hook (run-emu.ps1 without -Cams/-Inputs): screenshot the title screen, then load the first save
	struct stat st;
	bool shotTest = stat("sdmc:/3ds/chaotic-mw3ds-integration/autoshot", &st) == 0;
	int frame = 0;
	while (aptMainLoop())
	{
		if (shotTest && ++frame == 60)
		{
			C3D_FrameBegin(C3D_FRAME_SYNCDRAW);
			linearRetire();
			logf("title shot: %s", screenshotSave("sdmc:/3ds/chaotic-mw3ds-integration/shot_title.bmp") ? "saved" : "FAILED");
			C3D_FrameEnd(0);
			return saves[0].path;
		}
		hidScanInput();
		u32 down = hidKeysDown(), held = hidKeysHeld();
		if (down & KEY_START)
			return "quit";
		UiInput ui = {};
		touchPosition tp;
		hidTouchRead(&tp);
		if (held & KEY_TOUCH)
		{
			ui.touching = true;
			ui.touchX = tp.px;
			ui.touchY = tp.py;
			if (wasTouching)
			{
				ui.dragDX = tp.px - lastX;
				ui.dragDY = tp.py - lastY;
				if (abs(tp.px - pressX) + abs(tp.py - pressY) > kTapSlop)
					dragged = true;
			}
			else
			{
				dragged = false;
				pressX = tp.px;
				pressY = tp.py;
			}
			lastX = tp.px;
			lastY = tp.py;
		}
		else if (wasTouching && !dragged)
		{
			ui.tapped = true;
			ui.tapX = lastX;
			ui.tapY = lastY;
		}
		wasTouching = held & KEY_TOUCH;
		ui.down = down;
		ui.held = held;
		ui.stickY = readStickScroll();
		uiBeginFrame(ui);

		std::string result = "\x01";
		C3D_FrameBegin(C3D_FRAME_SYNCDRAW);
		linearRetire();
		C2D_Prepare();
		C3D_DepthTest(false, GPU_ALWAYS, GPU_WRITE_COLOR);
		C2D_TargetClear(top, C2D_Color32(0, 0, 0, 255));
		C2D_SceneBegin(top);
		uiTextCentered(200, 80, 0.9f, col::header, "Morrowind");
		uiTextCentered(200, 120, 0.5f, col::textDim, "Choose a save on the touch screen, or start a new game");
		C2D_TargetClear(bottom, C2D_Color32(10, 8, 6, 255));
		C2D_SceneBegin(bottom);
		uiRect(0, 0, 320, 20, col::panelLight);
		uiRect(0, 20, 320, 1, col::border);
		uiText(6, 2, 0.55f, col::header, "Load game");
		int pick = uiSaveList(list, saves, 4, 24, 312, 176);
		if (down & KEY_RIGHT) focus = (focus + 1) % 2;
		if (down & KEY_LEFT) focus = (focus + 1) % 2;
		if (uiButton(4, 208, 154, 28, "New game", focus == 0))
			result = "";
		if (uiButton(162, 208, 154, 28, "Load", focus == 1) || (pick >= 0 && (down & KEY_A) && focus == 1))
			result = saves[list.selected].path;
		C3D_FrameEnd(0);
		if (result != "\x01")
			return result;
	}
	return "quit";
}

void nativeVideoClose();
void nativeAudioFrame();
void nativeAudioClose();
int main()
{
	if (const char* fixture = getenv("MW3DS_NPC_STATS_FIXTURE"))
	{
		logInit(); gfxInitDefault(); C3D_Init(C3D_DEFAULT_CMDBUF_SIZE); C2D_Init(4096); uiInit();
		Session session; session.autotest = true;
		if (!session.start(fixture, "Balmora, Guild of Mages", "")) return 2;
		World& w = session.w; int ref = w.findRef("ajira"); if (ref < 0) return 3;
		int failures = 0, checks = 0;
		auto check = [&](const std::string& name, float got, float expected) {
			bool ok = fabsf(got - expected) < 0.002f;
			printf("NPCSTATS	%s	%d	%.5f	%.5f\n", name.c_str(), ok, (double)got, (double)expected);
			++checks; if (!ok) ++failures;
		};
		auto queryStat = [&](const std::string& verb, const char* name, float value = 0.0f) {
			float out = -999.0f;
			std::vector<std::string> args; if (verb != "get") args.push_back(std::to_string(value));
			if (!scriptConsoleCall(w, session, verb + name, "ajira", args, ref, &out)) return -999.0f;
			return out;
		};
		auto reset = [&]() { w.refs[ref].effects.clear(); w.refs[ref].statDelta.clear(); };
		auto timed = [&](int effect, int key, float magnitude, float duration) {
			// A resolved incoming effect: resistance is covered separately by the magic suite.
			w.refs[ref].effects.push_back({effect, magnitude, duration, key, "NPC stat fixture"});
		};
		const char* names[] = {"strength","intelligence","willpower","agility","speed","endurance","personality","luck",
			"block","armorer","mediumarmor","heavyarmor","bluntweapon","longblade","axe","spear","athletics","enchant",
			"destruction","alteration","illusion","conjuration","mysticism","restoration","alchemy","unarmored","security",
			"sneak","acrobatics","lightarmor","shortblade","marksman","mercantile","speechcraft","handtohand"};
		for (int slot = 0; slot < 35; ++slot)
		{
			bool skill = slot >= 8; int key = skill ? slot - 8 : slot;
			reset(); queryStat("set", names[slot], 60);
			check(std::string(names[slot]) + ":script-base", queryStat("get", names[slot]), 60);
			timed(skill ? 83 : 79, key, 20, 20);
			check(std::string(names[slot]) + ":fortify", queryStat("get", names[slot]), 80);
			timed(skill ? 21 : 17, key, 10, 20);
			check(std::string(names[slot]) + ":drain", queryStat("get", names[slot]), 70);
			timed(skill ? 26 : 22, key, 4, 2.5f); session.updateActorEffects(ref, 0.5f);
			check(std::string(names[slot]) + ":damage-half-second", queryStat("get", names[slot]), 68);
			session.removeEffects(ref, skill ? 83 : 79, "");
			check(std::string(names[slot]) + ":fortify-ended", queryStat("get", names[slot]), 48);
			session.removeEffects(ref, skill ? 21 : 17, "");
			check(std::string(names[slot]) + ":drain-ended", queryStat("get", names[slot]), 58);
			session.updateActorEffects(ref, 2.0f);
			check(std::string(names[slot]) + ":damage-persists", queryStat("get", names[slot]), 50);
			SpellEffect restore = {skill ? 78 : 74, skill ? key : -1, skill ? -1 : key, 100, 100, 0, 0};
			session.applyEffectToActor(ref, restore, false);
			check(std::string(names[slot]) + ":restore-cap", queryStat("get", names[slot]), 60);
		}
		reset(); queryStat("set", "agility", 60); queryStat("set", "luck", 60);
		float defense = session.npcDefense(ref, false);
		timed(79, ATTR_AGILITY, 20, 20);
		check("fortified-agility-used-by-defense", session.npcDefense(ref, false) - defense,
			4.0f * session.fatigueTermOf(w.refs[ref].fatigue, w.refs[ref].fatigueMax));
		reset(); queryStat("set", "speed", 60); float walk = session.actorWalkSpeed(ref);
		timed(79, ATTR_SPEED, 20, 20);
		check("fortified-speed-used-by-walking", session.actorWalkSpeed(ref) - walk,
			0.2f * (w.game.gmstf("fmaxwalkspeed", 200) - w.game.gmstf("fminwalkspeed", 100)));
		reset(); queryStat("set", "strength", 60); timed(22, ATTR_STRENGTH, 0.25f, 1);
		session.updateActorEffects(ref, 0.5f); check("fractional-damage-retained", queryStat("get", "strength"), 59.875f);
		reset(); queryStat("set", "strength", 30); timed(79, ATTR_STRENGTH, 20, 20); timed(22, ATTR_STRENGTH, 1000, 1);
		session.updateActorEffects(ref, 1); check("damage-capped-at-fortified-value", queryStat("get", "strength"), 0);
		session.removeEffects(ref, 79, ""); check("fortify-removal-keeps-damage", queryStat("get", "strength"), 0);
		SpellEffect restore = {74, -1, ATTR_STRENGTH, 20, 20, 0, 0}; session.applyEffectToActor(ref, restore, false);
		check("restore-tracks-damage-beyond-base", queryStat("get", "strength"), 0);
		restore.min = restore.max = 100; session.applyEffectToActor(ref, restore, false);
		check("restore-recovers-original-base", queryStat("get", "strength"), 30);
		reset(); queryStat("set", "strength", 60); timed(22, ATTR_STRENGTH, 10, 1); session.updateActorEffects(ref, 1);
		timed(79, ATTR_STRENGTH, 20, 20);
		check("damage-and-fortify-save", w.saveGame("sdmc:/3ds/chaotic-mw3ds-integration/npc-stats.sav"), 1);
		check("damage-and-fortify-load", w.applySave("sdmc:/3ds/chaotic-mw3ds-integration/npc-stats.sav"), 1);
		ref = w.findRef("ajira"); if (ref < 0) return 4;
		check("damage-and-timed-fortify-reloaded", queryStat("get", "strength"), 70);
		session.updateActorEffects(ref, 21); check("loaded-fortify-expires-with-damage-intact", queryStat("get", "strength"), 50);
		restore.min = restore.max = 100; session.applyEffectToActor(ref, restore, false);
		check("loaded-damage-restored", queryStat("get", "strength"), 60);
		// Test incoming spell application, duration scaling, expiry and instant restore.
		reset(); queryStat("set", "strength", 60);
		queryStat("set", "willpower", 0); queryStat("set", "luck", 0); // no resistance roll in this duration test
		SpellEffect incoming = {22, -1, ATTR_STRENGTH, 4, 4, 2, 0};
		session.applyEffectToActor(ref, incoming, false);
		session.updateActorEffects(ref, 0.5f);
		check("incoming-attribute-damage-half-second", queryStat("get", "strength"), 58);
		session.updateActorEffects(ref, 2);
		check("incoming-attribute-duration-capped", queryStat("get", "strength"), 52);
		incoming = {74, -1, ATTR_STRENGTH, 3, 3, 2, 0}; session.applyEffectToActor(ref, incoming, false);
		session.updateActorEffects(ref, 1);
		check("incoming-attribute-restore-per-second", queryStat("get", "strength"), 55);
		session.updateActorEffects(ref, 1);
		check("incoming-attribute-restore-expires", queryStat("get", "strength"), 58);
		incoming.duration = 0; session.applyEffectToActor(ref, incoming, false);
		check("incoming-instant-restore-capped", queryStat("get", "strength"), 60);
		reset(); queryStat("set", "longblade", 60);
		queryStat("set", "willpower", 0); queryStat("set", "luck", 0);
		incoming = {26, 5, -1, 7, 7, 0, 0}; session.applyEffectToActor(ref, incoming, false);
		check("incoming-instant-skill-damage", queryStat("get", "longblade"), 53);
		incoming = {78, 5, -1, 3, 3, 2, 0}; session.applyEffectToActor(ref, incoming, false);
		session.updateActorEffects(ref, 2);
		check("incoming-duration-skill-restore", queryStat("get", "longblade"), 59);
		incoming.duration = 0; session.applyEffectToActor(ref, incoming, false);
		check("incoming-instant-skill-restore-capped", queryStat("get", "longblade"), 60);
		printf("NPCSTATS_TOTAL	%d	%d\n", checks, failures);
		uiExit(); C2D_Fini(); C3D_Fini(); logExit(); return failures ? 1 : 0;
	}
	if (const char* fixture = getenv("MW3DS_GUARD_PURSUIT_FIXTURE"))
	{
		logInit(); gfxInitDefault(); C3D_Init(C3D_DEFAULT_CMDBUF_SIZE); C2D_Init(4096); uiInit();
		Session session; session.autotest = true;
		if (!session.start(fixture, "Seyda Neen, Census and Excise Office", "")) return 2;
		World& w = session.w; int ref = w.findRef("chargen captain"); if (ref < 0) return 3;
		Ref& guard = w.refs[ref]; Actor* pose = w.actorOf(ref); if (!pose) return 4;
		int failures = 0;
		auto check = [&](const char* name, bool ok, float value) {
			printf("GUARDPURSUIT\t%s\t%d\t%.5f\n", name, ok, (double)value); if (!ok) ++failures;
		};
		auto wander = [&](int bounty) {
			w.bounty = bounty; w.arrestDeclined = 0; guard.ai = AI_IDLE; guard.duelFoe = -1;
			guard.aiPackage = AIPKG_WANDER; guard.aiRange = 1024; guard.wandering = true; guard.path.clear();
			guard.wanderTimer = 10.0f; guard.wanderCheck = 1.0f;
			guard.wanderFrom[0] = guard.pos[0]; guard.wanderFrom[1] = guard.pos[1];
			guard.wanderTo[0] = guard.pos[0] + 100.0f; guard.wanderTo[1] = guard.pos[1]; guard.rot[2] = 1.5707963f;
			w.player.feet[0] = guard.pos[0] + 3000.0f; w.player.feet[1] = guard.pos[1]; w.player.feet[2] = guard.pos[2];
			actorPlay(*w.actorsOf(ref), *pose, "WalkForward", ANIM_LOOP);
			for (int frame = 0; frame < 15; ++frame) session.combatUpdate(PlayerInput{}, 1.0f / 30.0f, false);
			return guard.wanderTimer;
		};
		float timer = wander(0); check("normal-wander-advances", timer != 10.0f, timer);
		timer = wander(40); check("distant-bounty-does-not-freeze-wander", timer != 10.0f, timer);
		check("distant-guard-does-not-arrest", !session.dlg.open && session.screen == SCR_NONE && guard.ai == AI_IDLE, (float)session.screen);
		w.player.feet[0] = guard.pos[0] + 400.0f;
		actorPlay(*w.actorsOf(ref), *pose, "Idle", ANIM_IDLE); session.guardCheck(ref, 0.0f);
		check("zero-movement-pursuit-does-not-walk", pose->mode != ANIM_LOOP, (float)pose->mode);
		w.player.feet[0] = guard.pos[0] + 80.0f; session.guardCheck(ref, 1.0f / 30.0f);
		check("nearby-guard-still-arrests", session.arrestingGuard == ref && (session.dlg.open || session.screen == SCR_ARREST), (float)session.screen);
		session.closeScreen(); w.arrestDeclined = w.bounty; w.player.feet[0] = guard.pos[0] + 400.0f;
		session.guardCheck(ref, 1.0f / 30.0f); check("resisted-arrest-still-starts-combat", guard.ai == AI_COMBAT, (float)guard.ai);
		uiExit(); C2D_Fini(); C3D_Fini(); logExit(); return failures ? 1 : 0;
	}
	if (const char* fixture = getenv("MW3DS_AUDIO_REUSE_FIXTURE"))
	{
		logInit(); audioInit(fixture); Session session;
		session.w.game.voices["vo\\test.mp3"] = "voice.snd";
		int failures = 0;
		auto check = [&](const char* name, bool ok, int value) {
			printf("AUDIOREUSE\t%s\t%d\t%d\n", name, ok, value); if (!ok) ++failures;
		};
		std::vector<int> loops, effects;
		for (int count = 0; count < 12; ++count) loops.push_back(audioPlay("loop.snd", 1.0f, 0.0f, true));
		session.say(-1, "Vo/test.mp3", "Protected speech"); int voice = session.uiVoiceChannel;
		for (int count = 0; count < 10; ++count) effects.push_back(audioPlay("effect.snd", 0.1f + count * 0.05f, 0.0f));
		int replacement = audioPlay("replacement.snd", 1.0f, 0.0f);
		check("replacement-plays-at-capacity", audioPlaying(replacement), replacement);
		check("retired-effect-handle-inactive", !audioPlaying(effects.front()), effects.front());
		int protectedCount = audioPlaying(voice) ? 1 : 0; for (int loop : loops) if (audioPlaying(loop)) ++protectedCount;
		check("speech-and-ambient-loops-preserved", protectedCount == 13, protectedCount);
		int otherEffects = 0; for (size_t index = 1; index < effects.size(); ++index) if (audioPlaying(effects[index])) ++otherEffects;
		check("other-nine-effects-preserved", otherEffects == 9, otherEffects);
		audioStop(effects.front()); audioSetMix(effects.front(), 0.0f, 0.0f);
		check("stale-stop-keeps-replacement", audioPlaying(replacement), replacement);
		session.say(-1, "Vo/test.mp3", "New protected speech"); int nextVoice = session.uiVoiceChannel;
		check("voice-reuse-has-distinct-handle", nextVoice != voice, nextVoice);
		check("old-voice-handle-inactive", !audioPlaying(voice), voice);
		audioStop(voice);
		check("stale-voice-stop-keeps-current-line", audioPlaying(nextVoice), nextVoice);
		check("no-effect-requests-denied", audioDeniedCount() == 0, audioDeniedCount());
		for (int loop : loops) audioStop(loop);
		for (int effect : effects) audioStop(effect);
		audioStop(nextVoice);
		check("old-handle-cleanup-keeps-replacement", audioPlaying(replacement), replacement);
		nativeAudioFrame(); nativeAudioClose(); audioExit(); logExit(); return failures ? 1 : 0;
	}
	if (const char* fixture = getenv("MW3DS_NPC_KNOCK_RECOVERY_FIXTURE"))
	{
		logInit(); gfxInitDefault(); C3D_Init(C3D_DEFAULT_CMDBUF_SIZE); C2D_Init(4096); uiInit();
		Session session; session.autotest = true;
		if (!session.start(fixture, "Balmora, Guild of Mages", "")) return 2;
		int ref = session.w.findRef("ajira"); if (ref < 0) return 3;
		Ref& actor = session.w.refs[ref]; int failures = 0;
		auto check = [&](const char* name, bool ok, float value) {
			printf("KNOCKRECOVERY\t%s\t%d\t%.5f\n", name, ok, (double)value); if (!ok) ++failures;
		};
		auto advance = [&](float seconds) { for (int frame = 0; frame < (int)ceilf(seconds * 30); ++frame) session.update(PlayerInput{}, 1.0f / 30.0f); };
		session.makeHostile(ref); session.knockDown(ref, true);
		float duration = actor.knockTimer;
		advance(duration - 0.25f);
		check("positive-timer-before-stop-combat", actor.knockTimer > 0.0f && actor.knockTimer < 0.5f, actor.knockTimer);
		session.stopCombat(ref);
		check("combat-package-ended", actor.ai == AI_IDLE, (float)actor.ai);
		float remaining = actor.knockTimer;
		session.screen = SCR_INVENTORY; advance(1.0f);
		check("paused-menu-holds-recovery", fabsf(actor.knockTimer - remaining) < 0.001f, actor.knockTimer);
		session.closeScreen(); advance(1.0f);
		check("recovers-after-combat-ends", actor.knockTimer <= 0.0f, actor.knockTimer);
		Actor* pose = session.w.actorOf(ref);
		check("knockout-pose-released", pose && pose->mode != ANIM_HOLD, pose ? (float)pose->mode : -1.0f);
		session.playerActivate(ref);
		check("recovered-npc-can-talk", session.dlg.open && session.dlg.ref == ref, (float)session.screen);
		session.closeScreen(); uiExit(); C2D_Fini(); C3D_Fini(); logExit(); return failures ? 1 : 0;
	}
	if (const char* fixture = getenv("MW3DS_LOOP_BUDGET_FIXTURE"))
	{
		logInit(); audioInit(fixture);
		Session session; LoadedCell loaded;
		World& w = session.w; w.cells.resize(1); w.cells[0].live = &loaded; w.current = 0;
		w.refs.resize(30); w.game.sounds["loop-budget"] = {"loop-budget.snd", 1.0f, 100, 100};
		for (int ref = 0; ref < 30; ++ref)
		{
			w.refs[ref].cell = 0;
			session.loopSounds.push_back({ref, "loop-budget", -1, 1.0f, 1.0f});
		}
		int failures = 0;
		auto check = [&](const char* name, bool ok, int value) {
			printf("LOOPBUDGET\t%s\t%d\t%d\n", name, ok, value); if (!ok) ++failures;
		};
		auto loops = [&]() { int count = 0; for (const auto& loop : session.loopSounds) if (audioPlaying(loop.channel)) ++count; return count; };
		session.updateLoopSounds();
		check("equal-volume-loops-have-exact-budget", loops() == 12, loops());
		check("ties-never-request-extra-channels", audioDeniedCount() == 0, audioDeniedCount());
		int starts = audioStartedCount("loop-budget.snd");
		for (int frame = 0; frame < 10; ++frame) session.updateLoopSounds();
		check("equal-volume-selection-stays-stable", audioStartedCount("loop-budget.snd") == starts, audioStartedCount("loop-budget.snd"));
		std::vector<int> effects;
		for (int count = 0; count < 11; ++count) effects.push_back(audioPlay("loop-budget.snd", 1.0f, 0.0f));
		int activeEffects = 0; for (int channel : effects) if (audioPlaying(channel)) ++activeEffects;
		check("eleven-effect-channels-remain-available", activeEffects == 11, activeEffects);
		for (size_t index = 0; index < session.loopSounds.size(); ++index)
			session.loopSounds[index].volume = index >= 18 ? 2.0f : 0.25f;
		session.updateLoopSounds();
		int selected = 0; for (size_t index = 18; index < 30; ++index) if (audioPlaying(session.loopSounds[index].channel)) ++selected;
		check("louder-loops-replace-old-selection-at-capacity", selected == 12 && loops() == 12, selected);
		check("reassignment-frees-old-channels-first", audioDeniedCount() == 0, audioDeniedCount());
		activeEffects = 0; for (int channel : effects) if (audioPlaying(channel)) ++activeEffects;
		check("reassignment-preserves-all-one-shots", activeEffects == 11, activeEffects);
		session.stopLoopSounds();
		activeEffects = 0; for (int channel : effects) if (audioPlaying(channel)) ++activeEffects;
		check("stopping-loops-preserves-all-one-shots", activeEffects == 11, activeEffects);
		for (int channel : effects) audioStop(channel);
		w.cells[0].live = nullptr; audioExit(); logExit(); return failures ? 1 : 0;
	}
	if (const char* fixture = getenv("MW3DS_STAT_DAMAGE_FIXTURE"))
	{
		logInit(); gfxInitDefault(); C3D_Init(C3D_DEFAULT_CMDBUF_SIZE); C2D_Init(4096); uiInit();
		Session session; session.autotest = true;
		if (!session.start(fixture, "Balmora, Guild of Mages", "")) return 2;
		World& w = session.w; w.inventory.clear(); session.testBoost(100);
		int failures = 0, checks = 0;
		auto check = [&](const char* name, bool ok, float value) {
			++checks; printf("STATDAMAGE\t%s\t%d\t%.5f\n", name, ok, (double)value); if (!ok) ++failures;
		};
		auto reset = [&]() {
			w.effects.clear(); w.inventory.clear();
			std::fill(std::begin(w.stats.attrDamage), std::end(w.stats.attrDamage), 0.0f);
			std::fill(std::begin(w.stats.skillDamage), std::end(w.stats.skillDamage), 0.0f);
			w.recomputeStats();
		};
		for (bool skill : {false, true}) for (int key = 0; key < (skill ? 27 : 8); ++key)
		{
			reset();
			SpellEffect damage = {skill ? 26 : 22, skill ? key : -1, skill ? -1 : key, 1000, 1000, 2, 0};
			session.applyEffectToPlayer(damage, "large stat damage"); session.updateEffects(1.0f);
			float recorded = skill ? w.stats.skillDamage[key] : w.stats.attrDamage[key];
			int value = skill ? w.stats.skills[key] : w.stats.attributes[key];
			check(skill ? "skill-damage-capped-at-zero" : "attribute-damage-capped-at-zero", recorded == 100.0f && value == 0, recorded);
			session.updateEffects(2.0f);
			check(skill ? "skill-damage-stays-capped" : "attribute-damage-stays-capped",
				(skill ? w.stats.skillDamage[key] : w.stats.attrDamage[key]) == 100.0f, recorded);
			SpellEffect restore = {skill ? 78 : 74, skill ? key : -1, skill ? -1 : key, 100, 100, 1, 0};
			session.applyEffectToPlayer(restore, "restore damaged stat"); session.updateEffects(1.0f);
			check(skill ? "skill-restored-to-full" : "attribute-restored-to-full",
				(skill ? w.stats.skills[key] : w.stats.attributes[key]) == 100, skill ? w.stats.skills[key] : w.stats.attributes[key]);
		}
		reset();
		SpellEffect first = {22, -1, ATTR_STRENGTH, 1000, 1000, 2, 0};
		session.applyEffectToPlayer(first, "first simultaneous damage"); session.applyEffectToPlayer(first, "second simultaneous damage");
		session.updateEffects(2.0f);
		check("simultaneous-damage-cannot-overdraw", w.stats.attrDamage[ATTR_STRENGTH] == 100.0f, w.stats.attrDamage[ATTR_STRENGTH]);
		reset();
		SpellEffect fortify = {79, -1, ATTR_STRENGTH, 50, 50, 20, 0};
		session.applyEffectToPlayer(fortify, "fortified before damage");
		first.min = first.max = 1000; session.applyEffectToPlayer(first, "damage fortified strength"); session.updateEffects(2.0f);
		check("fortified-stat-damage-capped-at-modified-value", w.stats.attrDamage[ATTR_STRENGTH] == 150.0f, w.stats.attrDamage[ATTR_STRENGTH]);
		check("fortify-does-not-resurrect-damaged-stat", w.stats.attributes[ATTR_STRENGTH] == 0, w.stats.attributes[ATTR_STRENGTH]);
		check("damaged-stat-save", w.saveGame("sdmc:/3ds/chaotic-mw3ds-integration/stat-damage.sav"), 0);
		check("damaged-stat-load", w.applySave("sdmc:/3ds/chaotic-mw3ds-integration/stat-damage.sav"), 0);
		check("damaged-fortified-stat-survives-reload", w.stats.attributes[ATTR_STRENGTH] == 0
			&& w.stats.attrDamage[ATTR_STRENGTH] == 150.0f, w.stats.attributes[ATTR_STRENGTH]);
		session.removeEffects(-1, 79, "");
		check("removing-fortify-keeps-damage", w.stats.attributes[ATTR_STRENGTH] == 0, w.stats.attributes[ATTR_STRENGTH]);
		SpellEffect restore = {74, -1, ATTR_STRENGTH, 150, 150, 1, 0};
		session.applyEffectToPlayer(restore, "restore fortified damage"); session.updateEffects(1.0f);
		check("restore-after-fortify-removal", w.stats.attributes[ATTR_STRENGTH] == 100, w.stats.attributes[ATTR_STRENGTH]);
		reset();
		fortify = {83, 8, -1, 50, 50, 20, 0};
		session.applyEffectToPlayer(fortify, "fortified athletics");
		first = {26, 8, -1, 1000, 1000, 2, 0};
		session.applyEffectToPlayer(first, "damage fortified athletics"); session.updateEffects(2.0f);
		check("fortified-skill-damage-cap", w.stats.skillDamage[8] == 150.0f, w.stats.skillDamage[8]);
		check("fortify-does-not-resurrect-damaged-skill", w.stats.skills[8] == 0, w.stats.skills[8]);
		check("damaged-skill-save-reload", w.saveGame("sdmc:/3ds/chaotic-mw3ds-integration/skill-damage.sav")
			&& w.applySave("sdmc:/3ds/chaotic-mw3ds-integration/skill-damage.sav"), 0);
		check("damaged-fortified-skill-survives-reload", w.stats.skills[8] == 0 && w.stats.skillDamage[8] == 150.0f, w.stats.skills[8]);
		reset();
		w.addItem("a1x_bobs", 1);
		check("real-blinding-boots-equipped", session.equipItem((int)w.inventory.size() - 1), 0);
		check("boots-before-damage", w.stats.attributes[ATTR_SPEED] == 300, w.stats.attributes[ATTR_SPEED]);
		first = {22, -1, ATTR_SPEED, 1000, 1000, 2, 0};
		session.applyEffectToPlayer(first, "damage boot-fortified speed"); session.updateEffects(2.0f);
		check("boot-fortified-speed-can-be-damaged-to-zero", w.stats.attrDamage[ATTR_SPEED] == 300.0f
			&& w.stats.attributes[ATTR_SPEED] == 0, w.stats.attributes[ATTR_SPEED]);
		for (auto& item : w.inventory) item.equipped = false;
		w.refreshStats(); check("unequipping-boots-keeps-damage", w.stats.attributes[ATTR_SPEED] == 0, w.stats.attributes[ATTR_SPEED]);
		restore = {74, -1, ATTR_SPEED, 300, 300, 1, 0};
		session.applyEffectToPlayer(restore, "restore boot-fortified damage"); session.updateEffects(1.0f);
		check("restore-after-boots-removal", w.stats.attributes[ATTR_SPEED] == 100, w.stats.attributes[ATTR_SPEED]);
		printf("STATDAMAGE TOTAL %d checks, %d failures\n", checks, failures);
		uiExit(); C2D_Fini(); C3D_Fini(); logExit(); return failures ? 1 : 0;
	}
	if (const char* fixture = getenv("MW3DS_MOVEMENT_FATIGUE_FIXTURE"))
	{
		logInit(); gfxInitDefault(); C3D_Init(C3D_DEFAULT_CMDBUF_SIZE); C2D_Init(4096); uiInit();
		Session session; session.autotest = true;
		if (!session.start(fixture, "Balmora, Guild of Mages", "")) return 2;
		World& w = session.w; w.inventory.clear(); w.refreshStats();
		w.game.gmstNum["ffatiguereturnbase"] = w.game.gmstNum["ffatiguereturnmult"] = 0.0f;
		w.player.feet[0] = -565.5f; w.player.feet[1] = -243.6f; w.player.feet[2] = -246.4f;
		w.player.yaw = w.player.pitch = 0.0f;
		session.update(PlayerInput{}, 0.1f);
		Player start = w.player;
		Cell& cell = w.here(); const u32 originalFlags = cell.flags; const float originalWater = cell.waterZ;
		int failures = 0;
		auto check = [&](const char* name, bool ok, float value) {
			printf("MOVEFATIGUE\t%s\t%d\t%.5f\n", name, ok, (double)value); if (!ok) ++failures;
		};
		struct Result { float fatigue, progress, distance, load; bool swimming, running; };
		auto trial = [&](PlayerInput input, bool water = false, bool knocked = false) {
			w.player = start; w.player.knockTimer = knocked ? 1.0f : 0.0f;
			cell.flags = originalFlags; cell.waterZ = originalWater;
			if (water) { cell.flags |= CELL_WATER; cell.waterZ = start.feet[2] + 120.0f; w.player.swimming = true; }
			w.stats.fatigue = 100.0f; w.stats.skillProgress[8] = 0.0f;
			session.update(input, 0.25f);
			return Result{100.0f - w.stats.fatigue, w.stats.skillProgress[8],
				hypotf(w.player.feet[0] - start.feet[0], w.player.feet[1] - start.feet[1]),
				session.playerLoad, w.player.swimming, session.playerRunning};
		};
		PlayerInput walk = {}; walk.moveY = 1.0f; PlayerInput run = walk; run.fast = true;
		Result a = trial(walk), b = trial(run);
		float runCost = w.game.gmstf("ffatiguerunbase", 5.0f) * 0.25f;
		check("walking-no-run-fatigue", fabsf(a.fatigue) < 0.001f, a.fatigue);
		check("walking-no-athletics-training", a.progress == 0.0f, a.progress);
		check("running-fatigue-rate", fabsf(b.fatigue - runCost) < 0.001f, b.fatigue);
		check("running-trains-athletics", b.progress > 0.0f, b.progress);
		check("running-moves-faster", b.distance > a.distance * 1.7f, b.distance / a.distance);
		PlayerInput partial = run; partial.moveY = 0.5f;
		Result c = trial(partial);
		check("partial-stick-fatigue-scaled", fabsf(c.fatigue - runCost * 0.5f) < 0.001f, c.fatigue);
		PlayerInput sneak = run; sneak.sneak = true;
		c = trial(sneak);
		check("sneak-fatigue-rate", fabsf(c.fatigue - w.game.gmstf("ffatiguesneakbase", 2.0f) * 0.25f) < 0.001f, c.fatigue);
		check("sneak-does-not-train-athletics", c.progress == 0.0f && !c.running, c.progress);
		a = trial(walk, true); b = trial(run, true);
		check("real-swimming-state", a.swimming && b.swimming, a.swimming);
		check("swim-walk-fatigue-rate", fabsf(a.fatigue - w.game.gmstf("ffatigueswimwalkbase", 1.5f) * 0.25f) < 0.001f, a.fatigue);
		check("swim-run-fatigue-rate", fabsf(b.fatigue - w.game.gmstf("ffatigueswimrunbase", 2.5f) * 0.25f) < 0.001f, b.fatigue);
		check("both-swim-speeds-train-athletics", a.progress > 0.0f && b.progress > 0.0f, a.progress);
		check("swim-run-moves-faster", b.distance > a.distance * 1.7f, b.distance / a.distance);
		w.globals["_mw3ds_script_effect_10"] = 10.0f; c = trial(run);
		check("levitation-no-run-fatigue", c.fatigue == 0.0f && !c.running, c.fatigue);
		check("levitation-no-athletics-training", c.progress == 0.0f, c.progress);
		w.globals.erase("_mw3ds_script_effect_10");
		w.globals["_mw3ds_script_effect_45"] = 1.0f; c = trial(run);
		check("paralysis-no-training-or-fatigue", c.fatigue == 0.0f && c.progress == 0.0f && c.distance == 0.0f, c.fatigue);
		w.globals.erase("_mw3ds_script_effect_45"); c = trial(run, false, true);
		check("knocked-down-no-training-or-fatigue", c.fatigue == 0.0f && c.progress == 0.0f && !c.running, c.fatigue);
		const Object* dagger = w.game.object("iron dagger"); if (!dagger || dagger->weight <= 0.0f) return 3;
		float capacity = w.stats.attributes[ATTR_STRENGTH] * w.game.gmstf("fencumbrancestrmult", 5.0f);
		w.addItem("iron dagger", (int)(capacity * 0.5f / dagger->weight)); c = trial(run);
		check("real-carried-load", c.load > 0.4f && c.load <= 0.5f, c.load);
		check("carried-load-fatigue", fabsf(c.fatigue - (w.game.gmstf("ffatiguerunbase", 5.0f)
			+ c.load * w.game.gmstf("ffatiguerunmult", 2.0f)) * 0.25f) < 0.001f, c.fatigue);
		w.addItem("iron dagger", (int)(capacity / dagger->weight) + 1); c = trial(run);
		check("overencumbered-no-training-or-fatigue", c.fatigue == 0.0f && c.progress == 0.0f && c.distance == 0.0f, c.fatigue);
		w.inventory.clear();
		circlePosition stick = {0, 150}, look = {};
		for (int layout = 0; layout < 2; ++layout) for (int swapped = 0; swapped < 2; ++swapped)
		{
			u32 held = layout == CONTROLS_XBOX ? (swapped ? KEY_A : KEY_B) : KEY_ZR;
			PlayerInput input = playerInputFor(mapFaceButtons(held, swapped), 0, stick, look, layout == CONTROLS_XBOX);
			c = trial(input);
			char name[64]; snprintf(name, sizeof(name), "physical-run-layout-%d-swap-%d", layout, swapped);
			check(name, c.running && fabsf(c.fatigue - runCost) < 0.001f && c.progress > 0.0f, c.fatigue);
		}
		cell.flags = originalFlags; cell.waterZ = originalWater;
		uiExit(); C2D_Fini(); C3D_Fini(); logExit(); return failures ? 1 : 0;
	}
	if (const char* fixture = getenv("MW3DS_CONTINUOUS_VFX_FIXTURE"))
	{
		logInit(); gfxInitDefault(); C3D_Init(C3D_DEFAULT_CMDBUF_SIZE); C2D_Init(4096); uiInit(); rendererInit();
		Session session; session.autotest = true;
		if (!session.start(fixture, "Balmora, Guild of Mages", "")) return 2;
		World& w = session.w; w.inventory.clear(); w.refreshStats();
		if (!session.vm.load(w)) return 4;
		session.update(PlayerInput{}, 1.0f / 30.0f);
		int ref = w.findRef("ranis athrys"); if (ref < 0) return 3;
		int failures = 0;
		auto check = [&](const char* name, bool ok) { printf("CONTINUOUSVFX\t%s\t%d\n", name, ok); if (!ok) ++failures; };
		auto count = [&](int effect, int follow) { return std::count_if(session.vfx.begin(), session.vfx.end(),
			[&](const Session::Vfx& v) { return v.effect == effect && v.follow == follow; }); };
		SpellEffect shield = {3, -1, -1, 20, 20, 8, 0};
		session.applyEffectToPlayer(shield, "active shield"); session.updateMagicVfx(0.0f);
		check("shield-attached", count(3, -1) == 1);
		session.updateEffects(2.0f); session.updateMagicVfx(2.0f);
		check("persists-after-one-shot-lifetime", count(3, -1) == 1 && w.effectTotal(3) == 20.0f);
		w.player.feet[0] += 25.0f; session.updateMagicVfx(0.0f);
		bool follows = false;
		for (const auto& visual : session.vfx) if (visual.effect == 3 && visual.follow == -1)
			follows = !memcmp(visual.pos, w.player.feet, sizeof(visual.pos));
		check("follows-player", follows);
		SpellEffect fireShield = {4, -1, -1, 10, 10, 8, 0};
		session.applyEffectToPlayer(fireShield, "second shield"); session.updateMagicVfx(0.0f);
		check("multiple-active-effect-visuals", count(3, -1) == 1 && count(4, -1) == 1);
		for (int frame = 0; frame < 20; ++frame) session.updateMagicVfx(0.0f);
		check("no-per-frame-duplicates", count(3, -1) == 1 && count(4, -1) == 1);
		session.removeEffects(-1, 3, ""); session.updateMagicVfx(0.0f);
		check("dispel-removes-only-its-visual", count(3, -1) == 0 && count(4, -1) == 1);
		session.updateEffects(9.0f); session.updateMagicVfx(9.0f);
		check("expiry-removes-visual", count(4, -1) == 0);
		C3D_RenderTarget* top = C2D_CreateScreenTarget(GFX_TOP, GFX_LEFT);
		RenderCamera camera = {{w.refs[ref].pos[0], w.refs[ref].pos[1] - 200.0f, w.refs[ref].pos[2] + 78.0f}, 0, 0};
		auto render = [&](const char* name) {
			C3D_FrameBegin(0); C2D_TargetClear(top, C2D_Color32(0, 0, 0, 255)); C3D_FrameDrawOn(top);
			rendererDrawWorld(w, camera); session.drawExtras(camera.pos, false); C3D_FrameEnd(0);
			if (const char* shots = getenv("MW3DS_CONTINUOUS_VFX_SHOTS"))
				screenshotSave((std::string(shots) + "/" + name + ".bmp").c_str());
			return nativeTargetChecksum(top, 0, 0, 400, 240);
		};
		u32 withoutShield = render("npc-without-shield");
		shield.range = 2; session.applyEffectToActor(ref, shield, false); session.updateMagicVfx(0.0f);
		check("npc-attached", count(3, ref) == 1);
		session.updateMagicVfx(2.0f);
		check("npc-loop-actually-rendered", render("npc-shield-after-two-seconds") != withoutShield);
		session.removeEffects(ref, 3, ""); session.updateMagicVfx(0.0f);
		check("render-restored-after-dispel", render("npc-shield-dispelled") == withoutShield);
		session.applyEffectToActor(ref, shield, false); session.updateMagicVfx(0.0f);
		w.refs[ref].pos[1] += 20.0f; session.updateMagicVfx(2.0f);
		follows = false;
		for (const auto& visual : session.vfx) if (visual.effect == 3 && visual.follow == ref)
			follows = !memcmp(visual.pos, w.refs[ref].pos, sizeof(visual.pos));
		check("follows-npc", follows);
		session.updateActorEffects(ref, 9.0f); session.updateMagicVfx(9.0f);
		check("npc-expiry-removes-visual", count(3, ref) == 0);
		w.addItem("ebon_plate_cuirass_unique", 1);
		check("real-ebony-mail-equipped", session.equipItem((int)w.inventory.size() - 1));
		session.updateMagicVfx(2.0f); check("constant-equipment-visual", count(3, -1) == 1);
		check("save-equipment", w.saveGame("sdmc:/3ds/chaotic-mw3ds-integration/looping-equipment.sav"));
		session.vfx.clear(); check("load-equipment", w.applySave("sdmc:/3ds/chaotic-mw3ds-integration/looping-equipment.sav"));
		session.updateMagicVfx(0.0f); check("save-load-reconstructs-visual", count(3, -1) == 1);
		for (auto& item : w.inventory) item.equipped = false;
		w.refreshStats(); session.updateMagicVfx(0.0f); check("unequip-removes-visual", count(3, -1) == 0);
		// Cast visuals include each distinct converted model, once each.
		SpellDef mixed; mixed.effects = {shield, fireShield}; session.vfx.clear();
		session.spellVfx(mixed, 0, w.player.feet); check("multi-effect-cast-visuals", session.vfx.size() == 2);
		session.updateMagicVfx(2.0f); check("cast-visuals-still-expire", session.vfx.empty());
		mixed.effects = {shield, shield}; session.spellVfx(mixed, 0, w.player.feet);
		check("duplicate-model-cast-deduplicated", session.vfx.size() == 1);
		uiExit(); C2D_Fini(); C3D_Fini(); logExit(); return failures ? 1 : 0;
	}
	if (const char* fixture = getenv("MW3DS_CHARACTER_MAGIC_FIXTURE"))
	{
		logInit(); gfxInitDefault(); C3D_Init(C3D_DEFAULT_CMDBUF_SIZE); C2D_Init(4096); uiInit();
		Session session; session.autotest = true;
		const char* input = getenv("MW3DS_CHARACTER_MAGIC_INPUT");
		const char* output = getenv("MW3DS_CHARACTER_MAGIC_OUTPUT");
		if (!input || !output || !session.start(fixture, "", input)) return 2;
		World& w = session.w;
		if (!getenv("MW3DS_CHARACTER_MAGIC_VERIFY_ONLY"))
		for (const char* command : { "Player->AddSpell \"levitate\"", "Player->AddSpell \"divine intervention\"",
			"Player->AddSpell \"almsivi intervention\"", "Player->SetAlteration 100", "Player->SetMysticism 100",
			"Player->SetIntelligence 100", "Player->SetWillpower 100", "Player->SetStrength 100",
			"Player->SetAgility 100", "Player->SetEndurance 100", "Player->SetHealth 500",
			"Player->ModCurrentMagicka 10000", "Player->ModCurrentFatigue 10000" })
			printf("CHARMAGIC CONSOLE %s", session.executeConsoleCapture(command).c_str());
		int failures = 0;
		auto verify = [&](const char* phase) {
			bool pools = w.stats.health >= 499.0f && w.stats.healthMax >= 499.0f
				&& w.stats.magicka >= 149.0f && w.stats.fatigue >= 399.0f;
			printf("CHARMAGIC %s pools %d health %.1f/%.1f magicka %.1f/%.1f fatigue %.1f/%.1f\n", phase, pools,
				(double)w.stats.health, (double)w.stats.healthMax, (double)w.stats.magicka, (double)w.stats.magickaMax,
				(double)w.stats.fatigue, (double)w.stats.fatigueMax);
			if (!pools) ++failures;
			for (const char* id : { "levitate", "divine intervention", "almsivi intervention" })
			{
				auto spell = w.game.spells.find(id);
				bool known = std::find(w.stats.spells.begin(), w.stats.spells.end(), id) != w.stats.spells.end();
				int chance = spell == w.game.spells.end() ? 0 : session.castChance(spell->second);
				bool ok = known && chance == 100 && w.stats.magicka >= spell->second.cost;
				printf("CHARMAGIC %s spell %s %d chance %d\n", phase, id, ok, chance);
				if (!ok) ++failures;
			}
		};
		verify("granted");
		if (!w.saveGame(output) || !w.applySave(output)) return 3;
		verify("reloaded");
		uiExit(); C2D_Fini(); C3D_Fini(); logExit();
		return failures ? 1 : 0;
	}
	if (const char* fixture = getenv("MW3DS_MAGIC_VISUAL_FIXTURE"))
	{
		logInit(); gfxInitDefault(); C3D_Init(C3D_DEFAULT_CMDBUF_SIZE); C2D_Init(4096); uiInit(); rendererInit();
		Session session; session.autotest = true;
		if (!session.start(fixture, "Balmora, Guild of Mages", "")) return 2;
		World& w = session.w; w.inventory.clear(); w.refreshStats();
		session.update(PlayerInput{}, 1.0f / 30.0f);
		int ri = w.findRef("ranis athrys");
		if (ri < 0 || !w.actorOf(ri)) return 3;
		C3D_RenderTarget* top = C2D_CreateScreenTarget(GFX_TOP, GFX_LEFT);
		RenderCamera camera = { {w.refs[ri].pos[0], w.refs[ri].pos[1] - 200.0f, w.refs[ri].pos[2] + 78.0f}, 0, 0 };
		bool extras = false;
		int failures = 0;
		auto check = [&](const char* name, bool ok, float value) {
			printf("MAGICVISUAL\t%s\t%d\t%.4f\n", name, ok, (double)value); if (!ok) ++failures;
		};
		auto render = [&](const char* name) {
			C3D_FrameBegin(0); C2D_TargetClear(top, C2D_Color32(0, 0, 0, 255)); C3D_FrameDrawOn(top);
			rendererDrawWorld(w, camera); if (extras) session.drawExtras(camera.pos, false); C3D_FrameEnd(0);
			if (const char* folder = getenv("MW3DS_MAGIC_VISUAL_SHOTS"))
				screenshotSave((std::string(folder) + "/" + name + ".bmp").c_str());
			return nativeTargetChecksum(top, 80, 10, 240, 220);
		};
		u32 opaque = render("npc-opaque");
		for (int magnitude : {10, 50, 100, 200})
		{
			session.removeEffects(ri, 40, "");
			SpellEffect effect = {40, -1, -1, magnitude, magnitude, 8, 1};
			session.applyEffectToActor(ri, effect, false);
			float expected = magnitude == 10 ? 0.75f : magnitude == 50 ? 0.5f : 0.25f;
			check("npc-chameleon-opacity", fabsf(rendererActorOpacity(w, ri) - expected) < 0.001f, rendererActorOpacity(w, ri));
			u32 image = render(("npc-chameleon-" + std::to_string(magnitude)).c_str());
			check("npc-chameleon-rendered", image != opaque, (float)image);
			float query = -1;
			bool called = scriptConsoleCall(w, session, "GetChameleon", w.refs[ri].id, {}, ri, &query);
			check("npc-script-chameleon", called && query == magnitude, query);
		}
		session.removeEffects(ri, 40, "");
		SpellEffect invisibility = {39, -1, -1, 1, 1, 8, 1};
		session.applyEffectToActor(ri, invisibility, false);
		check("npc-invisibility-opacity", fabsf(rendererActorOpacity(w, ri) - 0.05f) < 0.001f, rendererActorOpacity(w, ri));
		check("npc-invisibility-rendered", render("npc-invisible") != opaque, 0);
		session.updateActorEffects(ri, 9.0f);
		check("npc-opacity-restored", rendererActorOpacity(w, ri) == 1.0f && render("npc-restored") == opaque, rendererActorOpacity(w, ri));
		invisibility.range = 0; session.applyEffectToPlayer(invisibility, "visibility check");
		check("player-invisibility-opacity", rendererActorOpacity(w) == 0.25f, rendererActorOpacity(w));
		SpellEffect chameleon = {40, -1, -1, 50, 50, 8, 0};
		session.applyEffectToPlayer(chameleon, "visibility check");
		check("player-combined-opacity", rendererActorOpacity(w) == 0.125f, rendererActorOpacity(w));
		float query = -1;
		bool called = scriptConsoleCall(w, session, "GetChameleon", "Player", {}, -1, &query);
		check("player-script-chameleon", called && query == 50.0f, query);
		session.updateEffects(9.0f);
		check("player-opacity-restored", rendererActorOpacity(w) == 1.0f, rendererActorOpacity(w));
		if (!session.vm.load(w)) return 5;
		w.addItem("iron dagger", 1); session.equipItem((int)w.inventory.size() - 1);
		session.weaponDrawn = true; session.thirdPerson = true;
		session.viewModelUpdate(PlayerInput{}, 1.0f);
		check("player-models-ready", session.body.ready && session.vm.ready && session.vm.visible, 0);
		extras = true;
		for (bool third : {true, false})
		{
			session.thirdPerson = third;
			const char* prefix = third ? "body" : "arms";
			camera = {{w.player.feet[0], w.player.feet[1] - (third ? 190.0f : 0.0f),
				w.player.feet[2] + (third ? 78.0f : PLAYER_EYE_HEIGHT)}, 0, 0};
			w.player.yaw = w.player.pitch = 0;
			session.body.update(w, 0.0f, 0.0f, false, false, true, BodyAct{});
			u32 solid = render((std::string(prefix) + "-opaque").c_str());
			session.applyEffectToPlayer(chameleon, "player visibility check");
			check(third ? "body-chameleon-rendered" : "arms-chameleon-rendered",
				render((std::string(prefix) + "-chameleon").c_str()) != solid, 0);
			session.removeEffects(-1, 40, "");
			session.applyEffectToPlayer(invisibility, "player visibility check");
			check(third ? "body-invisibility-rendered" : "arms-invisibility-rendered",
				render((std::string(prefix) + "-invisible").c_str()) != solid, 0);
			session.removeEffects(-1, 39, "");
			check(third ? "body-restored-rendered" : "arms-restored-rendered",
				render((std::string(prefix) + "-restored").c_str()) == solid, 0);
		}
		logExit(); return failures ? 4 : 0;
	}
	if (const char* fixture = getenv("MW3DS_VOICE_COVERAGE_FIXTURE"))
	{
		setvbuf(stdout, nullptr, _IONBF, 0);
		logInit(); gfxInitDefault(); C3D_Init(C3D_DEFAULT_CMDBUF_SIZE); C2D_Init(4096); uiInit(); audioInit(fixture);
		Session session; session.w.time = 40.0f;
		session.w.game.voices["vo\\aiv\\present.mp3"] = "present.snd";
		session.say(-1, "Vo/AIV/present.mp3", "present");
		int channel = session.uiVoiceChannel;
		float until = session.subtitleUntil;
		session.say(-1, "Vo/AIV/Creature/dwarven ghost_radac/15051289481993827866.mp3", "");
		bool preserved = channel >= 0 && session.uiVoiceChannel == channel
			&& session.subtitle == "present" && session.subtitleUntil == until;
		printf("VOICECOVERAGE\toptional_gap_preserves_voice\t%d\n", preserved);
		session.say(-1, "Vo/ordinary-missing.mp3", "ordinary");
		session.w.game.voices["vo\\aiv\\broken.mp3"] = "broken.snd";
		session.say(-1, "Vo/AIV/broken.mp3", "broken");
		Topic topic; Info info; info.id = "caption-check"; info.text = "The spoken response stays readable.";
		topic.infos.push_back(info); session.w.game.topics.push_back(topic);
		session.w.game.voices["vo\\aiv\\caption-check.mp3"] = "present.snd";
		session.say(-1, "Vo/AIV/caption-check.mp3", "");
		bool caption = session.subtitle == info.text && session.subtitleUntil >= session.w.time + 3.0f;
		printf("VOICECOVERAGE\tinfo_text_with_voice\t%d\n", caption);
		session.dlg.open = true; session.dlg.ref = -1;
		session.dlg.history.push_back({"Greeting", "A legacy script keeps the dialogue text."});
		session.say(-1, "Vo/AIV/present.mp3", "");
		bool legacy = session.subtitle == session.dlg.history.back().text;
		printf("VOICECOVERAGE\tlegacy_dialogue_text\t%d\n", legacy);
		session.dlg.open = false; session.hudVisible = false; session.w.current = -1;
		C3D_RenderTarget* top = C2D_CreateScreenTarget(GFX_TOP, GFX_LEFT);
		auto render = [&]() {
			C3D_FrameBegin(0); C2D_TargetClear(top, C2D_Color32(0, 0, 0, 255)); C3D_FrameDrawOn(top);
			session.drawTop(); C3D_FrameEnd(0); return nativeTargetChecksum(top, 0, 160, 400, 80);
		};
		u32 visible = render(); float expiry = session.subtitleUntil;
		session.subtitleUntil = session.w.time; u32 hidden = render(); session.subtitleUntil = expiry;
		bool hud = visible != hidden;
		printf("VOICECOVERAGE\tcaptions_with_hidden_hud\t%d\n", hud);
		session.screen = SCR_INVENTORY; visible = render(); session.subtitleUntil = session.w.time; hidden = render();
		bool inventory = visible != hidden;
		printf("VOICECOVERAGE\tcaptions_in_inventory\t%d\n", inventory);
		session.say(-1, "VO//AIV//present.mp3", "normalized voice");
		bool normalized = session.uiVoiceChannel >= 0 && session.subtitle == "normalized voice";
		printf("VOICECOVERAGE\tseparator_alias_plays\t%d\n", normalized);
		audioExit(); uiExit(); C2D_Fini(); C3D_Fini(); logExit();
		return preserved && caption && legacy && hud && inventory && normalized ? 0 : 3;
	}
	if (const char* fixture = getenv("MW3DS_EQUIPMENT_EFFECTS_FIXTURE"))
	{
		logInit(); gfxInitDefault(); C3D_Init(C3D_DEFAULT_CMDBUF_SIZE); C2D_Init(4096); uiInit();
		Session session; session.autotest = true;
		if (!session.start(fixture, "Balmora, Guild of Mages", "")) return 2;
		World& w = session.w; w.inventory.clear(); w.refreshStats();
		int failures = 0;
		auto check = [&](const char* name, bool ok, float value) {
			printf("EQUIPMENT\t%s\t%d\t%.4f\n", name, ok, (double)value); if (!ok) ++failures;
		};
		auto itemIndex = [&](const std::string& id) {
			for (size_t i = 0; i < w.inventory.size(); ++i) if (lower(w.inventory[i].id) == lower(id)) return (int)i;
			return -1;
		};
		auto equip = [&](const std::string& id) {
			int index = itemIndex(id); if (index < 0) { w.addItem(id, 1); index = itemIndex(id); }
			bool ok = index >= 0 && session.equipItem(index); check(id.c_str(), ok, index); return index;
		};
		auto unequip = [&](const std::string& id) {
			int index = itemIndex(id); if (index >= 0) w.inventory[index].equipped = false;
			w.refreshStats();
		};
		int baseSpeed = w.stats.attributes[ATTR_SPEED];
		const char* boots[] = { "a1x_bobs", "a1x_bobs1", "a1x_bobs2", "a1x_bobs3", "boots of blinding speed[unique]", "boots of blinding speed_x" };
		for (const char* id : boots)
		{
			equip(id);
			check("speed-plus-200", w.stats.attributes[ATTR_SPEED] == baseSpeed + 200, w.stats.attributes[ATTR_SPEED]);
			check("blind-applied", w.effectTotal(47) >= 99.0f && w.effectTotal(47) <= 100.0f, w.effectTotal(47));
			w.refreshStats(); check("no-double-fortify", w.stats.attributes[ATTR_SPEED] == baseSpeed + 200, w.stats.attributes[ATTR_SPEED]);
			unequip(id); check("removed-speed", w.stats.attributes[ATTR_SPEED] == baseSpeed, w.stats.attributes[ATTR_SPEED]);
			check("removed-blind", w.effectTotal(47) == 0.0f, w.effectTotal(47));
		}
		equip("helseth's ring"); check("ring-resist", w.effectTotal(93) >= 100.0f, w.effectTotal(93));
		equip("a1x_bobs"); check("ring-blocks-blind", w.effectTotal(47) == 0.0f, w.effectTotal(47));
		unequip("helseth's ring"); check("resistance-sampled-on-equip", w.effectTotal(47) == 0.0f, w.effectTotal(47));
		check("save-resisted", w.saveGame("sdmc:/3ds/chaotic-mw3ds-integration/equipment-resisted.sav"), 0);
		check("load-resisted", w.applySave("sdmc:/3ds/chaotic-mw3ds-integration/equipment-resisted.sav"), 0);
		check("saved-resistance-preserved", w.effectTotal(47) == 0.0f, w.effectTotal(47));
		unequip("a1x_bobs"); equip("a1x_bobs");
		check("reequip-without-ring-blinds", w.effectTotal(47) >= 99.0f, w.effectTotal(47));
		check("save-blind", w.saveGame("sdmc:/3ds/chaotic-mw3ds-integration/equipment-blind.sav"), 0);
		check("load-blind", w.applySave("sdmc:/3ds/chaotic-mw3ds-integration/equipment-blind.sav"), 0);
		check("saved-blind-preserved", w.effectTotal(47) >= 99.0f, w.effectTotal(47));
		check("saved-speed-preserved", w.stats.attributes[ATTR_SPEED] == baseSpeed + 200, w.stats.attributes[ATTR_SPEED]);
		unequip("a1x_bobs");
		// The currently installed SD pack and old saves have no equipment
		// resistance cache and may predate the modular pack capability flag.
		w.game.espSwitches = false;
		equip("helseth's ring"); equip("a1x_bobs");
		for (InventoryItem& item : w.inventory) { item.constantKey.clear(); item.constantEffects.clear(); }
		w.refreshStats();
		check("legacy-save-ring-protects", w.effectTotal(47) == 0.0f, w.effectTotal(47));
		check("legacy-pack-speed", w.stats.attributes[ATTR_SPEED] == baseSpeed + 200, w.stats.attributes[ATTR_SPEED]);
		unequip("helseth's ring"); unequip("a1x_bobs"); equip("a1x_bobs"); equip("a1x_bobs1");
		check("one-foot-slot", w.stats.attributes[ATTR_SPEED] == baseSpeed + 200, w.stats.attributes[ATTR_SPEED]);
		unequip("a1x_bobs1");
		check("replaced-equipment-removed", w.stats.attributes[ATTR_SPEED] == baseSpeed && w.effectTotal(47) == 0.0f, w.stats.attributes[ATTR_SPEED]);
		SpellEffect blind = { 47, -1, -1, 100, 100, 10, 0 };
		session.applyEffectToPlayer(blind, "Equipment regression spell");
		check("spell-blind", w.effectTotal(47) >= 99.0f, w.effectTotal(47));
		session.updateEffects(11.0f); check("spell-blind-expires", w.effectTotal(47) == 0.0f, w.effectTotal(47));
		// Exercise the exact shared 3DS mapping, physical face-label swap, and
		// collision movement with identical stick input and a flat empty scene.
		circlePosition stick = { 0, 150 }, look = {};
		for (int layout = 0; layout < 2; ++layout) for (int swapped = 0; swapped < 2; ++swapped)
		{
			u32 physicalRun = layout == CONTROLS_XBOX ? (swapped ? KEY_A : KEY_B) : KEY_ZR;
			PlayerInput walk = playerInputFor(0, 0, stick, look, layout == CONTROLS_XBOX);
			PlayerInput run = playerInputFor(mapFaceButtons(physicalRun, swapped), 0, stick, look, layout == CONTROLS_XBOX);
			Player p; p.onGround = true; p.walkSpeed = session.walkSpeedFor(baseSpeed); p.runSpeed = session.runSpeedFor(baseSpeed, 25);
			p.feet[0] = p.feet[1] = p.feet[2] = p.yaw = p.pitch = 0.0f;
			Player q = p; Scene empty;
			playerUpdate(p, empty, walk, 0.1f); playerUpdate(q, empty, run, 0.1f);
			char name[64]; snprintf(name, sizeof(name), "run-layout-%d-swap-%d", layout, swapped);
			check(name, !walk.fast && run.fast && !run.jump && q.feet[1] > p.feet[1] * 1.7f, q.feet[1] / p.feet[1]);
		}
		uiExit(); C2D_Fini(); C3D_Fini();
		return failures ? 1 : 0;
	}
	if (const char* fixture = getenv("MW3DS_FIRSTPERSON_MEDIA_FIXTURE"))
	{
		logInit(); linearLockInit();
		std::unordered_set<std::string> disabled;
		if (const char* value = getenv("MW3DS_DISABLED_ESP_IDS"))
		{
			std::string ids = value;
			for (size_t start = 0; start < ids.size(); )
			{
				size_t stop = ids.find(',', start);
				disabled.insert(ids.substr(start, stop - start));
				start = stop == std::string::npos ? ids.size() : stop + 1;
			}
		}
		for (int pass = 0; pass < 3; ++pass)
		{
			World world; world.dataDir = fixture;
			if (!gameLoad(world.game, (std::string(fixture) + "/game.json").c_str(), pass == 1 ? disabled : std::unordered_set<std::string>{})) return 2;
			ViewModel vm;
			bool human = vm.load(world);
			printf("FPRIG\t%d\t%d\t%u\n", pass, human ? 1 : 0, human ? (unsigned)vm.set.skeletons[0].bones.size() : 0);
			Skeleton empty;
			auto attachment = [&](const std::string& item, const char* kind, int slot, int sex, const std::string& name) {
				FpPiece* piece = name.empty() ? nullptr : fpLoadPiece(world, human ? vm.set.skeletons[0] : empty, name);
				unsigned vertices = 0, indices = 0, checksum = 0;
				if (piece) for (const auto& mesh : piece->meshes)
				{
					vertices += mesh.numVerts; indices += mesh.numIndices;
					const unsigned char* bytes = (const unsigned char*)mesh.verts;
					for (size_t i = 0; i < mesh.numVerts * 24u; ++i) checksum = (checksum ^ bytes[i]) * 16777619u;
				}
				printf("FPATTACH\t%d\t%s\t%s\t%d\t%d\t%s\t%u\t%u\t%u\n", pass, item.c_str(), kind, slot, sex, name.c_str(), vertices, indices, checksum);
				fpFreePiece(world, piece);
			};
			for (const auto& entry : world.game.firstPerson.items)
			{
				printf("FPITEM\t%d\t%s\t%s\t%u\n", pass, entry.first.c_str(), entry.second.model.c_str(), (unsigned)entry.second.slots.size());
				attachment(entry.first, "model", -1, 0, entry.second.model);
				for (const auto& slot : entry.second.slots)
				{
					attachment(entry.first, "first", slot.first, 0, slot.second.first);
					attachment(entry.first, "first", slot.first, 1, slot.second.second);
				}
			}
			for (const auto& entry : world.game.firstPerson.third.items)
				for (const auto& slot : entry.second)
				{
					printf("FPTHIRD\t%d\t%s\t%d\t%s\t%s\n", pass, entry.first.c_str(), slot.first, slot.second.first.c_str(), slot.second.second.c_str());
					attachment(entry.first, "third", slot.first, 0, slot.second.first);
					attachment(entry.first, "third", slot.first, 1, slot.second.second);
				}
			for (int sex = 0; sex < 2; ++sex)
			{
				for (const auto& race : world.game.firstPerson.races[sex])
					for (const auto& slot : race.second) attachment(race.first, "skin-first", slot.first, sex, slot.second);
				for (const auto& race : world.game.firstPerson.third.races[sex])
					for (const auto& slot : race.second) attachment(race.first, "skin-third", slot.first, sex, slot.second);
				for (const auto& race : world.game.firstPerson.third.heads[sex])
					for (const auto& choice : race.second) attachment(race.first + ":" + choice.first, "head", 0, sex, choice.second);
				for (const auto& race : world.game.firstPerson.third.hairs[sex])
					for (const auto& choice : race.second) attachment(race.first + ":" + choice.first, "hair", 1, sex, choice.second);
			}
			for (const auto& entry : world.game.firstPerson.selectedFiles)
			{
				if (entry.first.substr(entry.first.size() - 4) == ".skl")
				{
					std::vector<Skeleton> rigs;
					if (!entry.second.empty() && !skeletonsLoadInto((std::string(fixture) + "/fp/" + entry.second).c_str(), rigs)) return 3;
					double sum = 0;
					for (const auto& rig : rigs) for (const auto& track : rig.tracks)
						for (const auto& key : track.trans) sum += key.t + (double)key.x + key.y + key.z;
					printf("FPSKELETON\t%d\t%s\t%s\t%u\t%u\t%.8f\n", pass, entry.first.c_str(), entry.second.c_str(),
						rigs.empty() ? 0 : (unsigned)rigs[0].bones.size(), rigs.empty() ? 0 : (unsigned)rigs[0].groups.size(), sum);
					continue;
				}
				FpPiece* piece = fpLoadPiece(world, human ? vm.set.skeletons[0] : empty, entry.first.substr(0, entry.first.size() - 4));
				unsigned vertices = 0, indices = 0;
				if (piece) for (const auto& mesh : piece->meshes) { vertices += mesh.numVerts; indices += mesh.numIndices; }
				printf("FPMEDIA\t%d\t%s\t%s\t%u\t%u\n", pass, entry.first.c_str(), entry.second.c_str(), vertices, indices);
				fpFreePiece(world, piece);
			}
			vm.free(world); linearRetire();
		}
		return 0;
	}
	if (const char* fixture = getenv("MW3DS_STREAM_ADMISSION_FIXTURE"))
	{
		logInit(); linearLockInit();
		const size_t mb = 1024 * 1024;
		if (!cellReadPrefersLinear(83728 * 1024, 9072 * 1024, 1705480)
			|| cellReadPrefersLinear(75 * mb, 9072 * 1024, 1705480)
			|| cellReadPrefersLinear(83 * mb, 1705480 * 2 + 2 * mb - 1, 1705480)
			|| cellReadPrefersLinear(83 * mb, 16 * mb, 0)
			|| cellReadPrefersLinear(83 * mb, 16 * mb, UINT32_MAX)) return 9;
		if (!exteriorStreamFits(75832 * 1024, __ctru_heap_size, 9009 * 1024, 1299248, 65536)
			|| exteriorStreamFits(75832 * 1024, __ctru_heap_size, mb, 1299248, 65536)
			|| exteriorStreamFits(__ctru_heap_size - mb, __ctru_heap_size, 16 * mb, 1299248, 65536)
			|| exteriorStreamFits(0, __ctru_heap_size, 16 * mb, UINT32_MAX, UINT32_MAX)) return 10;
		for (int blocked = 0; blocked < 2; ++blocked)
		{
			World world;
			if (!world.load(fixture, "Balmora")) return 11;
			world.player.feet[0] = -23827; world.player.feet[1] = -16177; world.player.feet[2] = 504;
			for (int tick = 0; tick < 12 && world.loaded.size() < 6; ++tick) world.streamExterior(false);
			if (world.loaded.size() != 6) return 12;
			int blockedIndex = -1;
			if (blocked)
				for (int x = -4; x <= -2 && blockedIndex < 0; ++x)
					for (int y = -3; y <= -1 && blockedIndex < 0; ++y)
					{
						int index = world.gridCell(x, y);
						if (!world.cells[index].live)
						{
							blockedIndex = index;
							world.cells[index].streamFootprintReady = true;
							world.cells[index].streamCellBytes = 64 * mb;
						}
					}
			const size_t free = linearSpaceFree();
			if (free <= 9009 * 1024) return 13;
			void* pressure = lockedLinearAlloc(free - 9009 * 1024);
			if (!pressure) return 14;
			for (int tick = 0; tick < 18; ++tick) world.streamExterior(false);
			printf("STREAMADMISSION blocked=%d cells=%u free=%lu KB southwest=%d\n", blocked,
				(unsigned)world.loaded.size(), (unsigned long)(linearSpaceFree() / 1024),
				world.cells[world.gridCell(-4, -3)].live ? 1 : 0);
			const bool ok = world.loaded.size() == (blocked ? 8u : 9u)
				&& (!blocked || !world.cells[blockedIndex].live);
			lockedLinearFree(pressure); world.freeAll(); linearRetire();
			if (!ok) return 15;
		}
		puts("STREAMADMISSION PASS: live 9009 KB case, complete 3x3, smaller neighbours bypass a blocked cell, heap/linear reserves and overflow");
		return 0;
	}

	if (getenv("MW3DS_STREAM_REF_RETENTION_FIXTURE"))
	{
		logInit();
		World world;
		world.useTick = 20;
		for (int i = 0; i < 6; ++i)
		{
			LevelCell cell;
			cell.file = "stream_" + std::to_string(i);
			cell.refsLoaded = true; cell.refBase = i; cell.refCount = 1; cell.lastUsed = i + 1;
			cell.pathBase = i; cell.pathCount = 1;
			world.cells.push_back(cell);
			Ref ref; ref.id = ref.idLower = "stream_ref_" + std::to_string(i); ref.cell = i;
			world.refs.push_back(ref);
			PathPoint point; point.cell = i; world.pathPoints.push_back(point);
		}
		StreamJob job{}; job.index = 3;
		world.streamJob = &job;
		int dropped = world.evictCells(0, [](int) { return false; });
		world.streamJob = nullptr;
		if (dropped != 5 || !world.cells[3].refsLoaded || world.refs[3].idLower != "stream_ref_3"
			|| world.pathPoints[3].cell != 3) return 2;
		// The worker finishing is not integration: its references are still needed.
		job.done = true; world.streamJob = &job; world.useTick += 3;
		dropped = world.evictCells(0, [](int) { return false; });
		world.streamJob = nullptr;
		if (dropped != 0 || !world.cells[3].refsLoaded || world.pathPoints[3].cell != 3) return 3;
		// A canceled/discarded job releases the pin, allowing normal reclamation.
		if (world.evictCells(0, [](int) { return false; }) != 1 || world.refsInMemory() != 0
			|| world.pathPoints[3].cell != -1) return 4;
		puts("STREAMREFS PASS: running and finished jobs retain references/path points; other cells evict; canceled jobs release");
		return 0;
	}
	if (getenv("MW3DS_REF_CACHE_FIXTURE"))
	{
		logInit();
		World world;
		world.useTick = 20;
		for (int i = 0; i < 6; ++i)
		{
			LevelCell cell;
			cell.file = "cache_" + std::to_string(i);
			cell.refsLoaded = true; cell.refBase = i; cell.refCount = 1; cell.lastUsed = i + 1;
			world.cells.push_back(cell);
			Ref ref; ref.id = ref.idLower = "cache_ref_" + std::to_string(i); ref.cell = i;
			world.refs.push_back(ref);
		}
		world.refs[1].enabled = false;
		ScriptInstance script; script.target = 2; script.running = true;
		world.scripts.push_back(script);
		// Both visible and disabled named targets are live script dependencies.
		if (world.findRefAnywhere("CACHE_REF_0") != 0 || world.findRefAnywhere("cache_ref_1") != 1) return 2;
		int dropped = world.evictCells(0, [](int) { return false; });
		if (dropped != 3 || !world.cells[0].refsLoaded || !world.cells[1].refsLoaded || !world.cells[2].refsLoaded) return 3;
		// A later lookup refreshes the same cell without reading it again. Once
		// those accesses stop, normal pressure can reclaim it and its state.
		world.useTick += 3;
		if (world.findRefAnywhere("cache_ref_0") != 0) return 4;
		if (world.evictCells(0, [](int) { return false; }) != 1 || world.cells[1].refsLoaded) return 5;
		world.scripts[0].running = false;
		world.useTick += 3;
		if (world.evictCells(0, [](int) { return false; }) != 2 || world.refsInMemory() != 0) return 6;
		puts("REFCACHE PASS: named visible/disabled targets refresh, running script contexts survive pressure, stopped/unused targets expire");
		return 0;
	}
	if (getenv("MW3DS_NEIGHBOUR_RETENTION_FIXTURE"))
	{
		World world;
		for (int x = -4; x <= -2; ++x)
			for (int y = -3; y <= -1; ++y)
			{
				LevelCell cell;
				cell.gx = x; cell.gy = y; cell.refsLoaded = true;
				cell.refBase = 0; cell.refCount = 0;
				cell.live = new LoadedCell(); cell.live->index = (int)world.cells.size();
				world.gridIndex[((long long)x << 32) ^ (unsigned)y] = (int)world.cells.size();
				world.loaded.push_back(cell.live); world.cells.push_back(std::move(cell));
			}
		world.current = world.gridCell(-3, -2);
		world.player.feet[0] = -20480; world.player.feet[1] = -12288;
		for (int turn = 0; turn < 100; ++turn)
		{
			world.player.yaw = turn * 1.6f;
			world.streamExterior(false);
			if (world.loaded.size() != 9) return 2;
			for (const auto& cell : world.cells) if (!cell.live) return 3;
		}
		world.freeAll();
		puts("NEIGHBOURRETENTION PASS: complete 3x3 survives 100 rapid camera turns");
		return 0;
	}
	if (getenv("MW3DS_CONSOLE_CAPTURE_FIXTURE"))
	{
		Session session;
		session.w.player.feet[0] = 123;
		for (int i = 0; i < 40; ++i)
		{
			std::string result = session.executeConsoleCapture("getpos");
			if (result.find("Position: 123") == std::string::npos || result.size() > 900) return 2;
		}
		if (session.consoleLines.size() != 32 || session.consoleLinesWritten != 80) return 3;
		puts("CONSOLECAPTURE PASS: 40 commands retain results through history rollover");
		return 0;
	}
	if (const char* fixture = getenv("MW3DS_DISTANT_FIXTURE"))
	{
		logInit();
		int gx = -3, gy = -3;
		int sampleX = 4, sampleY = 4;
		if (const char* xy = getenv("MW3DS_DISTANT_XY"))
			sscanf(xy, "%d,%d", &gx, &gy);
		if (const char* xy = getenv("MW3DS_DISTANT_SAMPLE"))
			sscanf(xy, "%d,%d", &sampleX, &sampleY);
		if (sampleX < 0 || sampleX > 8 || sampleY < 0 || sampleY > 8)
			return 2;
		std::unordered_set<std::string> disabled;
		if (const char* names = getenv("MW3DS_DISABLED_ESP_IDS"))
		{
			std::string list = names;
			for (size_t start = 0; start < list.size(); )
			{
				size_t end = list.find(',', start);
				disabled.insert(list.substr(start, end - start));
				start = end == std::string::npos ? list.size() : end + 1;
			}
		}
		struct PackedDistantVertex { s16 x, y, z, w, u, v; u8 r, g, b, a; };
		static_assert(sizeof(PackedDistantVertex) == 16, "distant vertex layout changed");
		const bool verifyLandMedia = getenv("MW3DS_LAND_MEDIA_FIXTURE") != nullptr;
		for (int pass = 0; pass < 3; pass++)
		{
			GameData game;
			std::string path = std::string(fixture) + "/game.json";
			if (!gameLoad(game, path.c_str(), pass == 1 ? disabled : std::unordered_set<std::string>{}) ||
				!distantLoad(fixture) || !distantSelect(fixture, game))
				return 2;
			for (int step = 0; step < (verifyLandMedia ? 9 : 1); ++step)
				distantUpdate(gx, gy, verifyLandMedia ? 1 : 0);
			for (const DistantCell& cell : distantCells())
				if ((cell.gx == gx && cell.gy == gy) || verifyLandMedia)
				{
				const auto* vertex = (const PackedDistantVertex*)cell.batch.verts;
				const auto& center = vertex[sampleY * 9 + sampleX];
				printf("DISTANT\t%d\t%d\t%d\t%d\t%d\t%d\t%d\n", pass, center.z,
					center.r, center.g, center.b, gx, gy);
				if (cell.statics.numIndices)
				{
					const auto* first = (const PackedDistantVertex*)cell.statics.verts;
					printf("DISTANTSTATIC\t%d\t%u\t%u\t%d\n", pass,
						(unsigned)cell.statics.numVerts, (unsigned)cell.statics.numIndices, first->x);
				}
				else
					printf("DISTANTSTATIC\t%d\t0\t0\t0\n", pass);
				unsigned checksum = 2166136261u;
				if (cell.statics.numIndices)
				{
					const unsigned char* bytes = (const unsigned char*)cell.statics.verts;
					for (size_t k = 0; k < cell.statics.numVerts * sizeof(PackedDistantVertex); ++k)
						checksum = (checksum ^ bytes[k]) * 16777619u;
					bytes = (const unsigned char*)cell.statics.indices;
					for (size_t k = 0; k < cell.statics.numIndices * sizeof(u16); ++k)
						checksum = (checksum ^ bytes[k]) * 16777619u;
				}
				printf("DISTANTSTATICDATA\t%d\t%u\t%u\t%u\n", pass,
					(unsigned)cell.statics.numVerts, (unsigned)cell.statics.numIndices, checksum);
				if (verifyLandMedia)
				{
					checksum = 2166136261u;
					const unsigned char* bytes = (const unsigned char*)cell.batch.verts;
					for (size_t k = 0; k < 81 * sizeof(PackedDistantVertex); ++k)
						checksum = (checksum ^ bytes[k]) * 16777619u;
					printf("LANDGRID\t%d\t%d\t%d\t%u\n", pass, cell.gx, cell.gy, checksum);
				}
			}
			if (verifyLandMedia)
			{
				for (const auto& choice : game.distantTerrainFiles)
					printf("LANDSELECT\t%d\t%s\t%s\n", pass, choice.first.c_str(), choice.second.c_str());
				for (const MapPatch& patch : game.map.patches)
					for (int detail = 0; detail < 2; ++detail)
					{
						const MapPatchImage& image = detail ? patch.detail : patch.base;
						if (image.file.empty()) continue;
						printf("LANDMAP\t%d\t%s\t%d\t%s\t%d\t%d\t%d\t%d\t%d\t%d\n", pass, patch.cell.c_str(), detail,
							image.file.c_str(), image.x, image.y, image.w, image.h, image.texWidth, image.texHeight);
						if (getenv("MW3DS_LAND_MEDIA_TEXDATA"))
						{
							C3D_Tex texture{};
							std::string file = image.file.rfind("map_v_media_", 0) == 0 ? shardedPath(fixture, "land", image.file)
								: std::string(fixture) + "/" + image.file;
							if (!texImportFile(&texture, file.c_str()) || !texture.data) return 6;
							unsigned checksum = 2166136261u;
							const unsigned char* bytes = (const unsigned char*)texture.data;
							for (size_t k = 0; k < texture.size; ++k) checksum = (checksum ^ bytes[k]) * 16777619u;
							printf("LANDMAPTEX\t%d\t%s\t%d\t%u\t%u\t%u\n", pass, patch.cell.c_str(), detail,
								(unsigned)texture.width, (unsigned)texture.height, checksum);
							C3D_TexDelete(&texture);
						}
					}
			}
		}
		distantFree();
		return 0;
	}
	if (const char* fixture = getenv("MW3DS_ASYNC_SHOT_FIXTURE"))
	{
		auto begin = std::chrono::steady_clock::now();
		if (!screenshotSaveAsyncStart(fixture)) return 2;
		if (screenshotSaveAsyncStart(fixture)) return 3;
		auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - begin).count();
		if (elapsed > 150) return 4;
		char path[180]; bool saved = false;
		int ticks = 0;
		while (!screenshotSaveAsyncPoll(path, sizeof(path), &saved))
		{
			++ticks;
			if (ticks > 4000) return 5;
			std::this_thread::sleep_for(std::chrono::milliseconds(1));
		}
		if (!saved || strcmp(path, fixture) || ticks < 10) return 6;
		if (screenshotSaveAsyncPoll(path, sizeof(path), &saved)) return 7;
		if (!screenshotSaveAsyncStart(fixture)) return 8;
		screenshotSaveAsyncFinish();
		if (screenshotSaveAsyncPoll(path, sizeof(path), &saved)) return 9;
		printf("ASYNCSHOT\t%lld\t%d\tPASS\n", (long long)elapsed, ticks);
		return 0;
	}
	if (const char* fixture = getenv("MW3DS_SCRIPT_TOGGLE_FIXTURE"))
	{
		logInit();
		World world;
		world.dataDir = fixture;
		LevelCell cell;
		cell.file = "test_toggle";
		world.cells.push_back(cell);
		world.game.objects["ex_hlaalu_wall_01"].type = "STAT";
		if (!world.ensureRefs(0) || world.refs.size() != 1) return 2;
		LoadedCell live;
		live.index = 0;
		world.cells[0].live = &live;
		if (!cellLoad(live.cell, fixture, "test_toggle.cel", world.textures)) return 3;
		Ref& ref = world.refs[0];
		if (ref.ranges.empty() || !ref.colCount || !ref.visible()) return 4;
		std::vector<u16> render;
		for (const auto& range : ref.ranges)
		{
			const CellBatch& batch = live.cell.batches[range.batch];
			render.insert(render.end(), batch.indices + range.first, batch.indices + range.first + range.count);
		}
		std::vector<u32> collision(live.cell.collision.tris.begin() + ref.colFirst * 3,
			live.cell.collision.tris.begin() + (ref.colFirst + ref.colCount) * 3);
		world.setEnabled(0, false);
		if (ref.visible() || ref.savedIndices != render || ref.savedCol != collision) return 5;
		for (const auto& range : ref.ranges)
		{
			const CellBatch& batch = live.cell.batches[range.batch];
			for (u32 i = 0; i < range.count; i++)
				if (batch.indices[range.first + i] != batch.indices[range.first]) return 6;
		}
		world.setEnabled(0, true);
		if (!ref.visible() || !ref.savedIndices.empty() || !ref.savedCol.empty()) return 7;
		size_t offset = 0;
		for (const auto& range : ref.ranges)
		{
			const CellBatch& batch = live.cell.batches[range.batch];
			for (u32 i = 0; i < range.count; i++)
				if (batch.indices[range.first + i] != render[offset++]) return 8;
		}
		for (size_t i = 0; i < collision.size(); i++)
			if (live.cell.collision.tris[ref.colFirst * 3 + i] != collision[i]) return 9;
		printf("TOGGLERANGES\t%u\t%u\tPASS\n", (unsigned)render.size(), ref.colCount);
		world.cells[0].live = nullptr;
		cellFree(live.cell, world.textures);
		return 0;
	}
	if (const char* fixture = getenv("MW3DS_ACTOR_MEDIA_FIXTURE"))
	{
		logInit();
		std::unordered_set<std::string> disabled;
		if (const char* names = getenv("MW3DS_DISABLED_ESP_IDS"))
		{
			std::string list = names;
			for (size_t start = 0; start < list.size(); )
			{
				size_t end = list.find(',', start);
				disabled.insert(list.substr(start, end - start));
				start = end == std::string::npos ? list.size() : end + 1;
			}
		}
		for (int pass = 0; pass < 3; pass++)
		{
			World world;
			world.dataDir = fixture;
			if (const char* room = getenv("MW3DS_ACTOR_MEDIA_WORLD_CELL"))
			{
				world.disabledEspIds = pass == 1 ? disabled : std::unordered_set<std::string>{};
				if (!world.load(fixture, room)) return 6;
				int reference = world.findRef("ranis athrys");
				Actor* actor = reference >= 0 ? world.actorOf(reference) : nullptr;
				if (!actor) return 7;
				const Ref& ref = world.refs[reference];
				const ActorDef& definition = world.game.actors[ref.actor];
				if (actor->skeleton != definition.skel || ref.relib != definition.selectedEarlier) return 8;
				unsigned vertices = 0, instances = 0, cylinders = 0, inactiveMeshes = 0;
				for (const ActorMesh& mesh : actor->meshes) vertices += mesh.numVerts;
				for (const Actor& candidate : world.actorsOf(reference)->actors)
				{
					instances += candidate.ref == reference;
					if (candidate.ref < 0) inactiveMeshes += candidate.meshes.size();
				}
				for (const CellActor& candidate : world.here().actors)
					cylinders += lower(candidate.id) == ref.idLower && candidate.radius > 0;
				if (instances != 1 || cylinders != 1) return 9;
				if (inactiveMeshes) return 10;
				printf("ACTORPLACED\t%d\t%s\t%d\t%d\t%u\t%u\t%u\t%.4f\t%.4f\t%u,%u,%u\t",pass,
					definition.lib.c_str(),actor->skeleton,ref.relib,vertices,instances,cylinders,actor->place[0],actor->place[10],
					actor->tint[0],actor->tint[1],actor->tint[2]);
				for (int idle = 0; idle < 8; idle++) printf("%s%u",idle ? "," : "",actor->idle[idle]);
				printf("\t%u\n",inactiveMeshes);
				world.freeAll(); skeletonsFree(); distantFree(); linearReclaim();
				if (zOpenCount()) return 5;
				continue;
			}
			if (!gameLoad(world.game, (std::string(fixture) + "/game.json").c_str(),
				pass == 1 ? disabled : std::unordered_set<std::string>{})) return 2;
			if (!skeletonsLoad((std::string(fixture) + "/cells/skeletons.skl").c_str())) return 3;
			world.cells.resize(1); world.current = 0;
			LoadedCell live;
			world.cells[0].live = &live;
			for (size_t i = 0; i < world.game.actors.size(); i++)
			{
				const ActorDef& definition = world.game.actors[i];
				if (const char* ids = getenv("MW3DS_ACTOR_MEDIA_IDS"))
					if (("," + std::string(ids) + ",").find("," + lower(definition.id) + ",") == std::string::npos) continue;
				world.refs.emplace_back();
				const int reference = world.refs.size() - 1;
				Ref& ref = world.refs.back();
				ref.id = definition.id; ref.idLower = lower(definition.id);
				ref.cell = 0; ref.actor = i; ref.scale = 1.25f;
				if (definition.available) world.attachSpawned(reference);
				const Actor* actor = world.actorOf(reference);
				unsigned vertices = 0, bones = 0, groups = 0; float position = 0;
				if (actor)
				{
					bones = actorSkeleton(live.actors, actor->skeleton).bones.size();
					groups = actorSkeleton(live.actors, actor->skeleton).groups.size();
					for (const ActorMesh& mesh : actor->meshes) vertices += mesh.numVerts;
					if (!actor->meshes.empty() && !actor->meshes[0].src.empty()) position = actor->meshes[0].src[0];
				}
				if (definition.available && !definition.lib.empty() && !actor) return 4;
				printf("ACTORMEDIA\t%d\t%s\t%s\t%d\t%d\t%d\t%u\t%u\t%.4f\t%.4f\t%.4f\t%u\t%.1f\n",
					pass, definition.id.c_str(), definition.lib.c_str(), definition.skel,
					definition.selectedEarlier, definition.mediaVersion, vertices, bones,
					actor ? actor->place[0] : 0, actor ? actor->place[10] : 0, position, groups,
					ref.cellActor >= 0 ? live.cell.actors[ref.cellActor].radius : 0.0f);
				unsigned checksum = 2166136261u;
				if (actor) for (const ActorMesh& mesh : actor->meshes)
				{
					const unsigned char* bytes = (const unsigned char*)mesh.src.data();
					for (size_t k = 0; k < mesh.src.size() * sizeof(float); ++k) checksum = (checksum ^ bytes[k]) * 16777619u;
				}
				printf("ACTORGEOMETRY\t%d\t%s\t%u\n", pass, definition.id.c_str(), checksum);
				printf("ACTORSTATS\t%d\t%s\t", pass, definition.id.c_str());
				for (int k = 0; k < 8; ++k) printf("%s%d", k ? "," : "", definition.attributes[k]);
				printf("\t");
				for (int k = 0; k < 27; ++k) printf("%s%d", k ? "," : "", definition.skills[k]);
				printf("\t%d\t%d\t%d\t%.4f\t%s\t%s\t%s\t%.4f\t%.4f\t", definition.health, definition.fatigue,
					definition.magicka, definition.armor, definition.weapon.c_str(), definition.ammo.c_str(), definition.shield.c_str(),
					(double)definition.resistNormal, definition.accurateAttackBonus);
				for (const auto& spell : definition.combatSpells) printf("%s,", spell.c_str());
				printf("\t");
				for (const auto& effect : definition.constEffects) printf("%d:%.4f,", effect.first, effect.second);
				printf("\t");
				for (const auto& disease : definition.diseases) printf("%s,", disease.c_str());
				printf("\n");
			}
			world.cells[0].live = nullptr;
			actorsFree(live.actors); skeletonsFree();
			if (zOpenCount()) return 5;
		}
		return 0;
	}
	if (const char* fixture = getenv("MW3DS_MOVIE_MEDIA_FIXTURE"))
	{
		logInit(); gfxInitDefault(); C3D_Init(C3D_DEFAULT_CMDBUF_SIZE); C2D_Init(4096); audioInit(fixture);
		C3D_RenderTarget* target = C2D_CreateScreenTarget(GFX_TOP, GFX_LEFT);
		std::unordered_set<std::string> disabled;
		if (const char* names = getenv("MW3DS_DISABLED_ESP_IDS"))
		{
			std::string list = names;
			for (size_t start = 0; start < list.size(); )
			{
				size_t end = list.find(',', start);
				disabled.insert(list.substr(start, end - start));
				start = end == std::string::npos ? list.size() : end + 1;
			}
		}
		std::unordered_map<std::string, AudioSource> previous;
		for (int pass = 0; pass < 3; ++pass)
		{
			GameData game, title;
			const auto& selected = pass == 1 ? disabled : std::unordered_set<std::string>{};
			if (!gameLoad(game, (std::string(fixture) + "/game.json").c_str(), selected)
				|| !gameLoadPresentation(title, fixture, selected) || title.movieCatalog != game.movieCatalog
				|| title.movieFiles != game.movieFiles || title.audioFiles != game.audioFiles) return 2;
			audioSelectFiles(title.audioFiles);
			u32 samples = 0, rate = 0;
			if (previous != title.audioFiles && nativeDspChecksum(23, &samples, &rate)) return 3;
			previous = title.audioFiles;
			Session session; session.w.dataDir = fixture; session.w.game = std::move(game);
			const char* names = getenv("MW3DS_MOVIE_LOGICAL_NAMES");
			if (!names) return 4;
			std::string list = names;
			for (size_t start = 0; start < list.size(); )
			{
				size_t end = list.find(',', start);
				std::string logical = list.substr(start, end - start);
				start = end == std::string::npos ? list.size() : end + 1;
				bool playing = session.playMovie(logical);
				u32 sound = nativeDspChecksum(23, &samples, &rate), image[2] = {};
				if (playing)
					for (int frame = 0; frame < 2; ++frame)
					{
						session.movieUpdate(frame ? 0.11f : 0.0f);
						C3D_FrameBegin(C3D_FRAME_SYNCDRAW); C2D_TargetClear(target, C2D_Color32(0, 0, 0, 255));
						C2D_SceneBegin(target); session.movieDraw();
						image[frame] = nativeTargetChecksum(target, 0, 0, 400, 240); C3D_FrameEnd(0);
					}
				printf("MOVIEMEDIA\t%d\t%s\t%d\t%u\t%u\t%u\t%u\t%u\t%u\t%u\t%u\t%u\n", pass, logical.c_str(), playing,
					image[0], image[1], playing ? session.movieFrames : 0, playing ? session.movieFps100 : 0,
					playing ? session.movieW : 0, playing ? session.movieH : 0, samples, rate, sound);
				session.stopMovie();
			}
			// Exercise teardown while a movie is active: its file, texture and
			// soundtrack must be released before the following session uses them.
			if (!session.w.game.movieFiles.empty())
			{
				session.playMovie(session.w.game.movieFiles.begin()->first);
				session.shutdown();
				if (session.moviePlaying() || session.movieTexOk || nativeDspChecksum(23, &samples, &rate)) return 5;
			}
		}
		audioExit(); C3D_RenderTargetDelete(target); C2D_Fini(); C3D_Fini();
		return 0;
	}
	if (const char* fixture = getenv("MW3DS_CASE_FOLD_FIXTURE"))
	{
		logInit();
		FILE* input = fopen((std::string(fixture) + "/case.bin").c_str(), "rb");
		if (!input || fseek(input, 0, SEEK_END)) return 2;
		long bytes = ftell(input);
		if (bytes < 1 || bytes > 65536 || fseek(input, 0, SEEK_SET)) return 2;
		std::string value((size_t)bytes, '\0');
		bool ok = fread(&value[0], 1, value.size(), input) == value.size(); fclose(input);
		if (!ok) return 2;
		printf("CASEFOLD\t");
		for (unsigned char c : lower(value)) printf("%02x", c);
		printf("\n");
		GameData game;
		if (!gameLoad(game, (std::string(fixture) + "/game.json").c_str())) return 3;
		size_t queryBytes = 0;
		char* queryText = zreadAll((std::string(fixture) + "/queries.txt").c_str(), &queryBytes);
		std::string queries = queryText ? std::string(queryText, queryBytes) : ""; free(queryText);
		for (size_t start = 0; start < queries.size(); )
		{
			size_t end = queries.find(';', start);
			std::string query = queries.substr(start, end - start);
			start = end == std::string::npos ? queries.size() : end + 1;
			const Object* found = game.object(query);
			printf("CASELOOKUP\t%s\t%s\n", query.c_str(), found ? found->id.c_str() : "");
		}
		return 0;
	}
	if (const char* fixture = getenv("MW3DS_PLUGIN_MENU_FIXTURE"))
	{
		logInit(); gfxInitDefault(); C3D_Init(C3D_DEFAULT_CMDBUF_SIZE); C2D_Init(4096); uiInit();
		C3D_RenderTarget* top = C2D_CreateScreenTarget(GFX_TOP, GFX_LEFT);
		C3D_RenderTarget* bottom = C2D_CreateScreenTarget(GFX_BOTTOM, GFX_LEFT);
		Session session;
		if (const char* pack = getenv("MW3DS_PLUGIN_PACK")) session.loadedPack = pack;
		session.loadEspSettings();
		if (!gameLoad(session.w.game, (std::string(fixture) + "/game.json").c_str(), session.w.disabledEspIds)) return 2;
		if (const char* themeDir = getenv("MW3DS_PLUGIN_UI_DATA"))
		{
			GameData theme;
			if (!gameLoadPresentation(theme, themeDir)) return 4;
			uiLoadTheme(themeDir, theme.ui);
		}
		else uiLoadTheme(fixture, session.w.game.ui);
		auto sorted = [](const std::unordered_set<std::string>& choices) {
			std::vector<std::string> ids(choices.begin(), choices.end()); std::sort(ids.begin(), ids.end());
			std::string text; for (const auto& id : ids) { if (!text.empty()) text += ","; text += id; } return text;
		};
		auto draw = [&](const UiInput& in) {
			C3D_FrameBegin(0); C2D_TargetClear(top, C2D_Color32(0, 0, 0, 255));
			C2D_TargetClear(bottom, C2D_Color32(0, 0, 0, 255)); C2D_SceneBegin(bottom); uiBeginFrame(in);
			if (session.screen == SCR_MODS) session.drawMods(); else session.drawPlugins();
			C2D_Flush(); C3D_FrameEnd(0);
		};
		const char* commands = getenv("MW3DS_PLUGIN_ACTIONS");
		std::string actions = commands ? commands : "open";
		int index = 0;
		for (size_t start = 0; start < actions.size(); ++index)
		{
			size_t end = actions.find(';', start);
			std::string action = actions.substr(start, end - start);
			start = end == std::string::npos ? actions.size() : end + 1;
			const size_t colon = action.find(':');
			const std::string argument = colon == std::string::npos ? "" : action.substr(colon + 1);
			const std::string verb = action.substr(0, colon);
			const std::string settings = "sdmc:/3ds/chaotic-mw3ds-integration/disabled-esps-" + (session.loadedPack.empty() ? "default" : session.loadedPack) + ".txt";
			bool ok = true;
			if (verb == "open") session.openScreen(SCR_PLUGINS);
			else if (verb == "mods") session.openScreen(SCR_MODS);
			else if (verb == "toggle") { size_t split = argument.rfind(':'); ok = session.setEspChoice(argument.substr(0, split), argument.substr(split + 1) == "1"); }
			else if (verb == "save") ok = session.saveEspChoices();
			else if (verb == "gateoff") session.w.game.espSwitches = false;
			else if (verb == "legacyoff") session.w.accurateAttackEnabled = session.w.storageHomeEnabled = session.w.ratVendorEnabled = session.w.pfmrEnabled = false;
			else if (verb == "filters")
			{
				ActorDef actor; actor.constEffects.push_back({117, 40}); actor.accurateAttackBonus = 40;
				Ref ref; ref.actor = session.w.game.actors.size(); session.w.game.actors.push_back(actor);
				session.w.refs.push_back(ref);
				Script script; script.name = "rem_magickaregen_startup";
				session.w.game.scripts[script.name] = script;
				session.setPfmrEnabled(false);
				int running = session.w.startGlobalScript(script.name);
				printf("PLUGINFILTER\t%d\t%.1f\t%d\t%d\n", index,
					(double)session.w.actorEffect(session.w.refs.size() - 1, 117), running >= 0,
					session.w.accurateAttackEnabled || session.w.storageHomeEnabled || session.w.ratVendorEnabled || session.w.pfmrEnabled);
			}
			else if (verb == "pack") session.loadedPack = argument;
			else if (verb == "blocktmp") ok = !mkdir((settings + ".tmp").c_str(), 0777);
			else if (verb == "unblocktmp") ok = !rmdir((settings + ".tmp").c_str());
			else if (verb == "failrename") nativeFailRenameTo(settings.c_str(), 1);
			else if (verb == "backup") ok = !rename(settings.c_str(), (settings + ".bak").c_str());
			else if (verb == "restart")
			{
				session.loadEspSettings(); GameData next;
				ok = gameLoad(next, (std::string(fixture) + "/game.json").c_str(), session.w.disabledEspIds);
				if (ok) { session.w.game = std::move(next); session.openScreen(SCR_PLUGINS); }
			}
			else if (verb == "shot")
			{
				const char* shots = getenv("MW3DS_PLUGIN_SHOTS");
				draw(UiInput{}); const std::string path = std::string(shots ? shots : fixture) + "/" + argument + ".bmp";
				ok = screenshotSave(path.c_str());
			}
			else
			{
				UiInput in{};
				if (verb == "down") in.down = KEY_DOWN;
				else if (verb == "up") in.down = KEY_UP;
				else if (verb == "back") in.down = KEY_B;
				else if (verb == "activate") in.down = KEY_A;
				else if (verb == "plugins") in.down = KEY_Y;
				else if (verb == "tap") { in.tapped = true; in.tapX = atoi(argument.c_str()); in.tapY = atoi(argument.substr(argument.find(':') + 1).c_str()); }
				else return 3;
				draw(in);
			}
			printf("PLUGINSTATE\t%d\t%s\t%d\t%s\t%s\t%s\t%s\t%d\t%d\t%d\n", index, action.c_str(), ok,
				sorted(session.w.disabledEspIds).c_str(), sorted(session.espPendingDisabled).c_str(),
				sorted(session.espSavedDisabled).c_str(), session.espChoiceError.c_str(), session.focus, session.espChoiceScroll, session.screen);
			for (const auto& global : session.w.game.globals)
				printf("PLUGINGLOBAL\t%d\t%s\t%.3f\n", index, global.first.c_str(), (double)global.second.value);
			printf("PLUGINPAUSE\t%d\t%d\n", index, session.worldPaused());
		}
		uiExit(); C3D_RenderTargetDelete(top); C3D_RenderTargetDelete(bottom); C2D_Fini(); C3D_Fini();
		return 0;
	}
	if (const char* fixture = getenv("MW3DS_PLACE_NAMES_FIXTURE"))
	{
		logInit();
		std::unordered_set<std::string> disabled;
		if (const char* names = getenv("MW3DS_DISABLED_ESP_IDS"))
		{
			std::string list = names;
			for (size_t start = 0; start < list.size(); )
			{
				size_t end = list.find(',', start);
				disabled.insert(list.substr(start, end - start));
				start = end == std::string::npos ? list.size() : end + 1;
			}
		}
		GameData game;
		for (int pass = 0; pass < 3; ++pass)
		{
			game = GameData{};
			const auto& selected = pass == 1 ? disabled : std::unordered_set<std::string>{};
			if (!gameLoad(game, (std::string(fixture) + "/game.json").c_str(), selected)) return 2;
			for (const auto& cell : game.cells)
				printf("PLACECELL\t%d\t%s\t%d\t%s\t%s\n", pass, cell.file.c_str(), cell.available,
					cell.name.c_str(), cell.region.c_str());
			for (const auto& label : game.map.labels)
				printf("PLACELABEL\t%d\t%s\t%.4f\t%.4f\t%d\n", pass, label.text.c_str(), label.x, label.y, label.cells);
		}
		return 0;
	}
	if (const char* fixture = getenv("MW3DS_AUDIO_MEDIA_FIXTURE"))
	{
		logInit(); audioInit(fixture);
		std::unordered_set<std::string> disabled;
		if (const char* names = getenv("MW3DS_DISABLED_ESP_IDS"))
		{
			std::string list = names;
			for (size_t start = 0; start < list.size(); )
			{
				size_t end = list.find(',', start);
				disabled.insert(list.substr(start, end - start));
				start = end == std::string::npos ? list.size() : end + 1;
			}
		}
		std::unordered_map<std::string, AudioSource> previous;
		int held = -1;
		for (int pass = 0; pass < 3; ++pass)
		{
			GameData game, title;
			const auto& selected = pass == 1 ? disabled : std::unordered_set<std::string>{};
			if (!gameLoad(game, (std::string(fixture) + "/game.json").c_str(), selected)
				|| !gameLoadPresentation(title, fixture, selected) || title.audioFiles != game.audioFiles
				|| title.musicTracks != game.musicTracks || title.musicCatalog != game.musicCatalog) return 2;
			audioSelectFiles(title.audioFiles);
			u32 samples = 0, rate = 0;
			if (previous != title.audioFiles && (audioCacheBytes() || audioPlaying(held)
				|| nativeDspChecksum(23, &samples, &rate))) return 3;
			previous = title.audioFiles;
			const auto* names = getenv("MW3DS_AUDIO_LOGICAL_NAMES");
			if (!names) return 4;
			std::string list = names;
			for (size_t start = 0; start < list.size(); )
			{
				size_t end = list.find(',', start);
				std::string logical = list.substr(start, end - start);
				start = end == std::string::npos ? list.size() : end + 1;
				const bool music = logical.rfind("music/", 0) == 0;
				const std::string name = logical.substr(music ? 6 : 4);
				int channel = -1;
				if (music) { audioMusicPlay({name}, 1.0f); channel = 23; }
				else channel = audioPlay(name, 1.0f, 0.0f);
				const u32 hash = nativeDspChecksum(music ? 23 : audioChannelSlot(channel), &samples, &rate);
				printf("AUDIOMEDIA\t%d\t%s\t%u\t%u\t%u\t%.6f\n", pass, logical.c_str(), samples, rate, hash,
					music ? 0.0f : audioDuration(name));
				if (music && pass < 2) audioMusicPlay({}, 0.0f);
				else if (!music) audioStop(channel);
			}
			for (const auto& sound : game.sounds)
			{
				int channel = audioPlay(sound.second.file, 1.0f, 0.0f);
				u32 hash = nativeDspChecksum(audioChannelSlot(channel), &samples, &rate);
				printf("AUDIODEF\t%d\t%s\t%.4f\t%.4f\t%.4f\t%u\t%u\t%u\n", pass, sound.first.c_str(),
					sound.second.volume, (double)sound.second.minRange, (double)sound.second.maxRange, samples, rate, hash);
				audioStop(channel);
			}
			for (const auto& voice : game.voices)
			{
				int channel = audioPlay(voice.second, 1.0f, 0.0f);
				u32 hash = nativeDspChecksum(audioChannelSlot(channel), &samples, &rate);
				printf("AUDIOVOICE\t%d\t%s\t%u\t%u\t%u\n", pass, voice.first.c_str(), samples, rate, hash);
				audioStop(channel);
			}
			if (const char* tracks = getenv("MW3DS_STREAM_MUSIC_NAMES"))
			{
				Session session;
				session.w.dataDir = fixture;
				session.w.game.musicCatalog = game.musicCatalog;
				session.w.game.musicTracks = game.musicTracks;
				std::string paths = tracks;
				for (size_t start = 0; start < paths.size(); )
				{
					size_t end = paths.find(',', start);
					std::string path = paths.substr(start, end - start);
					start = end == std::string::npos ? paths.size() : end + 1;
					audioMusicPlay({}, 0.0f);
					session.streamMusic(path);
					u32 hash = nativeDspChecksum(23, &samples, &rate);
					printf("STREAMMUSIC\t%d\t%s\t%u\t%u\t%u\n", pass, path.c_str(), samples, rate, hash);
				}
			}
			if (!game.sounds.empty()) held = audioPlay(game.sounds.begin()->second.file, 1.0f, 0.0f, true);
			if (!game.music.empty()) audioMusicPlay(game.music, 1.0f);
		}
		audioExit();
		return 0;
	}
	if (const char* fixture = getenv("MW3DS_PRESENTATION_FIXTURE"))
	{
		logInit(); gfxInitDefault(); C3D_Init(C3D_DEFAULT_CMDBUF_SIZE); C2D_Init(4096); uiInit(); rendererInit();
		C3D_RenderTarget* target = C2D_CreateScreenTarget(GFX_BOTTOM, GFX_LEFT);
		std::unordered_set<std::string> disabled;
		if (const char* names = getenv("MW3DS_DISABLED_ESP_IDS"))
		{
			std::string list = names;
			for (size_t start = 0; start < list.size(); )
			{
				size_t end = list.find(',', start);
				disabled.insert(list.substr(start, end - start));
				start = end == std::string::npos ? list.size() : end + 1;
			}
		}
		for (int pass = 0; pass < 3; ++pass)
		{
			GameData game, title;
			const auto& selected = pass == 1 ? disabled : std::unordered_set<std::string>{};
			if (!gameLoad(game, (std::string(fixture) + "/game.json").c_str(), selected)
				|| !gameLoadPresentation(title, fixture, selected) || game.ui.files != title.ui.files
				|| game.ui.iconPages != title.ui.iconPages || game.ui.fontFile != title.ui.fontFile
				|| game.ui.fontLine != title.ui.fontLine || game.ui.atlasFile != title.ui.atlasFile) return 2;
			uiLoadTheme(fixture, game.ui);
			auto clear = [&]() { uiBeginFrame(UiInput{}); C2D_TargetClear(target, C2D_Color32(0, 0, 0, 255)); C2D_SceneBegin(target); };
			for (const auto& object : game.objects)
			{
				clear();
				bool drawn = uiIcon(object.second.iconIx, 0, 0, 32);
				printf("UIICON	%d	%s	%d	%u\n", pass, object.first.c_str(), drawn,
					nativeTargetChecksum(target, 0, 0, 32, 32));
			}
			for (const auto& piece : game.ui.pieces)
			{
				clear(); uiPiece(piece.first.c_str(), 0, 0, 32, 32);
				printf("UIPIECE	%d	%s	%u\n", pass, piece.first.c_str(), nativeTargetChecksum(target, 0, 0, 32, 32));
			}
			clear(); uiText(0, 0, 1.0f, C2D_Color32(255, 255, 255, 255), "Aa");
			printf("UIFONT	%d	%.4f	%u\n", pass, uiTextWidth("Aa", 1.0f), nativeTargetChecksum(target, 0, 0, 200, 100));
			auto art = [&](const char* kind, const std::string& key, const ArtRef& image) {
				clear(); bool drawn = uiArt(image.file, image.w, image.h, 0, 0, 200, 150);
				printf("UIART	%d	%s:%s	%d	%d	%d	%u\n", pass, kind, key.c_str(), image.w, image.h, drawn,
					nativeTargetChecksum(target, 0, 0, 200, 150));
			};
			for (auto group : {std::make_pair("book", &game.art.book), std::make_pair("bookart", &game.art.bookart),
				std::make_pair("levelup", &game.art.levelup), std::make_pair("hud", &game.art.hud)})
				for (const auto& image : *group.second) art(group.first, image.first, image.second);
			for (size_t i = 0; i < game.art.splash.size(); ++i) art("splash", std::to_string(i), game.art.splash[i]);
			clear(); bool menu = uiArt("art/menu/title.t3x", 400, 240, 0, 0, 200, 150);
			printf("UIMENU	%d	%d	%u\n", pass, menu, nativeTargetChecksum(target, 0, 0, 200, 150));
			rendererLoadCaustics(fixture, game.ui.files);
			printf("UICAUST	%d	%d	%u\n", pass, rendererCausticFrames(), rendererCausticChecksum());
			uiCheckTheme();
			if (!uiThemeIntact()) return 3;
		}
		uiExit(); rendererExit(); C3D_RenderTargetDelete(target); C2D_Fini(); C3D_Fini();
		return 0;
	}
	if (const char* fixture = getenv("MW3DS_TEXTURE_VARIANT_FIXTURE"))
	{
		logInit();
		std::unordered_set<std::string> disabled;
		if (const char* names = getenv("MW3DS_DISABLED_ESP_IDS"))
		{
			std::string list = names;
			for (size_t start = 0; start < list.size(); )
			{
				size_t end = list.find(',', start);
				disabled.insert(list.substr(start, end - start));
				start = end == std::string::npos ? list.size() : end + 1;
			}
		}
		TextureCache cache;
		for (int pass = 0; pass < 3; pass++)
		{
			GameData game;
			std::string path = std::string(fixture) + "/game.json";
			if (!gameLoad(game, path.c_str(), pass == 1 ? disabled : std::unordered_set<std::string>{})
				|| !cache.selectFiles(game.textureFiles)) return 2;
			for (const auto& selection : game.textureFiles)
			{
				C3D_Tex* texture = cache.acquire(fixture, selection.first);
				C3D_Tex* shared = cache.acquire(fixture, selection.first);
				if (shared != texture) return 3;
				if (!texture && !selection.second.empty()) return 6;
				u32 hash = 0;
				if (texture)
				{
					hash = 2166136261u;
					for (u32 i = 0; i < texture->size; i++)
						hash = (hash ^ ((u8*)texture->data)[i]) * 16777619u;
					auto changed = game.textureFiles;
					changed[selection.first] = "different.t3x";
					if (cache.selectFiles(changed)) return 4;
				}
				printf("TEXTURE\t%d\t%s\t%s\t%d\t%u\n", pass, selection.first.c_str(),
					cache.selectedFile(selection.first).c_str(), texture ? 1 : 0, hash);
				cache.release(selection.first);
				cache.release(selection.first);
			}
			if (!cache.entries.empty() || cache.bytes) return 5;
		}
		return 0;
	}
	if (const char* fixture = getenv("MW3DS_OBJECT_GEOMETRY_FIXTURE"))
	{
		logInit();
		std::unordered_set<std::string> disabled;
		if (const char* names = getenv("MW3DS_DISABLED_ESP_IDS"))
		{
			std::string list = names;
			for (size_t start = 0; start < list.size(); )
			{
				size_t end = list.find(',', start);
				disabled.insert(list.substr(start, end - start));
				start = end == std::string::npos ? list.size() : end + 1;
			}
		}
		for (int pass = 0; pass < 3; pass++)
		{
			GameData game;
			std::string path = std::string(fixture) + "/game.json";
			if (!gameLoad(game, path.c_str(), pass == 1 ? disabled : std::unordered_set<std::string>{}))
				return 2;
			int selected = -1;
			const char* requested = getenv("MW3DS_OBJECT_GEOMETRY_CELL");
			for (size_t i = 0; i < game.cells.size(); i++)
				if (!requested || game.cells[i].file == requested) { selected = (int)i; break; }
			if (selected < 0 || (!requested && game.cells.size() != 1)) return 2;
			World world;
			world.dataDir = fixture;
			world.game = std::move(game);
			world.disabledEspIds = pass == 1 ? disabled : std::unordered_set<std::string>{};
			LevelCell cell;
			cell.name = world.game.cells[selected].name;
			cell.file = world.game.cells[selected].file;
			cell.geometryFile = world.game.cells[selected].geometryFile;
			cell.interior = world.game.cells[selected].interior;
			world.cells.push_back(cell);
			if (!world.ensureRefs(0) || (!requested && world.refs.size() != 1))
				return 2;
			const Ref* ref = world.refs.empty() ? nullptr : &world.refs[0];
			int hidden = 0;
			for (const Ref& entry : world.refs) hidden += entry.modHidden;
			printf("OBJECTCELL\t%d\t%s\t%s\t%d\t%d\t%u\t%.0f\t%d\t%d\n", pass,
				world.cells[0].file.c_str(), world.cells[0].geometryFile.c_str(),
				world.cells[0].refCount, ref ? ref->colCount : 0,
				ref ? (unsigned)ref->ranges.size() : 0, ref ? ref->boxMax[0] : 0,
				ref && ref->modHidden ? 1 : 0, hidden);
			if (getenv("MW3DS_OBJECT_GEOMETRY_RANGES"))
				for (size_t i = 0; i < world.refs.size(); i++)
				{
					const Ref& entry = world.refs[i];
					printf("OBJECTREF\t%d\t%u\t%u\t%u", pass, (unsigned)i, entry.colFirst, entry.colCount);
					for (const auto& range : entry.ranges)
						printf("\t%d,%u,%u", range.batch, range.first, range.count);
					printf("\n");
				}
			if (getenv("MW3DS_OBJECT_GEOMETRY_LOAD"))
			{
				Cell geometry;
				std::string file = (cell.geometryFile.empty() ? cell.file : cell.geometryFile) + ".cel";
				if (!cellLoad(geometry, fixture, file.c_str(), world.textures)) return 3;
				for (const Ref& entry : world.refs)
				{
					if ((uint64_t)entry.colFirst + entry.colCount > geometry.collision.tris.size() / 3) return 4;
					for (const auto& range : entry.ranges)
						if (range.batch < 0 || range.batch >= (int)geometry.batches.size()
							|| (uint64_t)range.first + range.count > geometry.batches[range.batch].numIndices) return 4;
				}
				u32 vertices = 0, indices = 0;
				for (const auto& batch : geometry.batches)
				{ vertices += batch.numVerts; indices += batch.numIndices; }
				printf("OBJECTGEOMETRY\t%d\t%u\t%u\t%u\n", pass, vertices, indices, (unsigned)(geometry.collision.tris.size() / 3));
				cellFree(geometry, world.textures);
			}
		}
		return 0;
	}
	if (const char* fixture = getenv("MW3DS_PATHGRID_FIXTURE"))
	{
		logInit();
		World world;
		world.dataDir = fixture;
		LevelCell cell;
		cell.name = "Test";
		cell.file = "test";
		world.cells.push_back(cell);
		if (const char* names = getenv("MW3DS_DISABLED_ESP_IDS"))
		{
			std::string list = names;
			for (size_t start = 0; start < list.size(); )
			{
				size_t end = list.find(',', start);
				world.disabledEspIds.insert(list.substr(start, end - start));
				start = end == std::string::npos ? list.size() : end + 1;
			}
		}
		if (!world.ensureRefs(0)) return 2;
		printf("PATHGRID\t%d\t%.0f\n", world.cells[0].pathCount,
			world.cells[0].pathCount ? world.pathPoints[0].pos[0] : 0.0f);
		return 0;
	}
	if (const char* fixture = getenv("MW3DS_DIALOGUE_FIXTURE"))
	{
		logInit();
		GameData game;
		std::unordered_set<std::string> disabled;
		if (const char* names = getenv("MW3DS_DISABLED_ESP_IDS"))
		{
			std::string list = names;
			for (size_t start = 0; start < list.size(); )
			{
				size_t end = list.find(',', start);
				disabled.insert(list.substr(start, end - start));
				start = end == std::string::npos ? list.size() : end + 1;
			}
		}
		if (!gameLoad(game, fixture, disabled)) return 2;
		for (const std::string& name : game.startupScripts)
			printf("STARTUP\t%s\n", name.c_str());
		for (const auto& pair : game.scripts)
			printf("SCRIPT\t%s\t%s\n", pair.first.c_str(), pair.second.name.c_str());
		for (const auto& pair : game.globals)
			printf("GLOBAL\t%s\t%c\t%.0f\n", pair.first.c_str(), pair.second.type, pair.second.value);
		for (const auto& pair : game.gmstText)
			printf("GMST\t%s\t%s\n", pair.first.c_str(), pair.second.c_str());
		for (const auto& pair : game.gmstNum)
			printf("GMST\t%s\t%.0f\n", pair.first.c_str(), pair.second);
		for (const RaceDef& race : game.races)
			printf("RACE\t%s\t%s\t%u\n", race.id.c_str(), race.name.c_str(),
				(unsigned)race.spells.size());
		for (const ClassDef& cls : game.classes)
			printf("CLASS\t%s\t%s\t%d\n", cls.id.c_str(), cls.name.c_str(), cls.major[0]);
		for (const BirthDef& sign : game.birthsigns)
			printf("BIRTHSIGN\t%s\t%s\t%u\n", sign.id.c_str(), sign.name.c_str(),
				(unsigned)sign.spells.size());
		for (const auto& pair : game.factions)
			printf("FACTION\t%s\t%s\t%u\n", pair.first.c_str(), pair.second.name.c_str(),
				(unsigned)pair.second.ranks.size());
		for (const ActorDef& actor : game.actors)
			printf("ACTOR\t%s\t%s\t%d\t%s\t%d\t%d\t%s\t%d\n", actor.id.c_str(),
				actor.name.c_str(), actor.level, actor.script.c_str(), actor.available,
				actor.selectedEarlier, actor.lib.c_str(), actor.skel);
		for (const auto& choice : game.refVariantChoice)
			printf("REFVAR\t%s\t%d\n", choice.first.c_str(), choice.second);
		for (const auto& choice : game.landVariantChoice)
			printf("LANDVAR\t%s\t%d\n", choice.first.c_str(), choice.second);
		for (const auto& choice : game.ltexVariantChoice)
			printf("LTEXVAR\t%s\t%d\n", choice.first.c_str(), choice.second);
		for (const CellDef& cell : game.cells)
			printf("CELLHEAD\t%s\t%d\t%d\t%s\t%s\n", cell.file.c_str(),
				cell.available, cell.noSleep, cell.region.c_str(), cell.geometryFile.c_str());
		for (const CellDef& cell : game.cells)
			printf("LANDCELL\t%s\t%s\n", cell.file.c_str(), cell.geometryFile.c_str());
		for (const MapPatch& patch : game.map.patches)
			printf("MAPPATCH\t%s\t%s\t%s\n", patch.cell.c_str(),
				patch.base.file.c_str(), patch.detail.file.c_str());
		for (const auto& pair : game.objects)
		{
			printf("OBJECT\t%s\t%s\t%d\n", pair.first.c_str(), pair.second.name.c_str(),
				pair.second.value);
			if (pair.second.type == "NPC_" || pair.second.type == "CREA")
				printf("INVENTORY\t%s\t%s\t%d\n", pair.first.c_str(),
				pair.second.items.empty() ? "" : pair.second.items.front().second.c_str(),
				pair.second.items.empty() ? 0 : pair.second.items.front().first);
		}
		for (const auto& pair : game.spells)
			if (pair.second.type >= ENCH_ONCE && pair.second.type <= ENCH_CONSTANT)
				printf("ENCHANT\t%s\t%d\t%d\t%d\t%u\n", pair.first.c_str(),
					pair.second.type, pair.second.cost, pair.second.charge,
					(unsigned)pair.second.effects.size());
		for (const auto& pair : game.spells)
			printf("SPELL\t%s\t%s\t%d\n", pair.first.c_str(), pair.second.name.c_str(),
				pair.second.cost);
		for (const auto& pair : game.sounds)
			printf("SOUND\t%s\t%s\t%d\n", pair.first.c_str(), pair.second.file.c_str(),
				pair.second.minRange);
		for (const auto& pair : game.regions)
			printf("REGION\t%s\t%s\t%d\t%s\t%u\n", pair.first.c_str(),
				pair.second.name.c_str(), pair.second.chances[0], pair.second.sleep.c_str(),
				(unsigned)pair.second.ambient.size());
		for (size_t i = 0; i < game.skills.size(); i++)
			printf("SKILL\t%u\t%d\t%d\t%s\t%.3f\n", (unsigned)i,
				game.skills[i].attribute, game.skills[i].specialization,
				game.skills[i].desc.c_str(), game.skills[i].use[0]);
		for (const auto& pair : game.magicEffects)
			printf("MGEF\t%d\t%d\t%.0f\t%s\n", pair.first, pair.second.flags,
				pair.second.cost, pair.second.cvfx.c_str());
		for (const auto& pair : game.leveled)
			if (game.leveledKinds[pair.first] == 1)
				printf("LEVC\t%s\t%d\t%d\t%s\t%u\n", pair.first.c_str(),
					pair.second.all, pair.second.none,
					pair.second.entries.empty() ? "" : pair.second.entries.front().second.c_str(),
					(unsigned)pair.second.entries.size());
			else if (game.leveledKinds[pair.first] == 2)
				printf("LEVI\t%s\t%d\t%d\t%d\t%s\t%u\n", pair.first.c_str(),
					pair.second.all, pair.second.each, pair.second.none,
					pair.second.entries.empty() ? "" : pair.second.entries.front().second.c_str(),
					(unsigned)pair.second.entries.size());
		for (const Topic& topic : game.topics)
			for (const Info& info : topic.infos)
				printf("INFO\t%s\t%d\t%s\t%s\n", topic.lower.c_str(), topic.type,
					info.id.c_str(), info.text.c_str());
		return 0;
	}
	bool isNew3ds = false;
	APT_CheckNew3DS(&isNew3ds);
	if (isNew3ds)
		osSetSpeedupEnable(true);

	gfxInitDefault();
	// GPU commands of a whole frame (both eyes, bottom screen): overflowing it is a panic, so it is
	// generous, the renderer stops drawing near the end and 3D backs off when one eye uses too much
	C3D_Init(C3D_DEFAULT_CMDBUF_SIZE * 8);   // room for both eyes of a busy town
	C2D_Init(4096);
	C2D_Prepare();
	irrstInit();
	logInit();
	crashHandlerInstall(0);
	watchdogStart();
	linearLockInit();
#ifdef MW3DS_NATIVE_LUA
	luaRuntimeSelfTest();
#endif
	logf("MW3DS start, %s, heap %lu KB, linear %lu KB", isNew3ds ? "New 3DS" : "Old 3DS",
		__ctru_heap_size / 1024, __ctru_linear_heap_size / 1024);
	bool romfs = R_SUCCEEDED(romfsInit());
	struct stat st;
	logf("memory: %s, heap %lu KB, linear %lu KB (%lu KB free)", isNew3ds ? "New 3DS" : "Old 3DS",
		__ctru_heap_size / 1024, __ctru_linear_heap_size / 1024, linearSpaceFree() / 1024);

	C3D_RenderTarget* top = C3D_RenderTargetCreate(240, 400, GPU_RB_RGBA8, GPU_RB_DEPTH24_STENCIL8);
	C3D_RenderTargetSetOutput(top, GFX_TOP, GFX_LEFT, DISPLAY_TRANSFER_FLAGS);
	// Right eye for stereo 3D (only drawn while the 3D mode is on)
	C3D_RenderTarget* topRight = C3D_RenderTargetCreate(240, 400, GPU_RB_RGBA8, GPU_RB_DEPTH24_STENCIL8);
	C3D_RenderTargetSetOutput(topRight, GFX_TOP, GFX_RIGHT, DISPLAY_TRANSFER_FLAGS);
	bool stereoOn = false;
	C3D_RenderTarget* bottom = C2D_CreateScreenTarget(GFX_BOTTOM, GFX_LEFT);
	rendererInit();
	uiInit();
	// A CIA with its data inside uses that (whatever an older copy left on the card); the dev build and
	// the program-only CIA read the card's
	const char* dataDir = romfs && stat("romfs:/data/game.json", &st) == 0 ? kRomfsDataDir
		: stat(kSdDataDir, &st) == 0 ? kSdDataDir : kRomfsDataDir;
	logf("romfs %s, data dir %s", romfs ? "mounted" : "absent", dataDir);
	loadingArtPrepare(dataDir);
	drawLoading(top, bottom, "Loading...");
	audioInit(dataDir);

	Session* session = new Session();
	std::vector<ScriptedInput> autoinput = loadAutoinput();
	session->autotest = !autoinput.empty();
	u64 loadStart = osGetTime();
	// sdmc:/3ds/chaotic-mw3ds-integration/start.txt: name of the cell to start in (e.g. "Seyda Neen"), skipping chargen,
	// or "save:<path>" to continue from that save (test runs skip the title screen)
	std::string startCell, startSave;
	if (FILE* sf = fopen("sdmc:/3ds/chaotic-mw3ds-integration/start.txt", "r"))
	{
		char line[128] = {};
		if (fgets(line, sizeof(line), sf))
		{
			line[strcspn(line, "\r\n")] = 0;
			startCell = line;
		}
		fclose(sf);
		logf("start.txt: %s", startCell.c_str());
		if (startCell.compare(0, 5, "save:") == 0)
		{
			startSave = startCell.substr(5);
			startCell.clear();
		}
	}
	// Normal play: title screen to pick a save (autosave, own saves, bundled starting points) or a new
	// game. Scripted test runs and start.txt skip it and start fresh.
	const char* kSavePath = autosavePath();
	bool testRun = session->autotest || stat("sdmc:/3ds/chaotic-mw3ds-integration/autocam.txt", &st) == 0;
	if (!testRun && startCell.empty() && startSave.empty())
	{
		startSave = titleScreen(top, bottom, dataDir);
		if (startSave == "quit")
		{
			delete session;
			audioExit();
			uiExit();
			rendererExit();
			C2D_Fini();
			C3D_Fini();
			if (romfs)
				romfsExit();
			irrstExit();
			logExit();
			gfxExit();
			return 0;
		}
		logf("title: %s", startSave.empty() ? "new game" : startSave.c_str());
		drawLoading(top, bottom, "Loading...");
		loadStart = osGetTime();
	}
	session->dataDir = dataDir;
	bool loaded;
	{
		LoadingProgress progress(top, bottom, "Loading...");
		loaded = session->start(dataDir, startCell, startSave.empty() ? nullptr : startSave.c_str());
		if (loaded)
		{
			logf("heap: session %d KB", mallinfo().uordblks / 1024);
			session->vm.load(session->w);
			logf("heap: + view model %d KB", mallinfo().uordblks / 1024);
			uiLoadTheme(dataDir, session->w.game.ui);
			logf("heap: + ui theme %d KB", mallinfo().uordblks / 1024);
			loadingArtCatalog(session->w.game.art.splash);
#ifdef MW3DS_NATIVE_LUA
			luaScriptsStart(dataDir, session);
#endif
		}
	}
	session->savePath = kSavePath;      // test runs still save (at the end of scripted input)
	logf("load %s in %llu ms, linear free %lu KB, heap used %d KB", loaded ? "ok" : "FAILED",
		osGetTime() - loadStart, linearSpaceFree() / 1024, mallinfo().uordblks / 1024);

	RenderCamera spawnCam = { { session->w.player.feet[0], session->w.player.feet[1],
		session->w.player.feet[2] + PLAYER_EYE_HEIGHT }, session->w.player.yaw, 0.0f };
	std::vector<CamPose> autocam = loadAutocam(spawnCam);
	size_t poseIndex = 0, inputIndex = 0;
	int poseFrames = 0;
	float inputTime = 0.0f;
	bool autoShot = autocam.empty() && autoinput.empty() && stat("sdmc:/3ds/chaotic-mw3ds-integration/autoshot", &st) == 0;
	bool stepShot = false;
	int stepShots = 0;
	TestDriver driver;
	bool chainMode = false;
	bool stepBlocking = false;           // this step waits for the driver (a walk, a kill, an activation)

	u64 lastTick = svcGetSystemTick(), statTick = lastTick;
	int frames = 0;
	float cmdPeak = 0.0f;          // most of the GPU command buffer a frame used this second
	float t = 0.0f;
	bool touchWasDown = false, dragged = false;
	int lastTouchX = 0, lastTouchY = 0, pressX = 0, pressY = 0;

	while (aptMainLoop())
	{
		hidScanInput();
		irrstScanInput();
		u32 down = hidKeysDown(), held = hidKeysHeld(), up = hidKeysUp();
		down = remapFaceButtons(down); held = remapFaceButtons(held); up = remapFaceButtons(up);
		if (!loaded && (down & KEY_START))
			break;
		if (loaded && session->wantQuit)
			break;

		u64 now = svcGetSystemTick();
		float dt = fminf((float)(now - lastTick) / SYSCLOCK_ARM11, 0.1f);
		lastTick = now;
		t += dt;

		// Touch: taps and drags for the bottom-screen UI
		UiInput ui = {};
		touchPosition tp;
		hidTouchRead(&tp);
		bool touching = held & KEY_TOUCH;
		if (session->autotest)
			g_controlLayout = CONTROLS_CLASSIC;     // the scripted tests press the classic buttons
		PlayerInput in = readInput(held, down);
		bool autoShotNow = false;

		if (inputIndex < autoinput.size() && loaded)
		{
			dt = 1.0f / 30.0f;       // fixed steps so scripted runs are repeatable
			ScriptedInput& s = autoinput[inputIndex];
			bool first = inputTime == 0.0f;
			in = scriptedPlayerInput(s.moveX, s.moveY, s.lookX, s.jump != 0, s.keys, first);
			down = first ? s.keys : 0;
			held = s.keys;
			if (first && !s.door.empty())
			{
				int ref = session->testFindRef(s.door);
				logf("autoinput: door %s %s", s.door.c_str(), session->w.active(ref) ? "used" : "not in this cell");
				if (session->w.active(ref))
					session->playerActivate(ref);
			}
			if (first && s.boost > 0)
				session->testBoost(s.boost);
			if (first && s.jail)
				session->goToJail();
			if (first && s.shot)
				stepShot = true;
			if (first && s.legit)
			{
				session->testLegit = true;
				logf("test: LEGIT: from here only what a player can do");
			}
			if (first && s.chain)
			{
				chainMode = true;
				logf("test: chained run (journal setup only raises)");
				// A bounty the last chapter's driving ran up (a book taken in sight) is paid, as a player would
				// between chapters: else the first guard's arrest screen holds every step after it
				if (session->w.bounty > 0)
				{
					logf("test: chained run: bounty %d paid", session->w.bounty);
					session->w.bounty = 0;
					session->w.arrestDeclined = -1;
				}
				if (session->screen == SCR_ARREST)
					session->closeScreen();
			}
			if (first && !s.startScript.empty())
			{
				// STARTSCRIPT:name:ref: started on an object, as ref->StartScript does
				std::string nm = s.startScript, on;
				size_t colon = nm.find(':');
				if (colon != std::string::npos)
				{
					on = nm.substr(colon + 1);
					nm = nm.substr(0, colon);
				}
				session->w.startGlobalScript(nm, on.empty() ? -1 : session->w.findRef(on));
				logf("test: started script %s", s.startScript.c_str());
			}
			if (first && !s.saveAs.empty())
			{
				std::string p = "sdmc:/3ds/chaotic-mw3ds-integration/test_" + s.saveAs + ".sav";
				logf("test: saved %s: %s", p.c_str(), session->w.saveGame(p.c_str()) ? "ok" : "FAILED");
			}
			if (first && !s.loadFrom.empty())
			{
				session->reloadPath = "sdmc:/3ds/chaotic-mw3ds-integration/test_" + s.loadFrom + ".sav";
				session->wantReload = true;
				logf("test: loading %s", session->reloadPath.c_str());
			}
			if (first)
			{
				stepBlocking = false;
				for (auto& act : s.actions)
					stepBlocking |= driver.start(*session, act);
			}
			if (first && s.enchant)
				session->openEnchanting(-1);
			if (first && !s.wear.empty())
				for (auto& it : session->w.inventory)
					if (it.id == s.wear)
						it.condition = s.wearTo;
			if (first && s.repair)
				for (size_t i = 0; i < session->w.inventory.size(); i++)
					if (const Object* o = session->w.game.object(session->w.inventory[i].id))
						if (o->type == "REPA")
						{
							session->openRepair(-1, i);
							break;
						}
			if (first && !s.recharge.empty())
			{
				int item = -1, gem = -1;
				for (size_t i = 0; i < session->w.inventory.size(); i++)
				{
					if (session->w.inventory[i].id == s.recharge)
						item = i;
					if (!session->w.inventory[i].soul.empty() && gem < 0)
						gem = i;
				}
				if (item >= 0 && gem >= 0)
					session->rechargeItem(item, gem);
				else
					logf("test: nothing to recharge %s with", s.recharge.c_str());
			}
			if (first && !s.join.empty())
			{
				if (s.joinRank < 0)
				{
					// JOIN:faction:-1 leaves it (the sweeps undo a quest's setup)
					session->w.pcRank.erase(s.join);
					session->w.pcExpelled.erase(s.join);
					logf("test: left %s", s.join.c_str());
				}
				else
				{
					// (chained: never below the rank the last chapter's story gave)
					auto had = session->w.pcRank.find(s.join);
					if (!chainMode || had == session->w.pcRank.end() || had->second < s.joinRank)
						session->w.pcRank[s.join] = s.joinRank;
					logf("test: joined %s at rank %d", s.join.c_str(), session->w.pcRank[s.join]);
				}
			}
			if (first && !s.cast.empty())
			{
				if (session->testLegit && !TestDriver::canCast(*session, s.cast))
					logf("drive: FAIL cast %s: not a known spell or a carried item (LEGIT)", s.cast.c_str());
				else
				{
					// the id as given when there is such a spell (or item), else with '_' as spaces
					std::string sel = s.cast;
					if (sel.compare(0, 5, "item:") != 0 && !session->w.game.spells.count(lower(sel)))
					{
						std::string sp = lower(sel);
						std::replace(sp.begin(), sp.end(), '_', ' ');
						if (session->w.game.spells.count(sp))
							sel = sp;
					}
					session->w.stats.selectedSpell = sel;
					session->castSpell();
				}
			}
			if (first && !s.soulKill.empty())
			{
				int ref = session->testFindRef(s.soulKill);
				// a living one (several can share the id)
				std::string want = session->w.refs.size() && ref >= 0 ? session->w.refs[ref].idLower : "";
				for (size_t i = 0; i < session->w.refs.size() && ref >= 0; i++)
					if (session->w.refs[i].idLower == want && !session->w.refs[i].dead && session->w.active(i))
					{
						ref = i;
						break;
					}
				if (session->w.active(ref) && !session->w.refs[ref].dead)
				{
					session->w.refs[ref].soulTrapUntil = session->w.time + 30.0f;
					session->killNpc(ref, false);          // no witness, no crime: the test isn't about the law
				}
				logf("test: soulkill %s %s", s.soulKill.c_str(), session->w.active(ref) ? "done" : "not loaded");
			}
			if (first && !s.brew.empty())
			{
				session->alchemySlots.clear();
				std::string rest = s.brew;
				while (!rest.empty())
				{
					size_t c = rest.find(':');
					session->alchemySlots.push_back(rest.substr(0, c));
					rest = c == std::string::npos ? "" : rest.substr(c + 1);
				}
				session->brewPotion();
			}
			// SLEEPUNTIL:h: whole hours from now to the next time the clock reads h (a full day when it already does)
			int sleepHours = s.sleep;
			if (first && s.sleepUntil >= 0)
			{
				int now = (int)floorf(fmodf(session->w.gameHour, 24.0f));
				sleepHours = ((s.sleepUntil % 24) - now + 24) % 24;
				if (sleepHours == 0)
					sleepHours = 24;
			}
			// (a rest still running from the step before, whose seconds were shorter: not started over)
			if (first && sleepHours > 0 && session->restDone >= 0 && session->screen == SCR_REST)
				logf("drive: SLEEP %d ignored: a rest is still running (%d of %d hours)", sleepHours, session->restDone, session->restTotal);
			else if (first && sleepHours > 0)
			{
				session->openRest(false);
				session->startRest(sleepHours);
				if (s.sleepForce == 2)
					session->restInterruptAt = -1;     // 2: nothing comes
				else if (s.sleepForce && session->restInterruptList.empty())
				{
					const LevelCell& lc = session->w.cells[session->w.current];
					auto rg = session->w.game.regions.find(lc.region);
					if (rg != session->w.game.regions.end())
						session->restInterruptList = rg->second.sleep;
				}
				if (s.sleepForce == 1)
					session->restInterruptAt = 1;
			}
			if (first && s.level > 0)
				session->w.stats.level = s.level;
			if (first && s.weather >= 0 && session->w.current >= 0)
			{
				World& ww = session->w;
				ww.setWeatherHere(s.weather);
				logf("test: weather %d in %s", s.weather, ww.cells[ww.current].region.c_str());
			}
			if (first && s.persuade >= 0 && session->dlg.open && !session->dlg.choices.empty())
				logf("drive: FAIL persuade %d ignored: a choice is open (%d choices): answer it first (CHOICE)", s.persuade, (int)session->dlg.choices.size());
			else if (first && s.persuade >= 0 && session->dlg.open)
				session->persuade(s.persuade);
			if (first && !s.tool.empty())
			{
				int ref = session->testFindRef(s.tool);
				InventoryItem* t = session->playerToolItem();
				if (session->w.active(ref) && t)
				{
					session->target = ref;
					session->useTool(*t);
				}
				else
					logf("test: no tool or %s not loaded", s.tool.c_str());
			}
			for (int k = 0; first && k < s.skillUps; k++)
				session->raiseSkill(s.skillUp);
			if (first && s.days > 0)
				session->w.gameHour += 24.0f * s.days;
			if (first && s.hour >= 0.0f)
			{
				session->w.gameHour = floorf(session->w.gameHour / 24.0f) * 24.0f + s.hour;
				session->w.weatherSeen = session->w.gameHour;      // (setting the hour is not time passing)
			}
			if (first && s.rep >= 0)
				session->w.pcReputation = s.rep;
			if (first && !s.setLocal.empty())
			{
				// id:var:value (id may hold underscores for spaces)
				size_t a = s.setLocal.find(':'), b = s.setLocal.rfind(':');
				if (a != std::string::npos && b > a)
				{
					std::string id = s.setLocal.substr(0, a), var = s.setLocal.substr(a + 1, b - a - 1);
					float v = atof(s.setLocal.c_str() + b + 1);
					int ri = session->w.findRefAnywhere(id);
					if (ri < 0)
					{
						std::string spaced = id;
						std::replace(spaced.begin(), spaced.end(), '_', ' ');
						ri = session->w.findRefAnywhere(spaced);
					}
					float* p = ri >= 0 && session->w.refs[ri].script >= 0 ? session->w.scripts[session->w.refs[ri].script].local(var) : nullptr;
					if (p)
						*p = v;
					logf("test: local %s.%s = %g%s", id.c_str(), var.c_str(), v, p ? "" : " (no such local)");
				}
			}
			if (first && !s.drop.empty())
			{
				World& ww = session->w;
				std::string id = lower(s.drop);
				if (ww.itemCount(id) > 0)
				{
					ww.removeItem(id, 1);
					ww.dropItemAt({ id, 1, false }, ww.player.feet, ww.player.yaw, 50.0f);
				}
				else
					logf("test: no %s to drop", id.c_str());
			}
			if (first && !s.setGlobal.empty())
			{
				session->w.setGlobal(s.setGlobal, s.globalValue);
				logf("test: global %s = %g", s.setGlobal.c_str(), s.globalValue);
			}
			if (first && !s.talk.empty())
			{
				World& ww = session->w;
				int ri = session->testFindRef(s.talk);
				if (ri < 0 || !ww.active(ri))
					logf("test: talk %s: not here", s.talk.c_str());
				else if (!ww.refs[ri].visible() || ww.refs[ri].dead)
					logf("test: talk %s: disabled or dead", s.talk.c_str());
				else
				{
					Ref& r = ww.refs[ri];
					if (r.ai == AI_COMBAT)
					{
						// an earlier test left them fighting (the sweep runs quests back to back)
						logf("test: talk %s: was fighting, calmed", s.talk.c_str());
						r.ai = AI_IDLE;
						r.fight = 0;
					}
					float fx = sinf(r.rot[2]), fy = cosf(r.rot[2]);
					float to[4] = { r.pos[0] + fx * 90.0f, r.pos[1] + fy * 90.0f, r.pos[2] + 10.0f, 0.0f };
					Player& p = ww.player;
					memcpy(p.feet, to, sizeof(p.feet));
					p.yaw = atan2f(r.pos[0] - to[0], r.pos[1] - to[1]);
					p.vz = 0.0f;
					p.fallTop = p.feet[2];
					p.landedFall = 0.0f;
					r.disposition = 100;
					session->playerActivate(ri);
					logf("test: talk %s (%s)", s.talk.c_str(), session->dlg.open ? "talking" : "no talk");
				}
			}
			if (first && s.quickSet.size() > 2)
			{
				session->w.stats.quickKeys[(s.quickSet[0] - '0') & 3] = s.quickSet.substr(2);
				logf("test: quick key %s", s.quickSet.c_str());
			}
			if (first && !s.spell.empty())
			{
				PlayerStats& ps = session->w.stats;
				std::string sid = lower(s.spell);
				if (!session->w.game.spells.count(sid))
					std::replace(sid.begin(), sid.end(), '_', ' ');    // ids with spaces: "vampire_blood_aundae"
				if (std::find(ps.spells.begin(), ps.spells.end(), sid) == ps.spells.end())     // (known once, as AddSpell)
					ps.spells.push_back(sid);
				float hp = ps.health;
				session->w.recomputeStats();
				ps.health = fminf(ps.healthMax, hp);
				logf("test: spell %s", sid.c_str());
			}
			if (first && s.effect >= 0)
			{
				// (the last number is the skill for the skill effects: fortify, drain, damage, restore, absorb skill)
				bool skillEffect = s.effect == 83 || s.effect == 21 || s.effect == 26 || s.effect == 78 || s.effect == 89;
				SpellEffect e = { s.effect, skillEffect ? s.effectAttr : -1, skillEffect ? -1 : s.effectAttr, s.effectMag, s.effectMag, s.effectSecs, 0 };
				session->applyEffectToPlayer(e, "test");
			}
			if (first && !s.moveTo.empty())
			{
				World& w = session->w;
				int ri = w.findRefAnywhere(s.moveTo);
				if (ri < 0)
					ri = w.findRefAnywhere(std::string(s.moveTo).replace(s.moveTo.find('_') == std::string::npos ? 0 : s.moveTo.find('_'), s.moveTo.find('_') == std::string::npos ? 0 : 1, " "));
				float pos[3] = { w.player.feet[0] + sinf(w.player.yaw) * 200.0f, w.player.feet[1] + cosf(w.player.yaw) * 200.0f,
					w.player.feet[2] };
				if (ri >= 0)
					w.relocate(ri, w.current, pos, w.player.yaw + 3.14159265f);
				else
					logf("test: %s not found", s.moveTo.c_str());
			}
			if (first && !s.placePC.empty())
				session->w.placeAt(s.placePC, 1, 256.0f, 0, session->w.player.feet, session->w.player.yaw);
			if (first && !s.follow.empty())
			{
				int ri = session->testFindRef(s.follow);
				if (ri >= 0)
				{
					session->w.refs[ri].aiPackage = AIPKG_FOLLOW;
					session->w.refs[ri].aiTarget = "player";
					session->w.refs[ri].aiDone = false;
					session->w.refs[ri].fight = 0;       // a companion, not a creature about to attack
					session->w.refs[ri].ai = AI_IDLE;
				}
			}
			if (first && s.evict >= 0)
				session->evictFarCells(s.evict);
			if (first && !s.check.empty())
			{
				int ri = session->testFindRef(s.check);
				if (s.check.compare(0, 8, "journal:") == 0)
				{
					std::string q = s.check.substr(8);
					for (auto& ch : q)
						ch = tolower(ch);
					auto it = session->w.journalIndex.find(q);
					logf("check: journal %s = %d", q.c_str(), it != session->w.journalIndex.end() ? it->second : 0);
				}
				else if (s.check.compare(0, 7, "global:") == 0)
				{
					std::string g = s.check.substr(7);
					for (auto& ch : g)
						ch = tolower(ch);
					auto it = session->w.globals.find(g);
					logf("check: global %s = %g", g.c_str(), it != session->w.globals.end() ? it->second : 0.0f);
				}
				else if (s.check == "player")
				{
					const PlayerStats& ps = session->w.stats;
					logf("check: player in %s at %.0f %.0f %.0f str %d int %d health %.0f/%.0f effects %d",
						session->w.cellName().c_str(), session->w.player.feet[0], session->w.player.feet[1],
						session->w.player.feet[2], ps.attributes[0], ps.attributes[1], ps.health, ps.healthMax,
						(int)session->w.effects.size());
				}
				else if (ri < 0)
					logf("check: %s not in memory", s.check.c_str());
				else
					logf("check: %s cell %s enabled %d taken %d dead %d at %.0f %.0f %.0f rot %.2f %.2f %.2f ai %d done %d", s.check.c_str(),
						session->w.cells[session->w.refs[ri].cell].file.c_str(), session->w.refs[ri].enabled,
						session->w.refs[ri].pickedUp, session->w.refs[ri].dead, session->w.refs[ri].pos[0],
						session->w.refs[ri].pos[1], session->w.refs[ri].pos[2], session->w.refs[ri].rot[0], session->w.refs[ri].rot[1],
						session->w.refs[ri].rot[2], session->w.refs[ri].aiPackage,
						session->w.refs[ri].aiDone);
				if (ri >= 0 && session->w.refs[ri].actor >= 0)
				{
					const Ref& cr = session->w.refs[ri];
					std::string p;
					for (int k : cr.path)
						p += " " + std::to_string((int)session->w.pathPoints[k].pos[0]) + "," + std::to_string((int)session->w.pathPoints[k].pos[1]);
					logf("check: %s moving: path%s stuck %.2f grid %d ai-state %d", s.check.c_str(), p.empty() ? " (straight)" : p.c_str(),
						cr.stuckTimer, session->w.time < cr.gridUntil, cr.ai);
				}
				// What it holds (containers, NPCs)
				if (ri >= 0 && !session->w.refs[ri].contents.empty())
				{
					std::string held;
					for (auto& c : session->w.refs[ri].contents)
						held += " " + std::to_string(c.first) + "x" + c.second;
					logf("check: %s holds%s", s.check.c_str(), held.substr(0, 200).c_str());
				}
				// Its script's locals (what a scripted scene counted)
				int sc = ri >= 0 ? session->w.refs[ri].script : -1;
				if (sc >= 0 && sc < (int)session->w.scripts.size() && session->w.scripts[sc].script)
				{
					const ScriptInstance& si = session->w.scripts[sc];
					std::string text;
					for (size_t k = 0; k < si.locals.size() && k < si.script->localNames.size(); k++)
						text += " " + si.script->localNames[k] + "=" + std::to_string((int)si.locals[k]);
					logf("check: %s script %s%s", s.check.c_str(), si.script->name.c_str(), text.c_str());
				}
			}
			if (first && !s.give.empty())
				session->testGive(s.give, s.giveCount, chainMode);
			if (first && !s.place.empty())
				session->testPlace(s.place, s.placeDist);
			if (first && !s.hit.empty())
				session->testHit(s.hit);
			if (first && !s.journal.empty())
			{
				// CHAIN (a chapter run from the last one's save): setup only raises, never undoes progress
				if (!chainMode || session->w.getJournal(s.journal) < s.journalIndex)
					session->w.setJournal(s.journal, s.journalIndex);
				logf("test: journal %s %d", s.journal.c_str(), s.journalIndex);
			}
			if (first && !s.gotoCell.empty())
				session->testGoto(s.gotoCell);
			if (first && s.choiceValue > 0 && session->dlg.open)
			{
				bool found = false;
				for (auto& ch : session->dlg.choices)
					if (ch.second == s.choiceValue)
					{
						logf("autoinput: choice value %d (%s)", s.choiceValue, ch.first.c_str());
						dialogueChoose(session->dlg, session->w, *session, ch.second);
						found = true;
						break;
					}
				if (!found)
					logf("autoinput: choice value %d not offered (%d choices)", s.choiceValue, (int)session->dlg.choices.size());
			}
			if (first && s.choice > 0 && session->dlg.open)
			{
				// As in the game: only a choice the talk offers (the k-th button)
				if (s.choice <= (int)session->dlg.choices.size())
				{
					int value = session->dlg.choices[s.choice - 1].second;
					logf("autoinput: choice %d (%s)", s.choice, session->dlg.choices[s.choice - 1].first.c_str());
					dialogueChoose(session->dlg, session->w, *session, value);
				}
				else
					logf("autoinput: choice %d not offered (%d choices)", s.choice, (int)session->dlg.choices.size());
			}
			if (first && !s.topic.empty() && session->dlg.open)
			{
				logf("autoinput: topic %s (available: %d)", s.topic.c_str(), (int)session->dlg.topics.size());
				// A player can only pick what the list shows: a topic not in it is a failure (asked anyway, so
				// the rest of the test still runs)
				const Topic* t = session->w.game.topic(s.topic);
				bool listed = false;
				for (auto& name : session->dlg.topics)
					listed |= t && name == t->name;
				if (t && !listed)
				{
					std::string by = dialogueNamedBy(t->lower);
					logf("drive: FAIL topic %s not offered (%s%s%s, %s)", t->name.c_str(),
						session->w.knownTopics.count(t->lower) ? "known" : "never learned",
						by.empty() ? "" : "; named by ", by.empty() ? "" : (by + ", who had no answer").c_str(),
						dialogueFindInfo(session->w, *t, session->dlg.ref, -1) ? "the speaker has an answer" : "no answer from the speaker");
				}
				if (!session->dlg.choices.empty())
					logf("drive: FAIL topic %s ignored: a choice is open (%d choices): answer it first (CHOICE)", s.topic.c_str(),
						(int)session->dlg.choices.size());
				// (LEGIT: not asked; a player has no way to)
				if (listed || !t || !session->testLegit)
					dialogueTopic(session->dlg, session->w, *session, s.topic);
			}
			if (s.waitMessage && !session->messages.empty())
			{
				logf("autoinput: dismiss \"%.50s\"", session->messages.front().text.c_str());
				down = held = KEY_A;
				inputTime = s.secs;
			}
			if (first && s.teleport && !s.tpInside && session->w.current >= 0 && session->w.cells[session->w.current].interior)
			{
				// from inside to world coordinates: out to the exterior cell there (as a door would)
				int dest = session->w.gridCell((int)floorf(s.tp[0] / 8192.0f), (int)floorf(s.tp[1] / 8192.0f));
				if (dest >= 0)
				{
					session->travelCell = dest;
					memcpy(session->travelPos, s.tp, sizeof(session->travelPos));
					session->travelYaw = C3D_AngleFromDegrees(s.tp[3]);
					logf("test: out to %s", session->w.cells[dest].name.c_str());
				}
			}
			else if (first && s.teleport)
			{
				Player& p = session->w.player;
				p.feet[0] = s.tp[0];
				p.feet[1] = s.tp[1];
				p.feet[2] = s.tp[2];
				p.yaw = C3D_AngleFromDegrees(s.tp[3]);
				p.pitch = 0.0f;
				p.vz = 0.0f;
				p.fallTop = p.feet[2];         // a test teleport isn't a fall
				p.landedFall = 0.0f;
			}
			driver.keepFloating(*session);
			if (driver.busy())
				driver.update(*session, in, down, dt);
			touching = false;
			if (first && s.tapX >= 0)
			{
				ui.tapped = true;
				ui.tapX = s.tapX;
				ui.tapY = s.tapY;
			}
			if (first && s.drag)
			{
				ui.touching = true;
				ui.touchX = 160;
				ui.touchY = 100;
				ui.dragDX = s.dragX;
				ui.dragDY = s.dragY;
			}
			// A finger held (TOUCH): down at the step's spot every frame, slid there from where the step before held it;
			// a step without one lifts it
			static int heldX = -1, heldY = -1;
			if (s.touchX >= 0)
			{
				ui.touching = true;
				ui.touchX = s.touchX;
				ui.touchY = s.touchY;
				if (heldX >= 0)
				{
					ui.dragDX = s.touchX - heldX;
					ui.dragDY = s.touchY - heldY;
				}
			}
			heldX = s.touchX;
			heldY = s.touchY;
			inputTime += dt;
			if (first)
			{
				Player& p = session->w.player;
				logf("autoinput: step %d [%s] feet %.0f %.0f %.0f %s screen %d msgs %d ctrl %d target %s pending %d", (int)inputIndex,
					session->w.cellName().c_str(), p.feet[0], p.feet[1], p.feet[2],
					p.swimming ? "water" : p.onGround ? "ground" : "air", session->screen, (int)session->messages.size(),
					session->w.controlsEnabled, session->target >= 0 ? session->w.refs[session->target].id.c_str() : "-",
					(int)session->pendingMenus.size());
			}
			// (a flight takes as long as its distance needs: the step's seconds are a guess, FLYTO knows better)
			float stepSecs = s.secs;
			if (driver.busy() && driver.kind == TestDriver::FLY && driver.flyAllow > stepSecs)
				stepSecs = driver.flyAllow;
			if (driver.busy() && inputTime >= stepSecs)
				driver.fail("timeout");
			if (inputTime >= stepSecs || (stepBlocking && !driver.busy()))
			{
				if (inputTime >= 15.0f)
					logf("autoinput: step %zu took %.1f s (limit %.0f)", (size_t)inputIndex, inputTime, stepSecs);
				stepBlocking = false;
				inputIndex++;
				inputTime = 0.0f;
				if (inputIndex == autoinput.size())
				{
					logf("autoinput: end feet %.0f %.0f %.0f screen %d", session->w.player.feet[0], session->w.player.feet[1],
						session->w.player.feet[2], session->screen);
					autoShotNow = true;
					session->save();
					logExit();       // native test build: the run is over
					nativeVideoClose();
					exit(0);
				}
			}
		}
		else if (touching)
		{
			ui.touching = true;
			ui.touchX = tp.px;
			ui.touchY = tp.py;
			if (touchWasDown)
			{
				ui.dragDX = tp.px - lastTouchX;
				ui.dragDY = tp.py - lastTouchY;
				if (abs(tp.px - pressX) + abs(tp.py - pressY) > kTapSlop)
					dragged = true;
			}
			else
			{
				dragged = false;
				pressX = tp.px;
				pressY = tp.py;
			}
			lastTouchX = tp.px;
			lastTouchY = tp.py;
		}
		else if (touchWasDown && !dragged)
		{
			ui.tapped = true;
			ui.tapX = lastTouchX;
			ui.tapY = lastTouchY;
		}
		touchWasDown = touching;
		ui.down = down;
		ui.held = held;
		ui.up = up;
		ui.stickY = inputIndex < autoinput.size() && loaded ? autoinput[inputIndex].stickY : readStickScroll();
		uiBeginFrame(ui);

		if (session->wantName)
		{
			if (session->autotest)
				session->setName("Tester");
			else
			{
				SwkbdState kb;
				char name[32] = {};
				swkbdInit(&kb, SWKBD_TYPE_NORMAL, 2, 24);
				swkbdSetHintText(&kb, "What is your name?");
				swkbdSetValidation(&kb, SWKBD_NOTEMPTY_NOTBLANK, 0, 0);
				SwkbdButton button = swkbdInputText(&kb, name, sizeof(name));
				session->setName(button == SWKBD_BUTTON_CONFIRM ? name : "Stranger");
				lastTick = svcGetSystemTick();
			}
		}
		// The name of the spell / item being made, or the journal's search: the system keyboard, starting from the
		// text there now (a name can't be left blank; an empty search shows everything again)
		if (session->wantText)
		{
			if (session->autotest)
				session->setText(true, session->typedText);
			else
			{
				SwkbdState kb;
				char text[32] = {};
				bool search = session->wantText == Session::TEXT_SEARCH;
				swkbdInit(&kb, SWKBD_TYPE_NORMAL, 2, 31);
				swkbdSetHintText(&kb, search ? "Search" : session->screen == SCR_ENCHANT ? "Name the item" : "Name the spell");
				swkbdSetInitialText(&kb, session->textNow().c_str());
				if (!search)
					swkbdSetValidation(&kb, SWKBD_NOTEMPTY_NOTBLANK, 0, 0);
				SwkbdButton button = swkbdInputText(&kb, text, sizeof(text));
				session->setText(button == SWKBD_BUTTON_CONFIRM, text);
				lastTick = svcGetSystemTick();
			}
		}
		// A movie: the game waits; A, B or START skips it
		if (loaded && session->moviePlaying())
		{
			if (down & (KEY_A | KEY_B | KEY_START))
				session->stopMovie();
			else
				session->movieUpdate(dt);
			audioUpdate();                    // (the movie's sound streams on the music channel: the game's update that feeds it isn't running)
			C3D_FrameBegin(C3D_FRAME_SYNCDRAW);
			linearRetire();
			C2D_Prepare();
			C3D_DepthTest(false, GPU_ALWAYS, GPU_WRITE_COLOR);
			C2D_TargetClear(top, C2D_Color32(0, 0, 0, 255));
			C2D_SceneBegin(top);
			session->movieDraw();
			C2D_TargetClear(bottom, C2D_Color32(0, 0, 0, 255));
			C2D_SceneBegin(bottom);
			uiTextCentered(160, 110, 0.45f, col::textDim, "A: skip");
			C2D_Flush();
			MARK("frame end");
			g_mainFrames++;
			C3D_FrameEnd(0);
			continue;
		}
		if (loaded)
		{
			if (down & KEY_START)
				session->toggleGameMenu();
			u64 updStart = svcGetSystemTick();
			MARK("session update");
			session->frameDt = dt;         // (the frame's own time: a menu's panning goes on while the world stands still)
			session->update(in, session->worldPaused() ? 0.0f : dt);      // (a menu stops the world; the test driver keeps its own clock)
#ifdef MW3DS_NATIVE_LUA
			luaScriptsUpdate(session->worldPaused() ? 0.0f : dt);
#endif
			MARK("after update");
			extern float g_profWorldMs;
			g_profWorldMs += (svcGetSystemTick() - updStart) * 1000.0f / SYSCLOCK_ARM11;
		}

		// Death screen asked to load the last save: start the session over from it
		if (loaded && session->wantReload)
		{
			bool testGodKept = session->testGod, testGodBlowsKept = session->testGodBlows, testLegitKept = session->testLegit;
			drawLoading(top, bottom, "Loading...");
			std::string path = session->reloadPath.empty() ? kSavePath : session->reloadPath;
			logf("reload from %s, heap used %d KB", path.c_str(), mallinfo().uordblks / 1024);
#ifdef MW3DS_NATIVE_LUA
			luaScriptsStop();
#endif
			session->shutdown();
			logf("reload: after shutdown, heap used %d KB", mallinfo().uordblks / 1024);
			delete session;
			logf("reload: after the old session, heap used %d KB, %d zopen streams open", mallinfo().uordblks / 1024, zOpenCount());
			session = new Session();
			session->dataDir = dataDir;
			{
				LoadingProgress progress(top, bottom, "Loading...");
				loaded = session->start(dataDir, "", path.c_str());
				if (loaded)
				{
					session->vm.load(session->w);
					uiLoadTheme(dataDir, session->w.game.ui);
					loadingArtCatalog(session->w.game.art.splash);
#ifdef MW3DS_NATIVE_LUA
					luaScriptsStart(dataDir, session);
#endif
				}
			}
			session->savePath = kSavePath;
			// a test reload: still a test (and still invincible if it was)
			session->autotest = !autoinput.empty();
			session->testGod = testGodKept;
			session->testGodBlows = testGodBlowsKept;
			session->testLegit = testLegitKept;
			lastTick = svcGetSystemTick();
			continue;
		}

		// A door to another cell: show the loading screen for a frame, then load
		if (loaded && session->travelCell >= 0)
		{
			std::string text = "Loading " + session->w.cells[session->travelCell].name + "...";
			drawLoading(top, bottom, text.c_str());
			LoadingProgress progress(top, bottom, text);
			session->finishTravel();
			lastTick = svcGetSystemTick();
			continue;
		}

		RenderCamera cam = { { session->w.player.feet[0], session->w.player.feet[1],
			playerEyeZ(session->w.player) }, session->w.player.yaw, session->w.player.pitch };
		if (loaded)
			session->viewCamera(cam);            // third person: behind the player
		bool autocamShot = false;
		if (poseIndex < autocam.size() && loaded)
		{
			const std::string& want = autocam[poseIndex].cell;
			int ci = want.empty() ? session->w.current : session->w.cellIndex(want);
			if (ci >= 0 && ci != session->w.current)
			{
				drawLoading(top, bottom, ("Loading " + want + "...").c_str());
				const LevelCell& lc = session->w.cells[ci];
				if (!lc.interior)
				{
					session->w.player.feet[0] = (lc.gx + 0.5f) * 8192.0f;
					session->w.player.feet[1] = (lc.gy + 0.5f) * 8192.0f;
				}
				session->w.enterCell(ci);
				lastTick = svcGetSystemTick();
				continue;
			}
			cam = autocam[poseIndex].cam;
			if (++poseFrames == 4)
				autocamShot = true;
		}

		u64 workEnd = svcGetSystemTick();       // the frame's update, before waiting for the GPU
		// The first frames after a load say how far they get (a GPU hang would stop in FrameBegin)
		static int traced = 0;
		bool trace = loaded && traced < 3;
		if (trace)
			logf("frame %d: begin", traced);
		MARK("frame begin");
		C3D_FrameBegin(C3D_FRAME_SYNCDRAW);
		linearRetire();                         // the GPU is done with what the update freed
		if (trace)
			logf("frame %d: GPU done with the previous frame", traced);
		if (autocamShot)
		{
			char path[64];
			snprintf(path, sizeof(path), "sdmc:/3ds/chaotic-mw3ds-integration/shot_%02d.bmp", (int)poseIndex);
			screenshotSave(path);
			poseIndex++;
			poseFrames = 0;
			if (poseIndex == autocam.size())
				logf("autocam done");
		}
		if ((autoShot && t >= 3.0f) || autoShotNow)
		{
			autoShot = false;
			logf("autoshot: %s", screenshotSave("sdmc:/3ds/chaotic-mw3ds-integration/shot.bmp") ? "saved" : "FAILED");
		}
		if (stepShot)
		{
			stepShot = false;
			char path[64];
			snprintf(path, sizeof(path), "sdmc:/3ds/chaotic-mw3ds-integration/shot_step_%02d.bmp", stepShots++);
			logf("stepshot: %s %s", path, screenshotSave(path) ? "saved" : "FAILED");
		}
		if (!driver.failShot.empty())
		{
			logf("drive: screenshot %s %s", driver.failShot.c_str(), screenshotSave(driver.failShot.c_str()) ? "saved" : "FAILED");
			driver.failShot.clear();
		}
		// MW3DS_FAILFAST=1: the run ends at its first failure (after its screenshot): a fix is tried on that, not on the
		// failures it drags after it, each a step running to its limit
		else if (g_testFailed && getenv("MW3DS_FAILFAST"))
		{
			logf("autoinput: stopped at the first failure (MW3DS_FAILFAST)");
			logExit();
			nativeVideoClose();
			exit(0);
		}

		if (loaded)
			session->updateLocalMap();

		// Stereo 3D: eases in and out; the screen leaves 3D mode only once the depth is gone
		float slider = osGet3DSliderState();
		float target = loaded && !autoShotNow && poseIndex >= autocam.size() ? session->stereoTarget(slider, dt) : 0.0f;
		float& amount = session->stereoAmount;
		amount = target > amount ? fminf(target, amount + dt * 2.0f) : fmaxf(target, amount - dt * 2.0f);
		bool wantStereo = amount > 0.0f || target > 0.0f;
		if (wantStereo != stereoOn)
		{
			gfxSet3D(wantStereo);
			stereoOn = wantStereo;
		}
		// Half the eye separation in world units at full slider (a person's is ~4.5 units): depth
		// between near and far scales with it. The focus (renderer.cpp) sets what sits on the screen
		const float kMaxEyeShift = 3.0f;
		float shift = slider * kMaxEyeShift * amount;
		// Outdoors the fog closes in while frames run long, and with the weather
		float fogScale = 1.0f;
		if (loaded && !session->w.cells[session->w.current].interior)
			fogScale = session->viewScale * session->w.weatherFogScale();
		if (loaded)
			session->w.drawScale = fogScale;

		rendererSetGamma(session->gammaPercent / 100.0f);
		const u8* fog = loaded ? session->w.here().fog : (const u8*)"\0\0\0\xff";
		u32 clear = (fog[0] << 24) | (fog[1] << 16) | (fog[2] << 8) | 0xFF;
		if (loaded)
		{
			// Day and night outdoors: the light, sky and fog for this hour
			float land[3], sky[3], dayFog[3];
			session->w.daylight(land, sky, dayFog);
			bool outdoors = !session->w.cells[session->w.current].interior && session->w.game.hasWeather;
			// Night Eye (magnitude percent) and Light brighten what the player sees
			float boost = 1.0f + fminf(1.0f, session->w.effectTotal(43) / 100.0f) * 0.8f
				+ (session->w.effectTotal(41) > 0.0f ? 0.25f : 0.0f);
			if (boost > 1.0f)
			{
				for (int c = 0; c < 3; c++)
					land[c] = fminf(2.0f, land[c] * boost);
				outdoors = true;           // the tint applies indoors too while it lasts
			}
			// Under water: murky blue-green, close fog, dimmer light
			Cell& here = session->w.here();
			if (here.hasWater() && playerEyeZ(session->w.player) < here.waterZ)
			{
				static const float murk[3] = { 0.08f, 0.2f, 0.24f }, dim[3] = { 0.45f, 0.65f, 0.75f };
				for (int c = 0; c < 3; c++)
				{
					dayFog[c] = murk[c];
					land[c] *= dim[c];
				}
				outdoors = true;
				fogScale *= 0.15f;
			}
			rendererSetDaylight(land, sky, dayFog, outdoors);
			if (outdoors)
				clear = ((u32)(dayFog[0] * 255) << 24) | ((u32)(dayFog[1] * 255) << 16) | ((u32)(dayFog[2] * 255) << 8) | 0xFF;
		}
		clear = rendererGammaClear(clear);
		float eyeCmd = 0.0f;
		float aimDepth = stereoOn && loaded ? session->aimDepth() : 0.0f;
		int hudDrawsLeft = 0;
		for (int eye = 0; eye < (stereoOn ? 2 : 1); eye++)
		{
			C3D_RenderTarget* target3d = eye ? topRight : top;
			C3D_RenderTargetClear(target3d, C3D_CLEAR_ALL, clear, 0);
			C3D_FrameDrawOn(target3d);
			float cmdBefore = C3D_GetCmdBufUsage();
			if (loaded)
				rendererDrawWorld(session->w, cam, stereoOn ? (eye ? shift : -shift) : 0.0f, eye == 1, fogScale);
			if (loaded && poseIndex >= autocam.size())
				session->drawExtras(cam.pos, eye == 1);
			if (eye == 0)
				eyeCmd = C3D_GetCmdBufUsage() - cmdBefore;

			C2D_Prepare();
			C3D_DepthTest(false, GPU_ALWAYS, GPU_WRITE_COLOR);
			// The world's last draw leaves its blend / alpha test / culling behind: the UI needs
			// blending (glyphs are alpha-only), no alpha test, both faces
			C3D_AlphaBlend(GPU_BLEND_ADD, GPU_BLEND_ADD, GPU_SRC_ALPHA, GPU_ONE_MINUS_SRC_ALPHA, GPU_SRC_ALPHA,
				GPU_ONE_MINUS_SRC_ALPHA);
			C3D_AlphaTest(false, GPU_ALWAYS, 0);
			C3D_CullFace(GPU_CULL_NONE);
			C2D_SceneBegin(target3d);
			// The HUD (subtitles, notes, crosshair) floats a little in front of the world: flat on the screen
			// surface, it sat behind what's nearer than the stereo focus (the speaker, the weapon) while
			// covering it, a depth clash that makes text hard to read. Left eye right, right eye left
			float hudShift = stereoOn ? slider * 3.0f : 0.0f;
			C2D_ViewReset();
			C2D_ViewTranslate(eye ? -hudShift : hudShift, 0.0f);
			// The crosshair and the label of what it's on sit at the depth of what it points at (drawn
			// flat, they doubled while the eyes looked at the target): its stereo offset, less the HUD's
			session->aimShift = 0.0f;
			session->hudEye = eye;
			session->hudEyes = stereoOn ? 2 : 1;
			if (stereoOn && loaded)
				session->aimShift = rendererStereoPixels(aimDepth, eye ? shift : -shift) - (eye ? -hudShift : hudShift);
			extern int g_uiDraws;
			g_uiDraws = 0;
			if (loaded)
				session->drawTop();
			else
				uiTextCentered(200, 110, 0.6f, col::header, "Load failed - see sdmc:/3ds/chaotic-mw3ds-integration/log.txt");
			// The same HUD in both eyes: a pass that drew a different number of things is a one-eye element
			if (loaded && stereoOn)
			{
				if (eye == 0)
					hudDrawsLeft = g_uiDraws;
				else if (g_uiDraws != hudDrawsLeft)
					session->noteHudMismatch(hudDrawsLeft, g_uiDraws);
			}
			// citro2d draws what it queued only when flushed, into whatever target is bound then: without this
			// the left eye's HUD went out after the right eye's target was bound, and both HUDs landed in one eye
			C2D_Flush();
			C2D_ViewReset();
		}
		C2D_TargetClear(bottom, C2D_Color32(10, 8, 6, 255));
		C2D_SceneBegin(bottom);
		if (loaded)
			session->drawBottom();
		cmdPeak = fmaxf(cmdPeak, C3D_GetCmdBufUsage());
		if (trace)
			logf("frame %d: built (%d%% of the command buffer), submitting", traced, (int)(C3D_GetCmdBufUsage() * 100.0f));
		MARK("frame end");
		g_mainFrames++;
		C3D_FrameEnd(0);
		if (trace)
			logf("frame %d: submitted", traced++);
		if (loaded)
		{
			session->noteRenderCost(C3D_GetProcessingTime(), C3D_GetDrawingTime(), stereoOn, eyeCmd);
			float updateMs = (float)(workEnd - now) * 1000.0f / SYSCLOCK_ARM11;
			if (poseIndex >= autocam.size() && inputIndex >= autoinput.size())
				session->adaptView(fmaxf(updateMs + C3D_GetProcessingTime(), C3D_GetDrawingTime()));
		}

		frames++;
		float statSecs = (float)(now - statTick) / SYSCLOCK_ARM11;
		if (statSecs >= 1.0f)
		{
			session->fps = frames / statSecs;
			session->cpuMs = C3D_GetProcessingTime();
			session->gpuMs = C3D_GetDrawingTime();
			extern float g_profActorsMs, g_profWorldMs;
			float talk[3] = {};
			extern int g_drawnBatches, g_culledBatches;
			(void)talk;
			logf("profile per frame: update %.2fms (world %.2f player %.2f stream %.2f ai %.2f scripts %.2f other %.2f) "
				"actors drawn %.2fms, batches %d drawn %d culled, 3D %s",
				g_profWorldMs / frames, g_profParts[PROF_WORLD] / frames, g_profParts[PROF_PLAYER] / frames,
				g_profParts[PROF_STREAM] / frames, g_profParts[PROF_AI] / frames, g_profParts[PROF_SCRIPTS] / frames,
				g_profParts[PROF_OTHER] / frames, g_profActorsMs / frames, g_drawnBatches, g_culledBatches,
				stereoOn ? "on" : "off");
			logf("view distance %d%%, frame work %.2fms", (int)(session->viewScale * 100.0f), session->workCost);
			g_profActorsMs = g_profWorldMs = 0.0f;
			for (auto& p : g_profParts)
				p = 0.0f;
			extern int g_skippedDraws;
			logf("fps %.1f cpu %.2fms gpu %.2fms linearFree %luKB heapUsed %dKB gpu commands peak %d%%%s",
				session->fps, session->cpuMs, session->gpuMs, linearSpaceFree() / 1024, mallinfo().uordblks / 1024,
				(int)(cmdPeak * 100.0f), g_skippedDraws ? " (buffer full: draws skipped)" : "");
			cmdPeak = 0.0f;
			g_skippedDraws = 0;
			uiCheckTheme();                   // the UI's textures still as loaded (a monitor)
			frames = 0;
			statTick = now;
		}
	}

	logf("exit");
#ifdef MW3DS_NATIVE_LUA
	luaScriptsStop();
#endif
	session->shutdown();
	delete session;
	audioExit();
	uiExit();
	rendererExit();
	C2D_Fini();
	C3D_Fini();
	if (romfs)
		romfsExit();
	irrstExit();
	logExit();
	gfxExit();
	return 0;
}
