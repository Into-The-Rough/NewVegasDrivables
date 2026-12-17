"""The Thunderdome greets a first visit with one card, remembered beside the tips once it is acknowledged."""
from pathlib import Path
import re
ROOT=Path(__file__).resolve().parents[1]
flat=lambda path:re.sub(r'\s+','',(ROOT/path).read_text())
dome=flat('drivables/Thunderdome.cpp')
#nothing is asked of the tips file once welcomed or while outside the arena, and leaving ends a postponement
assert 'boolWelcomePending(){if(s_welcomed>0)returnfalse;if(!InArena()){s_welcomePostponed=false;returnfalse;}if(s_welcomed<0)s_welcomed=Hints::NoticeSeen(kWelcomeKey);return!s_welcomed&&!s_welcomePostponed&&!s_welcomeShowing&&!RaceTravel::Busy();}' in dome
assert 'constchar*OpenWelcome(boolpad){if(!WelcomePending())returnnullptr;s_welcomeShowing=true;' in dome
#the menu key is named as it is bound
assert 'Hints::MenuLabel(menu,pad);' in dome and '%sGaragecanspawnyourown.RETURNHOMEonthe%sRacingpagetakesyoubackwhereyoustarted.",menu,menu);' in dome
#only an acknowledgement is kept, closing it any other way leaves it to be shown again
assert 'voidWelcomeEnded(boolacknowledged,boolpostponed){if(!s_welcomeShowing)return;s_welcomeShowing=false;s_welcomePostponed=postponed;if(!acknowledged)return;s_welcomed=1;Hints::NoticeShown(kWelcomeKey);' in dome
hints=flat('drivables/Hints.cpp')
assert 'boolNoticeSeen(constchar*key){charpath[MAX_PATH];IniPath(path);returnGetPrivateProfileIntA("Notices",key,0,path)!=0;}' in hints
assert 'WritePrivateProfileStringA("Notices",key,"1",path)' in hints
menu=flat('drivables/ConfigMenu.cpp')
assert '(Hints::ChoicePending()||HorseIntroduction::Pending()||Thunderdome::WelcomePending()||FeatureGuides::Pending());' in menu
assert 'elseif(constchar*welcome=Thunderdome::OpenWelcome(s_usingPad)){s_notice.title="WELCOMETOTHETHUNDERDOME";s_notice.body=welcome;' in menu
assert 's_notice.active=Thunderdome::WelcomeActive;' in menu
assert 'Thunderdome::WelcomeEnded(end==NoticeEnd::Acknowledged,end==NoticeEnd::Postponed);' in menu
standings=flat('drivables/RaceStandings.cpp')
assert 'constexprfloatkOpacity=0.6f;' in standings and 'NativeUI::BeginFrame(s_alpha*kOpacity,NativeUI::Pointer(),pad);' in standings
print('PASS thunderdome welcome: once per install, postponed for the visit, positions list at 60%')
