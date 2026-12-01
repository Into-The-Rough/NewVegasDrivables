#pragma once
#include "HudApi.h"
#include "Log.h"

namespace Drivables
{
	namespace AircraftDashboard
	{
		//the sdk's out-of-line tile methods are not linked; use the locked native lookup
		static const auto Child=(Tile*(__thiscall*)(Tile*,const char*))0xA03DA0;
		template<class View> struct Cache
		{
			View previous;
			UInt32 panelIdentity=0, vehicleID=0;
			float remaining=0;
			bool valid=false, missing=false;
			void Reset() { *this={}; }
			void Hide(UInt8* root,const char* name) {
				if(root)TileFloat((UInt8*)Child((Tile*)root,name),"visible",0);
				Reset();
			}
			Tile* Poll(UInt8* root,UInt32 id,float dt,const char* name) {
				if(!root||!id||!std::isfinite(dt)||dt<=0)return nullptr;
				remaining-=dt;
				bool changedVehicle=vehicleID!=id;
				if(!changedVehicle&&remaining>0)return nullptr;
				remaining=.05f;vehicleID=id;
				if(changedVehicle)valid=false;
				Tile* panel=Child((Tile*)root,name);
				if(!panel) {
					if(!missing)Log("aircraft hud: %s prefab missing",name);
					missing=true;valid=false;return nullptr;
				}
				bool changedPanel=panelIdentity!=(UInt32)panel;
				if(changedPanel||changedVehicle||missing)Log("aircraft hud: %s ready %08X",name,id);
				if(changedPanel)valid=false;
				panelIdentity=(UInt32)panel;missing=false;
				return panel;
			}
			template<size_t Texts,size_t Values>
			void Draw(Tile* panel,const View& view,const char* const(&texts)[Texts],
				const char* const(&values)[Values],const char* prefix)
			{
				static_assert(Texts==sizeof(view.text)/sizeof(*view.text));
				static_assert(Values==sizeof(view.value)/sizeof(*view.value));
				bool complete=true;
				for(unsigned i=0;i<Texts;++i) {
					if(valid&&!strcmp(view.text[i],previous.text[i]))continue;
					Tile* tile=Child(panel,texts[i]);
					if(tile)TileString((UInt8*)tile,"string",view.text[i]);
					else complete=false;
				}
				for(unsigned i=0;i<Values;++i)
					if(!valid||std::fabs(view.value[i]-previous.value[i])>.0001f)
						TileFloat((UInt8*)panel,values[i],view.value[i]);
				for(unsigned field=0;field<2;++field) {
					const char* digits=field?view.height:view.speed;
					const char* old=field?previous.height:previous.speed;
					for(unsigned i=0;i<(field?4u:3u);++i) {
						if(valid&&digits[i]==old[i])continue;
						char name[32],path[96],glyph[8]={digits[i],0};
						if(digits[i]==' ')strcpy_s(glyph,"blank");
						else if(digits[i]=='-')strcpy_s(glyph,"dash");
						sprintf_s(name,"%s%s%u",prefix,field?"Height":"Speed",i);
						sprintf_s(path,"drivables\\interface\\plane\\digit_%s.dds",glyph);
						Tile* tile=Child(panel,name);
						if(tile)TileString((UInt8*)tile,"filename",path);
						else complete=false;
					}
				}
				if(!valid)TileFloat((UInt8*)panel,"visible",1);
				previous=view;valid=complete;
			}
		};
	}
}
