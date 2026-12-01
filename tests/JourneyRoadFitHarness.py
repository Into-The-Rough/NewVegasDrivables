"""A ride is only ever given a journey trip its width was shown to steer from end to end: every catalogue's
fRideHalfWidth is what the road follower itself measures on its roads, and the game holds a ride against it
when a trip or a next leg is chosen."""
import re
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]


def squeezed(path):
	return re.sub(r'\s+', '', (ROOT / path).read_text(encoding='utf-8'))


def main():
	subprocess.run([sys.executable, str(ROOT / 'tools/journey_road_fit.py'), '--check'], check=True, timeout=3400)
	catalogues = sorted((ROOT / 'config/drivables/journeys').glob('*/catalogue.ini'))
	assert len(catalogues) >= 2, catalogues
	for catalogue in catalogues:
		text = catalogue.read_text(encoding='latin1')
		trips = len(re.findall(r'^\[Trip\d+\]', text, re.M))
		assert trips and len(re.findall(r'^fRideHalfWidth=', text, re.M)) == trips == len(re.findall(r'^bMounts=', text, re.M)), f'{catalogue.parent.name}: every trip states the widest wheeled ride it carries and whether it carries a mount'
	content = squeezed('drivables/JourneyContent.cpp')
	assert 'GetPrivateProfileStringA(section,"fRideHalfWidth","35",width,sizeofwidth,s_directory);trip.rideHalfWidth=strtof(width,nullptr);trip.mounts=GetPrivateProfileIntA(section,"bMounts",0,s_directory)!=0;' in content, 'a trip that states nothing carries a bicycle and no mount'
	journeys = squeezed('drivables/RiderJourneys.cpp')
	assert 'if(profile&&profile->livingMount)returntrip.mounts;return(profile?JourneyNavigation::RideHalfWidth(*profile):35.0f)<=trip.rideHalfWidth;' in journeys, 'a mount rides where mounts were shown to, a wheeled ride where its width was'
	assert 'if(!Carries(outline,entry.vehicleBase)){++narrow;continue;}' in journeys, 'a new ride is given no trip that does not carry it'
	assert 'if(Carries(JourneyContent::At(out[i]),vehicleBase))out[kept++]=out[i];' in journeys and 'Providerprovider{j.trip.quest,j.trip.vehicleBase};' in journeys, 'nor is it given one as its next leg'
	navigation = squeezed('drivables/JourneyNavigation.cpp')
	assert 'input.halfWidth=RideHalfWidth(config);' in navigation, 'the width a trip is held against is the one the follower steers with'
	print('journey road fit: every catalogued trip states the widest ride the follower steers along it, and the game keeps wider rides off it')


if __name__ == '__main__':
	main()
