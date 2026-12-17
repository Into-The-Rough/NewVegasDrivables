"""Moving reassurance must acknowledge H and survive ordinary riding changes."""
from pathlib import Path
from tempfile import TemporaryDirectory
import subprocess

ROOT = Path(__file__).resolve().parents[1]
production = '\n'.join(
    line for line in (ROOT / 'drivables/HorseReactions.cpp').read_text().splitlines()
    if not line.startswith('#include')
)
fixture = r'''
#include <cassert>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstdarg>
#include <map>
#include <functional>
#include <string>
#include <vector>
#include "drivables/HorseReactions.h"
#include "drivables/HorseLife.h"
#include "drivables/HorseReactionPolicy.h"
#include "drivables/HorseExperiencePolicy.h"
#include "drivables/HorseAffinity.h"
#include "drivables/HorseReactionAnimation.h"
#include "drivables/HorseVoice.h"
#include "drivables/MountNoun.h"
#include "audio/ContextActionAudio.h"
using UInt32 = unsigned;
struct TESForm { unsigned refID = 1; bool IsActor() { return true; } };
struct Actor : TESForm {
    TESForm* baseForm = this;
    bool loaded = true, inWater = false, isSwimming = false;
    bool IsDeleted() { return false; }
    bool GetDisabled() { return false; }
    bool GetDead() { return false; }
    void* GetRefNiNode() { return loaded ? this : nullptr; }
} horse;
using Clip = Drivables::HorseReactionAnimation::Clip;
using Lane = Drivables::HorseReactionAnimation::Lane;
std::string lastFoley;
unsigned foleyOwner = 0;
unsigned cues = 0, foley = 0, rewards = 0, starts = 0, headAttempts = 0;
float lastHeadPhase = -1;
bool allowHead = true, allowGesture = true, freezeHead = false;
std::vector<std::string> messages;
std::vector<Clip> started;
std::function<void()> onVoice, onFoley, onReward, onStop, onCareCancel;
std::function<void(unsigned, Clip)> onStart;
std::function<void(const std::string&)> onMessage;
void Call(std::function<void()>& fn) { auto callback = fn; if (callback) callback(); }
namespace HorseMount {
    enum class CareBlock { None, Unsafe, Weapon, FirstPerson };
    struct ReactionRide {
        unsigned rider = 0, gait = 0;
        bool safe = true, still = true, calmSafe = true;
        CareBlock careBlock = CareBlock::None;
    } ride;
    ReactionRide ReactionState(unsigned) { return ride; }
}
namespace Drivables {
    namespace ContextActionAudio {const char* Path(Cue cue){assert(cue==Cue::Brush);return "brush.wav";}}
    TESForm* LookupForm(unsigned id) { return id == 1 ? &horse : nullptr; }
    void PlayerMessage(const char* message) {
        messages.emplace_back(message ? message : "");
        auto callback = onMessage;
        if (callback) callback(messages.back());
    }
    namespace HorseAppearance { bool IsBase(unsigned id) { return id == 1; } }
    const char* MountNounOf(const void*) { return "horse"; }
    namespace HorseOwnership {
        HorseExperiencePolicy::State Experience(unsigned) { return HorseExperiencePolicy::Generate(1); }
    }
    namespace HorseAffinity {
        View view;
        View Get(unsigned) { return view; }
        Token BeginCare(unsigned id, Care) { assert(id == 1); return 1; }
        bool CompleteCare(unsigned id, Token, bool complete, bool) {
            assert(id == 1);
            if (!complete) return false;
            ++rewards; Call(onReward); return true;
        }
    }
    namespace HorseVoice {
        bool Play(unsigned, const char*, float, Priority, float) { ++cues; Call(onVoice); return true; }
        void Foley(unsigned id, const char* path, float) { foleyOwner=id; lastFoley=path; ++foley; Call(onFoley); }
        void Update(float) {}
        void Reset() {}
    }
    namespace HorseMovingCare {
        enum class Result { None, Completed, Cancelled, Unavailable };
        bool enabled = false, owns = false, contact = false, accepts = true;
        unsigned requests = 0, cancels = 0;
        Result outcome = Result::None;
        bool Supported(unsigned gait) { return enabled && (gait == 5 || gait == 14); }
        bool Request(unsigned, unsigned) { ++requests; return owns = accepts; }
        bool OwnsPose(unsigned, unsigned) { return owns; }
        bool ContactReached(unsigned, unsigned) { return contact; }
        Result TakeResult(unsigned, unsigned) { auto result = outcome; outcome = Result::None; return result; }
        void Cancel(unsigned, bool) { ++cancels; owns = contact = false; Call(onCareCancel); }
        void Reset() { owns = contact = false; outcome = Result::None; }
        void End(Result result) { outcome = result; owns = contact = false; }
    }
    namespace HorseReactionAnimation {
        struct Track { float phase = 0; Clip clip = Count; };
        std::map<std::pair<unsigned, unsigned>, Track> tracks;
        Lane Channel(Clip clip) { return (clip >= CalmRider && clip < AttendLeft) ? Gesture : clip == Tail ? Dropping : Head; }
        bool Start(unsigned id, Clip clip) {
            Lane lane = Channel(clip);
            if (lane == Head) ++headAttempts;
            auto key = std::make_pair(id, unsigned(lane));
            if (tracks.count(key) || (lane == Head && !allowHead) || (lane == Gesture && !allowGesture)) return false;
            tracks[key] = {0, clip}; ++starts; started.push_back(clip);
            auto callback = onStart;
            if (callback) callback(id, clip);
            return true;
        }
        float Progress(unsigned id, Lane lane) {
            auto i = tracks.find({id, unsigned(lane)});
            return i == tracks.end() ? -1 : i->second.phase;
        }
        void Stop(unsigned id, Lane lane, float) { tracks.erase({id, unsigned(lane)}); Call(onStop); }
        void Update() {
            for (auto i = tracks.begin(); i != tracks.end();) {
                if (!(i->first.second == Head && freezeHead)) i->second.phase += .1f;
                if (i->first.second == Head) lastHeadPhase = i->second.phase;
                if (i->second.phase > 3.01f) i = tracks.erase(i); else ++i;
            }
        }
        void Reset() { tracks.clear(); }
    }
}
void Log(const char*, ...) {}
'''
tests = r'''
using namespace Drivables;
using namespace Drivables::HorseReactionAnimation;
const char* scenario = "";
unsigned checks = 0;
void Check(bool value, const char* reason) {
    ++checks;
    if (!value) { std::fprintf(stderr, "FAIL: %s: %s\n", scenario, reason); std::abort(); }
}
void Fresh(const char* name, bool mounted = true) {
    scenario = name;
    onVoice = onFoley = onReward = onStop = onCareCancel = {};
    onStart = {}; onMessage = {};
    HorseReactions::Reset();
    HorseAffinity::view = {};
    horse.loaded = true; horse.inWater = horse.isSwimming = false;
    HorseMount::ride = {};
    if (mounted) { HorseMount::ride.rider = 2; HorseMount::ride.gait = 5; HorseMount::ride.still = false; }
    cues = foley = rewards = starts = headAttempts = 0;
    lastHeadPhase = -1; allowHead = allowGesture = true; freezeHead = false;
    messages.clear(); started.clear();
    HorseMovingCare::enabled = false; HorseMovingCare::accepts = true; HorseMovingCare::requests = HorseMovingCare::cancels = 0;
}
void Tick(unsigned count = 1) { for (unsigned i = 0; i < count; ++i) HorseReactions::Update(.1f, true); }
void Accepted() {
    Check(HorseReactions::MovingPat(1, 2), "eligible H must be accepted");
    Check(HorseReactions::Reassuring(1), "accepted request must be observable as in progress");
    Check(!messages.empty() && !messages.back().empty(), "accepted H needs immediate readable feedback");
}
void FeedbackAfter(std::size_t before, const char* reason) {
    Check(messages.size() > before && !messages.back().empty(), reason);
}
Clip FirstHead() {
    for (Clip clip : started) if ((clip < CalmRider || clip >= AttendLeft) && clip != Tail) return clip;
    return Count;
}
void NoRequest() {
    Check(!HorseReactions::Reassuring(1), "request must be finished or cancelled");
    Check(rewards == 0, "unsuccessful reassurance must not reward care");
}
void BasicResponse() {
    Fresh("existing touch", false);
    HorseReactions::Touch(1); HorseReactions::Update(.1f, false);
    Check(starts == 0, "menus must pause pending touch");
    Tick(); Check(starts == 1 && cues == 0, "touch sound must wait for observed phase");
    Tick(2); Check(cues == 1 && foley == 1, "touch plays one contact response");
    Tick(20); Check(cues == 1, "touch response must not repeat");
    Fresh("existing greeting", false); HorseReactions::Greet(1); Tick(25);
    Check(cues == 1 && rewards == 0, "greeting must remain a single sound without care reward");
    Fresh("existing alarm", false);
    for (unsigned i = 0; i < 40; ++i) { HorseReactions::Frighten(1, .1f); Tick(); }
    Check(starts == 1 && cues == 1, "mild repeated startles remain coalesced");
}
void OrdinaryRiding() {
    Fresh("ordinary gait changes with unavailable wrist"); allowGesture = false;
    HorseMount::ride.calmSafe = false;
    Accepted(); auto accepted = messages.back();
    Tick();
    Check(FirstHead() == MountedAttend, "horse response must start without a wrist animation");
    Check(rewards == 0 && cues == 0, "request acceptance alone must not reward or sound");
    for (unsigned i = 0; i < 20; ++i) { HorseMount::ride.gait = 1 + (i % 16); Tick(); }
    Check(rewards == 0, "horse response below 2.2 seconds must not reward");
    Check(cues == 1, "horse response must be audible despite wrist unavailability");
    Tick(10);
    Check(rewards == 1 && !HorseReactions::Reassuring(1), "observed horse response must complete despite changing gait/turning");
    Check(messages.size() >= 2 && messages.back() != accepted, "completion needs distinct feedback");
    Tick(20); Check(rewards == 1 && cues == 1, "completed care must not repeat");
    Fresh("optional wrist lost"); Accepted(); Tick(5);
    tracks.erase({2, unsigned(Gesture)}); allowGesture = false; HorseMount::ride.calmSafe = false;
    Tick(30); Check(rewards == 1, "wrist loss must not cancel an audible horse response");
}
void Pending() {
    Fresh("native horse startup waits"); allowHead = false; Accepted(); Tick(7);
    Check(HorseReactions::Reassuring(1) && rewards == 0 && cues == 0, "ordinary startup delay remains pending");
    HorseMount::ride.gait = 14; HorseMount::ride.calmSafe = false; allowHead = true;
    Tick(30); Check(rewards == 1 && cues == 1, "horse response admitted after 0.7s must complete");
    Fresh("bounded pending request and duplicate H"); allowHead = false; Accepted(); Tick(8);
    std::size_t before = messages.size(); HorseReactions::MovingPat(1, 2);
    FeedbackAfter(before, "duplicate H needs feedback"); Tick(8);
    NoRequest(); Check(headAttempts > 1, "pending native startup must retry beyond one frame");
    before = messages.size(); allowHead = true; Tick(30);
    Check(rewards == 0 && cues == 0 && messages.size() == before, "expired H must never trigger later");
    Fresh("pending startup timeout feedback"); allowHead = false; Accepted(); before = messages.size(); Tick(16);
    NoRequest(); FeedbackAfter(before, "pending timeout must not be silent");
}
void Cooldown() {
    Fresh("success cooldown"); Accepted(); Tick(25);
    Check(rewards == 1, "initial response completes");
    std::size_t before = messages.size();
    Check(!HorseReactions::MovingPat(1, 2), "completed response applies cooldown");
    FeedbackAfter(before, "cooldown must explain rejected H");
    Tick(79); Check(HorseReactions::MovingPat(1, 2), "eight-second cooldown eventually admits another H");
}
void VoiceAndSpook() {
    for(int side : {-1, 0, 1}) {
        Fresh("gunshot spook maintains its source through calm");
        HorseReactions::Frighten(1, 1, side);
        HorseReactions::Frighten(1, 1, -side);
        Check(HorseReactions::VoicePreferred(1, HorseMount::ride, false), "pending alarm offers verbal calm");
        Check(HorseReactions::VoiceCalm(1,2), "panic accepts calming before its clip starts");
        Check(foleyOwner==2 && foley==1 && lastFoley.find("soothe.wav") != std::string::npos, "rider gives vocal cue immediately");
        Check(!HorseReactions::VoiceCalm(1,2), "one press applies one dose");
        Tick(3);
        Check(FirstHead() == (side<0?SpookLeft:side>0?SpookRight:SpookFront), "source direction survives burst");
        Check(cues==1 && rewards==0 && !HorseMovingCare::requests, "original alarm sounds without awarding a pat");
    }
    Fresh("alarm while already playing"); HorseReactions::Frighten(1, 1); Tick(4);
    Check(HorseReactions::VoicePreferred(1,HorseMount::ride,false) && HorseReactions::VoiceCalm(1,2), "active alarm accepts voice");
    Check(HorseReactionAnimation::Progress(1, Head)>=0, "calming preserves active flinch ownership");
    for(unsigned gait=0; gait<HorseLife::GaitCount; ++gait) {
        Fresh("fast gait voice"); HorseMount::ride.gait=gait;
        Check(HorseReactions::VoicePreferred(1,HorseMount::ride,false)==(gait>=HorseLife::Gallop && gait<=HorseLife::SprintRight), "visible pat remains available during canter/trot");
    }
    for(auto block : {HorseMount::CareBlock::Weapon, HorseMount::CareBlock::FirstPerson}) {
        Fresh("occupied hands or first-person voice"); HorseMount::ride.careBlock=block; HorseMount::ride.still=true;
        Check(HorseReactions::VoicePreferred(1,HorseMount::ride,false) && HorseReactions::VoiceCalm(1,2), "voice works standing with weapon or in first person");
        Check(starts==0 && foley==1 && !HorseMovingCare::requests, "no pose or perspective request");
    }
    Fresh("shortening a bolting rear"); HorseMount::ride.safe=false;
    Check(!HorseReactions::VoiceCalm(1,2) && !HorseReactions::VoiceCalm(1,3,true) && HorseReactions::VoiceCalm(1,2,true), "only the confirmed bolting rider may speak through a rear");
    Fresh("startle preempts a soft horse gesture"); HorseReactions::Touch(1); Tick(2);
    HorseReactions::Frighten(1,1,1); Tick(2);
    Check(started.back()==SpookRight, "startle can ease out a long friendly cue before the response deadline");
    Fresh("bolt reentrancy"); onFoley=[] { HorseReactions::Reset(); };
    Check(!HorseReactions::VoiceCalm(1,2), "reset during sound invalidates bolt adjustment");
    Fresh("rider changed during voice"); onFoley=[] { HorseMount::ride.rider=3; };
    Check(!HorseReactions::VoiceCalm(1,2), "replacement rider cannot receive the previous bolt adjustment");
}
void HardBlocks() {
    for (auto block : {HorseMount::CareBlock::Unsafe, HorseMount::CareBlock::Weapon, HorseMount::CareBlock::FirstPerson}) {
        Fresh("hard admission block"); HorseMount::ride.careBlock = block;
        Check(!HorseReactions::MovingPat(1, 2), "unsafe/view/weapon requests must be rejected");
        NoRequest(); Check(!messages.empty(), "hard refusal needs feedback"); Tick(30);
        Check(starts == 0 && rewards == 0, "rejected request cannot start later");
        Fresh("hard interruption before sound"); Accepted(); Tick(); auto before = messages.size();
        HorseMount::ride.careBlock = block; Tick(30); NoRequest();
        Check(cues == 0, "hard interruption before presentation must not sound");
        FeedbackAfter(before, "hard interruption needs feedback");
        Fresh("hard interruption after sound"); Accepted(); Tick(8); Check(cues == 1, "sound precedes late interruption");
        HorseMount::ride.careBlock = block; Tick(30); NoRequest();
    }
    Fresh("rider identity replaced"); Accepted(); Tick(8); HorseMount::ride.rider = 3; Tick(30); NoRequest();
    Fresh("mount became unsafe"); Accepted(); Tick(8); HorseMount::ride.safe = false; Tick(30); NoRequest();
    Fresh("horse unloaded"); Accepted(); Tick(8); horse.loaded = false; Tick(30); NoRequest();
}
void ObservedPlayback() {
    Fresh("frozen native horse clock"); freezeHead = true; Accepted(); Tick(45); NoRequest();
    Check(cues == 0, "wall time cannot create an unobserved cue");
    Fresh("lost horse response"); Accepted(); Tick(8); auto before = messages.size();
    tracks.erase({1, unsigned(Head)}); Tick(30); NoRequest();
    FeedbackAfter(before, "lost horse response needs feedback");
    Fresh("paused pending request"); allowHead = false; Accepted();
    for (unsigned i = 0; i < 100; ++i) HorseReactions::Update(.1f, false);
    Check(HorseReactions::Reassuring(1) && headAttempts == 0, "pause must freeze pending deadline");
    allowHead = true; Tick(5); float phase = Progress(1, Head); before = messages.size();
    for (unsigned i = 0; i < 100; ++i) HorseReactions::Update(.1f, false);
    Check(Progress(1, Head) == phase && rewards == 0 && messages.size() == before, "pause must freeze active playback coordination");
    Tick(25); Check(rewards == 1, "response resumes after gameplay pause");
}
void AlarmPriority() {
    Fresh("alarm displaces pending reassurance"); allowHead = false; Accepted(); Tick(3);
    auto before = messages.size(); HorseReactions::Frighten(1, 1); allowHead = true; Tick(40); NoRequest();
    FeedbackAfter(before, "alarm displacement must explain interrupted reassurance");
    Check(FirstHead() == SpookFront, "alarm must retain pending priority");
    Fresh("alarm displaces active reassurance"); Accepted(); Tick(8); HorseReactions::Frighten(1, 1); Tick(40); NoRequest();
    Fresh("existing pending alarm rejects care"); HorseReactions::Frighten(1, 1);
    Check(!HorseReactions::MovingPat(1, 2), "care must not replace an existing alarm");
    Tick(40); Check(rewards == 0 && FirstHead() == SpookFront, "existing alarm remains intact");
}
void CallbackResets() {
    Fresh("reset during accepted feedback"); onMessage = [](const std::string&) { HorseReactions::Reset(); };
    HorseReactions::MovingPat(1, 2); onMessage = {}; Tick(35); NoRequest();
    Check(starts == 0, "reset accepted request cannot start later");
    for (bool gesture : {false, true}) {
        Fresh(gesture ? "reset during wrist start" : "reset during horse start");
        bool reset = false;
        onStart = [&](unsigned, Clip clip) { if ((clip >= CalmRider && clip < AttendLeft) == gesture) { reset = true; HorseReactions::Reset(); } };
        Accepted(); Tick(35); NoRequest();
        Check(reset, "start reset callback must actually be exercised");
        Check(tracks.empty() && cues == 0, "start reset must not retain tracks or emit cues");
    }
    Fresh("reset during care foley"); Accepted(); onFoley = [] { HorseReactions::Reset(); }; Tick(35); NoRequest();
    Check(foley == 1 && cues == 0, "foley reset must not continue to voice playback");
    Fresh("reset during care voice"); Accepted(); onVoice = [] { HorseReactions::Reset(); }; Tick(35); NoRequest();
    Check(cues == 1 && tracks.empty(), "voice reset must clear native coordination");
    Fresh("reset during stop"); Accepted(); Tick(5); bool stopped = false;
    onStop = [&] { stopped = true; HorseReactions::Reset(); };
    HorseMount::ride.careBlock = HorseMount::CareBlock::Weapon; Tick(35); NoRequest();
    Check(stopped && tracks.empty(), "stop reset must complete without stale work");
    Fresh("reset during completion feedback"); Accepted(); bool completed = false; unsigned atReset = 0;
    onMessage = [&](const std::string&) { if (lastHeadPhase >= 2.2f) { completed = true; atReset = rewards; HorseReactions::Reset(); } };
    Tick(35); Check(completed, "completion feedback callback must run");
    Check(!HorseReactions::Reassuring(1) && rewards == atReset, "completion feedback reset forbids later rewards");
    Fresh("reset during reward"); Accepted(); onReward = [] { HorseReactions::Reset(); }; Tick(35);
    Check(rewards == 1 && !HorseReactions::Reassuring(1) && tracks.empty(), "reward reset cannot resurrect request");
    Fresh("reentrant update from voice"); Accepted(); onVoice = [] { HorseReactions::Update(.1f, true); }; Tick(35);
    Check(cues == 1 && rewards == 1, "nested update cannot duplicate voice or reward");
}
void VisiblePat() {
    using Result = HorseMovingCare::Result;
    Fresh("visible pat waits for observed contact and return"); HorseMovingCare::enabled = true;
    Accepted(); Tick(8);
    Check(HorseMovingCare::requests == 1 && cues == 1 && foley == 0, "nose response may precede contact but stroke must wait");
    Check(Progress(2, Gesture) < 0, "visible pair must suppress legacy wrist track");
    HorseMovingCare::contact = true; Tick(30);
    Check(foley == 1 && rewards == 0 && HorseReactions::Reassuring(1), "contact sounds once and expired head response stays latched while hand returns");
    Tick(30); HorseMovingCare::End(Result::Completed); Tick();
    Check(rewards == 1 && !HorseReactions::Reassuring(1), "slow visible return beyond five seconds completes once");
    Tick(25); Check(foley == 1 && rewards == 1, "finished pair cannot repeat foley or reward");
    for (auto result : {Result::Cancelled, Result::Unavailable}) {
        Fresh("safe fallback preserves observed horse reassurance"); HorseMovingCare::enabled = true;
        Accepted(); Tick(8); HorseMovingCare::End(result); Tick(30);
        Check(rewards == 0 && foley == 0, "unplayed pat can reassure but cannot earn completed-contact affinity");
        Check(messages.back().find(result == Result::Cancelled ? "interrupted" : "couldn't pat") != std::string::npos,
            "fallback must explain visible pat outcome");
    }
    Fresh("visible request refused before activation"); HorseMovingCare::enabled = true; HorseMovingCare::accepts = false;
    Accepted(); Tick(40);
    Check(rewards == 0 && !HorseReactions::Reassuring(1), "refused visible request cannot turn into a completed-pat award");
    Fresh("visible pending pause"); HorseMovingCare::enabled = true; Accepted();
    for (unsigned i = 0; i < 200; ++i) HorseReactions::Update(.1f, false);
    Check(HorseReactions::Reassuring(1) && starts == 0, "pause cannot expire visible request");
    Tick(40); auto before = messages.size(); HorseReactions::MovingPat(1, 2);
    Check(HorseMovingCare::requests == 1, "duplicate H cannot restart pair");
    FeedbackAfter(before, "duplicate visible request explains busy state");
    Tick(90); NoRequest(); Check(HorseMovingCare::cancels > 0, "unresponsive pair is cancelled by bounded watchdog");
    Fresh("unsafe return cannot reward"); HorseMovingCare::enabled = true; Accepted(); Tick(30);
    HorseMovingCare::End(Result::Completed); HorseMount::ride.careBlock = HorseMount::CareBlock::Weapon;
    Tick(); NoRequest(); Check(foley == 0, "unsafe completed result cannot emit late contact cue");
    Fresh("reset during visible cancellation"); HorseMovingCare::enabled = true; Accepted(); Tick(8);
    bool cancelled = false; onCareCancel = [&] { cancelled = true; HorseReactions::Reset(); };
    HorseMount::ride.careBlock = HorseMount::CareBlock::Unsafe; Tick(30); NoRequest();
    Check(cancelled && tracks.empty(), "private pair cancellation callback may reset parent without stale work");
    Fresh("reset during visible contact sound"); HorseMovingCare::enabled = true; Accepted(); Tick(8);
    onFoley = [] { HorseReactions::Reset(); }; HorseMovingCare::contact = true; Tick(35); NoRequest();
    Check(foley == 1 && tracks.empty(), "observed contact callback reset clears pending return and response");
    Fresh("alarm cancels visible contact"); HorseMovingCare::enabled = true; Accepted(); Tick(8);
    HorseMovingCare::contact = true; HorseReactions::Frighten(1, 1); Tick(40); NoRequest();
    Check(foley == 0 && HorseMovingCare::cancels > 0, "alarm wins before same-frame contact cue");
    Fresh("late cancelled result drained"); HorseMovingCare::enabled = true; Accepted(); Tick(8);
    HorseMount::ride.careBlock = HorseMount::CareBlock::Weapon; Tick();
    HorseMovingCare::End(Result::Cancelled); Tick();
    Check(HorseMovingCare::outcome == Result::None, "late private fade result cannot leak into a future request");
}
void SocialQuiet() {
    Fresh("social quiet window", false);
    Check(HorseReactions::SocialReady(1), "a horse without a recorded fright can attend");
    HorseReactions::Frighten(1, .001f);
    Check(!HorseReactions::SocialReady(1), "even a fright too weak to sound defers attention");
    for (unsigned i = 0; i < 100; ++i) HorseReactions::Update(.1f, false);
    Check(!HorseReactions::SocialReady(1), "paused time cannot clear the quiet window");
    Tick(79);
    Check(!HorseReactions::SocialReady(1), "attention waits for all eight quiet seconds");
    Tick(2);
    Check(HorseReactions::SocialReady(1), "a calm horse becomes eligible after the quiet window");
    HorseReactions::Frighten(1, 1);
    Tick(81);
    Check(!HorseReactions::SocialReady(1), "eight seconds alone cannot override remaining arousal");
    Tick(400);
    Check(HorseReactions::SocialReady(1), "attention resumes once both arousal and quiet time allow it");
}
void ReciprocalCare() {
    Fresh("standing paired contact", false);
    HorseReactions::StandingContact(1, true);
    assert(lastFoley=="brush.wav");
    Check(cues == 1 && foley == 1 && starts == 0 && rewards == 0, "paired contact must only use the shared sound and calm lanes");
    Fresh("standing contact reset", false);
    onFoley = []{HorseReactions::Reset();};
    HorseReactions::StandingContact(1);
    Check(foley == 1 && cues == 0 && starts == 0, "reset during stroke foley must prevent the stale vocal");
    Fresh("trusted mounted ears");
    HorseAffinity::view.stage = HorseAffinityPolicy::Trusted;
    Accepted();Tick();
    Check(FirstHead() == MountedRelax, "trusted mounted care selects the accepted relaxed ear response");
    HorseAffinity::view.stage = HorseAffinityPolicy::Unfamiliar;Tick();
    Check(FirstHead() == MountedRelax && headAttempts == 1, "stage changes must not restart the response mid-cue");
}
int main() {
    TESForm creature;
    horse.baseForm = &creature;
    for (unsigned id : {1u, 2u, 3u, 4u}) {
        creature.refID = id;
        Fresh("horse-only spook");
        assert(HorseReactions::Resolve(1) == (id == 1 ? &horse : nullptr));
        HorseReactions::Frighten(1, 1, -1);
        Tick(10);
        if (id == 1) Check(starts && cues, "a horse still reacts");
        else Check(!starts && !cues, "other creatures must not play horse clips or calls");
    }
    horse.baseForm = &horse;
    BasicResponse(); VoiceAndSpook(); OrdinaryRiding(); Pending(); Cooldown(); HardBlocks();
    ObservedPlayback(); AlarmPriority(); CallbackResets(); VisiblePat(); SocialQuiet(); ReciprocalCare();
    std::printf("PASS: %u checks for observable reassurance, bounded admission, horse-clock completion, safety, pause and callback resets\n", checks);
}
'''
with TemporaryDirectory() as tmp:
    src = Path(tmp) / 'test.cpp'
    exe = Path(tmp) / 'test'
    src.write_text(fixture + production + tests)
    subprocess.run([
        'g++', '-std=c++17', '-fsanitize=address,undefined', '-g',
        '-I', str(ROOT), str(src), '-o', str(exe),
    ], check=True)
    subprocess.run([str(exe)], check=True)
