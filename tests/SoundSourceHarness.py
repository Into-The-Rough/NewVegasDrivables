"""A profile sample with an ogg twin on disk is asked of the game with its ogg flag: the twin's name as the game derives
it, the flag only when the twin is there, the backend's acquire going through both, and the encoder keeping a loop's
sample count, and the repo shipping each sample the audio ini names exactly once."""
import math
import re
import struct
import subprocess
import sys
import tempfile
import wave
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'tools'))
import encode_ogg_sounds as tool  # noqa: E402

PROGRAM = r'''
#include "audio/SoundSourcePolicy.h"
#include <cassert>
#include <cstdio>
using namespace VehicleAudio::SoundSourcePolicy;
int main()
{
	char twin[64];
	assert(OggTwin("Data\\Sound\\fx\\a.loop.wav", twin, sizeof(twin)) && !strcmp(twin, "Data\\Sound\\fx\\a.loop.ogg"));
	assert(OggTwin("Data\\Sound\\fx\\A.LOOP.WAV", twin, sizeof(twin)) && !strcmp(twin, "Data\\Sound\\fx\\A.LOOP.ogg"));
	assert(!OggTwin("Data\\Sound\\fx\\a.ogg", twin, sizeof(twin)));
	assert(!OggTwin("Data\\Sound\\fx\\a.wav.b.wav", twin, sizeof(twin)));
	assert(!OggTwin("Data\\Sound\\fx\\a.ogg.b.wav", twin, sizeof(twin)));
	assert(!OggTwin("Data\\Sound\\fx\\a.mp3.b.wav", twin, sizeof(twin)));
	assert(!OggTwin(".wav", twin, sizeof(twin)));
	assert(!OggTwin(nullptr, twin, sizeof(twin)));
	char tight[10];
	assert(!OggTwin("Data\\a.wav", tight, sizeof(tight)));
	assert(OggTwin("Dat\\a.wav", tight, sizeof(tight)));
	assert(Flags(0x111, false) == 0x111 && Flags(0x111, true) == 0x2111 && Flags(0x101, true) == 0x2101);
	puts("ok");
}
'''


def squash(text):
	return re.sub(r'\s+', '', text)


def main():
	with tempfile.TemporaryDirectory() as scratch:
		source, binary = Path(scratch) / 'policy.cpp', Path(scratch) / 'policy'
		source.write_text(PROGRAM)
		subprocess.run(['g++', '-std=c++17', '-I', str(ROOT), str(source), '-o', str(binary)], check=True)
		subprocess.run([str(binary)], check=True, stdout=subprocess.DEVNULL)
		wav, twin = Path(scratch) / 'loop.wav', Path(scratch) / 'loop.ogg'
		with wave.open(str(wav), 'wb') as stream:
			stream.setnchannels(1)
			stream.setsampwidth(2)
			stream.setframerate(44100)
			stream.writeframes(b''.join(struct.pack('<h', int(12000 * math.sin(i * .05))) for i in range(30870)))
		tool.encode(wav, twin)
		assert tool.ogg_frames(twin) == tool.wav_frames(wav) == 30870, 'a twin keeps its loop length'
		assert twin.stat().st_size < wav.stat().st_size / 2, 'a twin is well under its wav'
	named = [path for samples in tool.profiles().values() for path in samples]
	assert len(named) > 500, 'the audio ini names its samples'
	shared = set(named) - set(tool.only_profile(named))
	for relative in named:
		wav, twin = tool.on_disk(tool.SOURCE, relative), tool.on_disk(tool.SOURCE, tool.twin_of(relative))
		assert bool(wav) != bool(twin), f'{relative} ships once, as a wav or as its twin'
		assert not twin or relative not in shared, f'{relative} is asked for by name elsewhere and keeps its wav'
		assert not twin or tool.ogg_frames(twin) == tool.wav_frames(tool.master(relative)), f'{relative} keeps its length'
	backend = squash((ROOT / 'audio/FnvAudioBackend.cpp').read_text())
	assert 'SampleFlags(path,loop?kLoopFlags:kOneShotFlags)' in backend, 'the player voice asks by the twin'
	assert 'returnSoundSourcePolicy::Flags(flags,path&&OggOnDisk(path));' in backend, 'the flags follow the disk'
	npc = squash((ROOT / 'src/NpcEngineAudio.cpp').read_text())
	assert 'InitSoundPath(handle,path,VehicleAudio::SampleFlags(path,flags))' in npc, 'an npc voice asks by the twin'
	assert 'SoundSourcePolicy::OggTwin(path,twin,sizeof(twin))' in backend, 'the twin name comes from the policy'
	assert 's_oggTwins.clear();' in backend, 'a reloaded registry asks the disk again'
	print('SoundSourceHarness passed')


if __name__ == '__main__':
	main()
