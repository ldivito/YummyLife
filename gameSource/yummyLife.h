#ifndef YUMMY_LIFE_INCLUDED
#define YUMMY_LIFE_INCLUDED

#include <vector>
#include <string>

#include "minorGems/game/game.h"
#include "minorGems/game/gameGraphics.h"

// Returns a translation of the key if avaliable, otherwise returns inDefault
const char* translateWithDefault(const char* inTranslationKey, const char* inDefault = nullptr);

class YummyLife {
    public:
        static void gameStep();
        static void drawLeaderboardName(doublePair pos);

        static void livingLifeStep();
        static void livingLifeDraw();
        static bool handlePlayerCommand(char* inCommand);

        class Gallery{
            public:
                static void initGallery(const char* galleryDirPath);
                static void drawGallery(doublePair pos);
                static void setGalleryMaxDimensions(int maxWidth, int maxHeight);
                static void setGalleryMaxDimensions(doublePair maxDimentions);
                static void loadGalleryIndex(int index);
                static int getGalleryImageIndex();
                static int loadNextGalleryImage();
                static int loadPreviousGalleryImage();
                static int loadRandomGalleryImage(int excludeIndex = -1);
                static int getGallerySize();
                ~Gallery();
        };

        class API{
            static const char* getValueFromJSON(const char* json, const char* key);
            public:
                // Github version functions
                static const char* getLatestVersionTag(const char* repoTag); // Calls a web API - Expect delays
                static void parseVersionTag(const char* versionTag, int* major, int* minor);
                static const char* getGitHubRepoURL(); // Unused
        };

        class AFK{
            static bool is_afk;

            static int numCycles;

            static int timesEaten;

            static doublePair startAfkPos;
            static time_t startAfkTime;

            static bool is_enabled;
            static const char* statusMessage;


            static time_t waitStartTime;
            static float waitingSeconds;
            static bool bIsWaiting;
            static void wait(float seconds);
            static void stopWaiting();
            static bool updateWaitingStatus();
            static int secondsWaited();

            public:
                static void step();
                static void setAFK(bool afk, const char* msg = nullptr);
                static void setEnabled(bool disable, const char* msg = nullptr);
                static bool isEnabled(){return is_enabled;}
                static const char* getStatusMessage(){return statusMessage;}
                static time_t getStartAfkTime(){return startAfkTime;}
                static bool isAFK(){return is_afk;}
                static bool isWaiting(){return bIsWaiting;}
                static int getTimesEaten(){return timesEaten;}
        };

        // Handles the downloading of live resources (e.g. images) from the GitHub repo
        class LiveResources {
            public:
                static const char* getGitHubLiveResourcesPath();
                static bool ensureDirectoriesExistForFile(const char* filepath);
                static bool downloadLiveResourceFile(const char* path, const char* localPath);
                static void initLiveResources(const char* clientVersionTag); // Downloads/updates all live resources
        };

        // Handles local and shared account data
        class AccountManager {
            public:
                struct Account {
                    enum Type {
                        LOCAL,
                        SHARED
                    };
                    public:
                        Type type;

                        std::string leaderboardName;
                        std::string notes; // May be empty

                        // Local accounts have these fields
                        std::string email;
                        std::string key;

                        // Shared accounts have these fields
                        bool isOwner = false;
                        std::string account_access_token;
                        std::string owner_access_token; // May be empty

                };
                static void loadSavedAccounts(); // Reads accounts from disk
                static void saveAccounts(); // Saves accounts to disk
                static int addAccountLocal(const char* email, const char* key, const char* notes, const char* leaderboardName = nullptr);
                static int addAccountShared(const char* account_access_token, const char* notes, const char* leaderboardName, const char* owner_access_token = nullptr);
                static bool deleteAccountAtIndex(int index); // Returns true on success
                static int findAccountByIndex(int index, Account* outAccount);
                static int findMatchingLocalAccount(const char* email, const char* key, Account* outAccount = nullptr);

                // OHOLCurse API functions for shared accounts
                static const char* standerdizeToken(const char* token);
                static bool createSharedAccount(const char* email, const char* key, const char* lb_name, int& account_index_out); // Create a shared account
                static bool fetchSharedAccountInfo(const char* account_access_token, std::string& out_email, std::string& out_leaderboardName, int& uses_left, double& expiration);
                static bool loginSharedAccount(const char* account_access_token, const char* challenge, std::string& out_hashed_challenge, std::string& out_email);
                static bool editSharedAccount(const char* account_owner_token, const char* action, const char* value = nullptr);

                static std::vector<Account> accounts;
                static int loginSharedAccountIndex;
        };

        class FriendCodeSharing {

            static std::string lastSessionToken;
            static std::string lastChallenge;

            public:
                static bool isSharedFriendToken(const char* twinCode);
                static const char* begin(const char* friendToken); // Sends API request and returns the challenge hash
                static bool complete(const char* email, const char* hashedChallenge); // Completes the login process with the challenge response
        };

        // Chat scrollback: history of recent nearby speech, toggled with a
        // key. Lines that mention our first name are highlighted.
        // Local fork extension: attention-ping EVENT entries (addEvent).
        class ChatLog {
            public:
                struct Entry {
                    enum Kind { SPEECH, MENTION, EVENT };
                    Kind kind;
                    std::string name;
                    std::string text;
                    doublePair pos; // Position associated with this entry
                    float distanceToUs; // Distance from our character to this entry
                    time_t timestamp; // When this entry was added
                    int age;            // EVENT only: our age when it happened
                    float color[3];     // EVENT only
                };
            private:

            static std::vector<Entry> entries;
            static int scrollPos;   // -1 = stuck to bottom; >= 0 = index of top visible line
            static doublePair lastDistanceCalcPos;
            // whole-word match of our first name in (all-caps) speech
            static bool mentionsUs(const char* speech);
            static void refreshDistancesForCurrentPosition();

            public:
                static int filterLevel; // inf, 5, 10, 15
                static int indexChatHovered; // index of the currently hovered chat entry, -1 if none

                static void add(const char* speakerName, const char* text, bool isSelf,  time_t timestamp, const doublePair& pos);
                // age-stamped ping event line (fork extension); never
                // distance-filtered
                static void addEvent(const char* text, float r, float g, float b);
                static Entry* getHoveredEntry();
                // wheel scrolling while the panel is open; dir +1 = up (back
                // in time), -1 = down
                static void scroll(int dir);
                // snap back to the newest lines
                static void resetScroll();
                static void draw();     // call from livingLifeDraw when bShow
                static void newLife();
        };

        // Queued mouse CLICKS, captured when the client would otherwise
        // discard them (an action is already awaiting server ack) and
        // replayed through pointerDown once it lands. Stores clicks, not
        // actions: what the click MEANS is re-derived against the current
        // map at replay time. Never talks to the server.
        class ActionQueue {
            struct Entry {
                double time;      // enqueue time, for the staleness cap
                float  clickX;    // absolute world units, as passed to pointerDown
                float  clickY;
                char   modClick;  // snapshotted; never recomputed at replay
                int    actorID;   // object held when the click was made
                int    targetX;   // derived cell, for the predicate only
                int    targetY;
                char   isMove;    // empty target cell: skip the predicate
            };
            static std::vector<Entry> entries;

            public:
                static bool bEnabled;
                static int maxItems;    // config: action_queue_max_items
                static int maxAge;      // config: action_queue_max_age, seconds

                static void enqueue(float clickX, float clickY, char modClick,
                        int actorID, int targetX, int targetY, char isMove);
                static bool frontEntry(float* outClickX, float* outClickY,
                        char* outModClick, int* outActorID,
                        int* outTargetX, int* outTargetY, char* outIsMove);
                static void popFront();
                static void expire(double now, double maxAge);
                static void clear();
                static unsigned size();
                static void draw();
        };

        // Attention pings: sound + screen flash when something needs the
        // player's attention (name mentioned, baby born, got cursed)
        class Pings {
            static SoundSpriteHandle chimeSound;
            static SoundSpriteHandle curseSound;

            static double flashStartTime;   // <= 0 when no flash active
            static float flashColor[3];
            static double lastNamePingTime;
            static double lastBabyPingTime;
            static double lastCursePingTime;
            static int lastOwnCurseLevel;   // -1 = unknown (no CU seen yet this life)
            static double lastAgeSeen;      // -1 = unknown (first update records only)

            static char milestoneMsg[64];   // on-screen label for age milestones
            static double milestoneMsgTime;
            static float milestoneColor[3];

            static void cursePing();
            static void agePing(const char* msg);
            static void labelPing(const char* msg, bool curseSound,
                    float r, float g, float b);

            static double lastAfkReplyTime;

            static bool speechMentionsUs(const char* speech);
            static void playChime(bool curse);
            static void flash(float r, float g, float b);

            public:
                static bool bEnabled;
                static bool bOnNameMention;
                static bool bOnBabyBorn;
                static bool bOnCursed;
                static bool bOnAgeMilestone;
                static bool bOnFamilyDying;
                static bool bAfkAutoReply;
                static bool bFlashScreen;

                // family-survival warning (called from HetuwMod)
                static void familyAlert(const char* msg);

                // speakerID != ourID is checked by the caller
                static void onPlayerSays(int speakerID, const char* speech, int curseFlag);
                static void onBabyBorn();
                static void onSelfCurseLevel(int curseLevel);
                static void stepAge(double age, char gender);
                static void newLife();
                static void draw();     // flash overlay, call from livingLifeDraw
                static void cleanUpSounds();
        };

        // Vanilla paper-style UI kit: draws overlay backgrounds using the
        // game's own notePaper/hintSheet art, with a procedural parchment
        // fallback when a sprite can't stretch to the content gracefully.
        class Paper {
            static SpriteHandle notePaperSprite;   // 512x256
            static SpriteHandle hintSheetSprite;   // 1024x128
            static bool triedLoad;

            static void init();  // lazy; safe to call every frame
            static void parchmentRect(doublePair center, float halfW, float halfH);
            // shared decision used by drawCard/drawSheet/cardHalfHeight: does
            // this content fall back to the flat parchment rect instead of
            // the notePaper sprite? True if the content's aspect ratio is
            // too far from the sprite's own 512x256 shape (mismatched
            // content would balloon far past what's needed, since the
            // sprite scales uniformly), or if the required zoom exceeds
            // absClamp. When false, outZoom is the zoom the sprite path
            // should draw at (floored at 0.15 so tiny content stays legible).
            static bool fallsBackToParchment(float contentW, float contentH, float absClamp, float &outZoom);

            public:
                static const float INK[3];
                static const float INK_FADED[3];
                static const float INK_RED[3];
                static const float INK_GREEN[3];
                static const float INK_BLUE[3];
                static const float INK_ORANGE[3];
                static const float INK_PURPLE[3];

                // paper card centred on pos, sized to hold contentW x contentH
                // world units of text; draw it BEFORE the text
                static void drawCard(doublePair center, float contentW, float contentH);
                // the rendered half-height of what drawCard(center, contentW,
                // contentH) would draw, so callers can keep other elements
                // (e.g. a name label) clear of the card's bottom edge
                static float cardHalfHeight(float contentW, float contentH);
                // large-panel variant (kin tree, chat log): bigger zoom clamp
                static void drawSheet(doublePair center, float contentW, float contentH);
                // hint-sheet strip sliding down from the top screen edge;
                // slide 0 = hidden above edge, 1 = fully slid in.
                // Returns the centre position to draw the strip's text at.
                static doublePair drawTopStrip(float slide, float contentW);
                static void cleanUp();
        };

        static void cleanUp();
        static void takingScreenshot();


        static void yumEaten(int objectID, int lifeID);
        static std::vector<int> getLastYums(int lifeID);
        static void clearLastYums();

    protected:
        static SoundSpriteHandle screenshotSound;

    private:

        static std::vector<int> lastYums;
        static int lastYumsLifeID;

        static void readLastYumsFile();
        static bool appendLastYumsFile(int itemID);
        static bool setupLastYumsFile(int lifeID);
        static bool deleteLastYumsFile();
};


// ---------------------------------------------------------------------------
// YummyLife decay timer system — stores per-world-tile ETA in world coords
// so timers survive rolling-buffer resets and chunk reloads.
// ---------------------------------------------------------------------------

// Returns true if this objectID should be tracked at all:
//   - has autoDecaySeconds > 0 and is not epoch-based
//
// Held objects used to be excluded here, because a player can carry one for
// most of its life and set it down looking brand new. That is now handled
// precisely instead: yumOnMapChange carries the ETA into the player's hand on
// pickup and back out on set-down, so a carried object keeps its real ETA and
// one we never saw picked up gets no timer at all.
bool yumIsDecayTrackable( int objectID );

// Returns true if the timer is reliable across chunk reloads:
//   - object cannot be held in hand / ridden, AND
//   - no interaction leaves the object as the same target ID
//     (all interactions either change it or leave it to decay naturally)
bool yumDecaySurvivesChunkReload( int objectID );

// Called from MAP_CHANGE handler.
// newID / oldID are what's at the cell now vs before the message.
// worldX / worldY are the full world-coordinate tile position.
//
// inResponsiblePlayerID is the MAP_CHANGE responsible-player field, with the
// server's sign convention (see LivingLifePage.cpp MX handling):
//    -1  no player — the object auto-decayed into place, ETA is fresh
//   < -1 player -inResponsiblePlayerID ran a transition here, ETA is fresh
//   > 0  that player SET AN OBJECT DOWN — the ETA came out of their hand
// inResponsibleHoldingID is that player's holdingID as of this message (0 if
// there is no responsible player or they are not currently tracked), which is
// what tells us a vanished object went into a hand rather than being consumed.
void yumOnMapChange( int worldX, int worldY, int newID, int oldID,
                     int inResponsiblePlayerID, int inResponsibleHoldingID );

// Called from PLAYER_UPDATE when a tracked player's held object changes.
// Objects like firebrands and hot metal in tongs are created by a transition
// while already in someone's hand and never touch the map, so their decay has
// to start here or they would only ever be set down with an unknown age.
// Ground pickups (inOldHeldID <= 0) are deliberately ignored — yumOnMapChange
// already moves the real ETA off the map for those, and starting a fresh one
// here would clobber it depending on message order.
void yumOnPlayerHoldingChange( int playerID, int inOldHeldID, int inNewHeldID );

// Called from MAP_CHUNK cell handler.
// newID / oldID are chart-based: newID is from the chunk, oldID was in mMap.
void yumOnMapChunkCell( int worldX, int worldY, int newID );

// Returns the decay ETA (absolute game_getCurrentTime() seconds) for a cell,
// or 0.0 if no timer is tracked.
double yumGetDecayETA( int worldX, int worldY );

// Explicitly clears any timer at this world position.
void yumClearDecayTimer( int worldX, int worldY );

// Clears all decay timers (called when the local map is reset).
void yumClearAllDecayTimers();


#endif