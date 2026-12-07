"""a census kind rides the pool of the player's level tier when it has one and its plain pool otherwise, and the
shipped gang pools keep engines out of the early levels: bicycles with the odd motorcycle to level 8, motorcycles
and beaters to 16, buggies only from 17."""
from pathlib import Path
from tempfile import TemporaryDirectory
import configparser
import re
import subprocess

root = Path(__file__).resolve().parents[1]
source = (root / 'drivables/CensusRiders.cpp').read_text(encoding='utf-8')
squash = lambda text: re.sub(r'\s+', '', text)


def block(text, signature):
    start = text.index(signature)
    brace = text.index('{', start)
    end, depth = brace + 1, 1
    while depth:
        depth += (text[end] == '{') - (text[end] == '}')
        end += 1
    return text[start:end]


flat = squash(source)
assert 'for(UInt32form:TierForms(s_pools[kind],Traffic::PlayerTier()))if(RideShares::RideAllowed(form))forms.push_back(form);' in flat
assert 'if(tier)key+=std::to_string(tier);' in flat
assert 'for(unsignedtier=0;tier<=kTiers;tier++)Traffic::ResolveVehicles(pool.specs[tier].c_str(),pool.forms[tier]);' in flat

ini = configparser.ConfigParser(interpolation=None, strict=False)
ini.optionxform = str
ini.read(root / 'config/DrivablesTraffic.ini', encoding='utf-8')
census = ini['Census']
pool = lambda key: [name.strip() for name in census.get(key, '').split(',') if name.strip()]
CARS = {'DrvOldRustyCar', 'DrvDeSoto', 'DrvBuggy', 'DrvBuggy736'}
BUGGIES = {'DrvBuggy', 'DrvBuggy736'}
BIKES = {'DrvMotorcycle', 'DrvScrambler', 'DrvShuriken'}
gangs = ['Fiends', 'Jackals', 'Vipers', 'PowderGangers', 'Scorpions', 'Raiders']
kinds = [key for key in ini['CensusKinds']]
for gang in gangs:
    assert gang in kinds, gang
    first, second, late = pool(f's{gang}1'), pool(f's{gang}2'), pool(f's{gang}')
    assert first and second and late, gang
    bicycles = first.count('DrvRustyBicycle')
    assert bicycles >= 0.8 * len(first) and not CARS & set(first), (gang, first)
    assert set(first) - {'DrvRustyBicycle'} <= BIKES and len(first) - bicycles >= 1, (gang, 'the odd motorcycle')
    assert not BUGGIES & set(second) and BIKES & set(second), (gang, second)
    assert BUGGIES & set(late), (gang, late)
    assert not pool(f's{gang}3') and not pool(f's{gang}4'), 'levels 17 on ride the plain pool'
for gang in gangs[1:5]:
    assert 'DrvRustyBicycle' not in pool(f's{gang}2') and {'DrvOldRustyCar', 'DrvDeSoto'} <= set(pool(f's{gang}2')), gang
for faction in ('NCR', 'Legion', 'Khans', 'GunRunners'):
    assert not any(pool(f's{faction}{tier}') for tier in range(1, 5)), faction

fixture = r'''
#include <cassert>
#include <cstdio>
#include <string>
#include <vector>
using UInt32 = unsigned;
'''
checks = r'''
int main() {
 Pool pool;
 pool.forms[0] = {10, 11};
 pool.forms[1] = {1};
 pool.forms[2] = {2, 3};
 assert(&TierForms(pool, 1) == &pool.forms[1] && &TierForms(pool, 2) == &pool.forms[2]);
 assert(&TierForms(pool, 3) == &pool.forms[0] && &TierForms(pool, 4) == &pool.forms[0]);
 assert(&TierForms(pool, 0) == &pool.forms[0] && &TierForms(pool, 5) == &pool.forms[0]);
 Pool plain;
 plain.forms[0] = {7};
 for (UInt32 tier = 0; tier <= 5; tier++) assert(&TierForms(plain, tier) == &plain.forms[0]);
 std::puts("census tier pool contracts passed");
}
'''
head = source[source.index('constexpr unsigned kTiers'):source.index('//one per census kind')]
production = head + block(source, 'static const std::vector<UInt32>& TierForms(')

with TemporaryDirectory(prefix='census-tiers-') as folder:
    cpp = Path(folder) / 'harness.cpp'
    binary = Path(folder) / 'harness'
    cpp.write_text(fixture + production + checks)
    subprocess.run(['g++', '-std=c++17', '-O1', '-g', '-fsanitize=address,undefined', '-fno-omit-frame-pointer',
                    str(cpp), '-o', str(binary)], check=True)
    subprocess.run([str(binary)], check=True)
