#!/usr/bin/env python3
"""Compile the production flight policy and launch publication queue without the game."""
import os
from pathlib import Path
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1]


def presence_fixture():
    source = (root / "drivables/HorseImpactAudio.cpp").read_text()
    start = source.index("\tJumpSound ConfiguredJumpSound(")
    end = source.index("{", start) + 1
    depth = 1
    while depth:
        depth += (source[end] == "{") - (source[end] == "}")
        end += 1
    function = source[start:end]
    return r'''
#include "drivables/HorseImpactPolicy.h"
#include <cassert>
#include <cstdio>
using namespace Drivables::HorseImpactAudio;
enum {kFormType_TESCreature=1, kFormType_TESSound=2};
struct TESForm {unsigned typeID=0;};
struct TESSound:TESForm {TESSound(){typeID=kFormType_TESSound;}};
struct TESActorBaseData {enum {kFlags_UseTemplate=0x100}; unsigned flags=0;};
struct TESCreature:TESForm {
    TESActorBaseData baseData;
    TESCreature* audioTemplate=nullptr;
    TESCreature(){typeID=kFormType_TESCreature;}
};
struct Actor {TESForm* baseForm=nullptr;};
struct JumpSoundEntry {TESSound* sound; uint8_t chance; uint8_t pad[3]{};};
template<class T> struct tList {struct Node {T* data;Node* next;};};
using Node=tList<JumpSoundEntry>::Node;
struct Audio {Node* head=nullptr;};
constexpr uint32_t kCreatureJumpSound=20;
template<class T> T ThisCall(uint32_t address,void* data,uint32_t slot) {
    assert(address==0x5F0AC0 && slot==20);
    return static_cast<Audio*>(data)->head;
}
FUNCTION
int main() {
    assert(ConfiguredJumpSound(nullptr)==JumpSound::Unknown);
    Actor actor;
    assert(ConfiguredJumpSound(&actor)==JumpSound::Unknown);
    TESCreature creature;
    actor.baseForm=&creature;
    assert(ConfiguredJumpSound(&actor)==JumpSound::Absent);
    Audio audio;
    creature.baseData.flags=0x100;
    creature.audioTemplate=reinterpret_cast<TESCreature*>(&audio);
    assert(ConfiguredJumpSound(&actor)==JumpSound::Absent);
    TESSound sound;
    JumpSoundEntry entry{&sound,50};
    Node node{&entry,nullptr};
    audio.head=&node;
    assert(ConfiguredJumpSound(&actor)==JumpSound::Present);
    entry.chance=0;
    assert(ConfiguredJumpSound(&actor)==JumpSound::Absent);
    entry.chance=50;
    sound.typeID=999;
    assert(ConfiguredJumpSound(&actor)==JumpSound::Unknown);
    sound.typeID=kFormType_TESSound;
    Node empty{nullptr,nullptr};
    audio.head=&empty;
    assert(ConfiguredJumpSound(&actor)==JumpSound::Absent);
    empty.next=&node;
    assert(ConfiguredJumpSound(&actor)==JumpSound::Unknown);
    audio.head=&node;
    node.next=&node;
    entry.chance=0;
    assert(ConfiguredJumpSound(&actor)==JumpSound::Unknown);
    node.next=nullptr;
    entry.chance=50;
    TESCreature inherited;
    inherited.audioTemplate=&creature;
    actor.baseForm=&inherited;
    assert(ConfiguredJumpSound(&actor)==JumpSound::Present);
    inherited.audioTemplate=&inherited;
    assert(ConfiguredJumpSound(&actor)==JumpSound::Unknown);
    TESCreature deep[9];
    for (unsigned i=0;i<8;++i)deep[i].audioTemplate=&deep[i+1];
    actor.baseForm=deep;
    assert(ConfiguredJumpSound(&actor)==JumpSound::Unknown);
    std::puts("HorseImpactAudio: production native sound presence branch/list contracts passed");
}
'''.replace("FUNCTION", function)


with tempfile.TemporaryDirectory(prefix="horse-impact-") as directory:
    executable = Path(directory) / "horse-impact"
    subprocess.run([
        os.environ.get("CXX", "g++"), "-std=c++17", "-O2", "-pthread",
        "-Wall", "-Wextra", "-Werror", "-I", str(root),
        str(root / "tests/HorseImpactAudioHarness.cpp"), "-o", str(executable),
    ], check=True)
    subprocess.run([str(executable)], check=True)
    fixture = Path(directory) / "presence.cpp"
    fixture.write_text(presence_fixture())
    presence = Path(directory) / "presence"
    subprocess.run([
        os.environ.get("CXX", "g++"), "-std=c++17", "-O2",
        "-Wall", "-Wextra", "-Werror", "-I", str(root),
        str(fixture), "-o", str(presence),
    ], check=True)
    subprocess.run([str(presence)], check=True)
