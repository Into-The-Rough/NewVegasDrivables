"""The pad chord that opens the settings menu: the policy's pairs, the menu row's labels, the ini's list and the wiring agree."""
import re
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]


def squash(text):
	return re.sub(r'\s+', '', text)


def main():
	policy = (ROOT / 'drivables/RideControlsPolicy.h').read_text(encoding='utf-8')
	table = re.search(r'constexpr MenuChord kMenuChords\[\] = \{(.*?)\};', policy, re.S).group(1)
	chords = re.findall(r'\{\s*(kPad\w+),\s*(kPad\w+),\s*"([^"]+)"\s*\}', table)
	names = [name for _, _, name in chords]
	assert len(chords) == 6 and names[0] == 'L3 + R3' and names[-1] == 'Off', names
	assert chords[0][:2] == ('kPadL3', 'kPadR3') and chords[-1][:2] == ('kPadNone', 'kPadNone')
	#triggers and stick leans are not buttons a chord can hold
	for first, second, name in chords[:-1]:
		assert first != second and not {first, second} & {'kPadLT', 'kPadRT', 'kPadNone'} and 'LS' not in first + second, name

	menu = (ROOT / 'drivables/ConfigMenu.cpp').read_text(encoding='utf-8')
	labels = re.findall(r'"([^"]+)"', re.search(r'kMenuChordChoices\[\] = \{([^}]*)\}', menu).group(1))
	assert [label.lower() for label in labels] == [name.lower() for name in names], (labels, names)
	row = re.search(r'UIntSetting\(\{\s*"Native settings menu, controller".*?\)', menu, re.S).group(0)
	assert re.search(r',\s*0,\s*%d,\s*0\s*\}' % (len(names) - 1), row), 'the row ranges over every choice'
	assert squash(row).endswith('kGlobalChoice,&Config::padConfigMenu,"Keys","iPadConfigMenu",kMenuChordChoices,%d)' % len(names)), row[-120:]
	assert 'Click both sticks' not in menu, 'no text names a chord the player may have changed'

	ini = (ROOT / 'config/NewVegasDrivables.ini').read_text(encoding='utf-8')
	listed = re.search(r';the pad buttons that open it: (.*)\n', ini).group(1)
	assert listed == ', '.join(f'{i} {name if name != "Off" else "off"}' for i, name in enumerate(names)), listed
	assert '\niPadConfigMenu=0\n' in ini

	controls = squash((ROOT / 'drivables/RideControls.cpp').read_text(encoding='utf-8'))
	assert controls.count('constuint16_tchord=MenuChordMask(s_cfgGlobal.padConfigMenu);') == 2, 'riding and on foot read the same choice'
	assert 'boolboth=chord&&(s_now.pad.buttons&chord)==chord;' in controls, 'no chord, no menu'
	assert 'if(PadMask(code)&chord){s_padLatched[i]=true;' in controls, 'the chord\'s own ride actions latch off'
	assert 's_chordSwallow=chord;' in controls and 'kSticks' not in controls
	hints = squash((ROOT / 'drivables/Hints.cpp').read_text(encoding='utf-8'))
	assert 'unsignedchord=RideControls::MenuChord();if(pad&&RideControls::MenuChordMask(chord))strcpy_s(out,RideControls::MenuChordFor(chord).name);' in hints
	assert 'unsignedMenuChord(){returns_cfgGlobal.padConfigMenu;}' in controls
	keys = squash((ROOT / 'drivables/ConfigKeys.cpp').read_text(encoding='utf-8'))
	assert 'if(!ParseConfigUInt(val,10,value)||value>=RideControls::kMenuChordCount)returnfalse;c.padConfigMenu=value;' in keys
	print('pad menu chord: policy, menu row, ini and wiring agree')


if __name__ == '__main__':
	main()
