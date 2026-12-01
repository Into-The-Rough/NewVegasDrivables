#pragma once

class TESForm;

namespace Drivables
{
	unsigned char SurfaceClass(int material);
	//a terrain hit is judged by its land texture, any other hit by its material and base form
	bool RoadLikeHit(int material, unsigned landTextureID, TESForm* base);
	//engine name table at 0x11B0940
	enum HavokMaterial {
		kHavokStone,
		kHavokCloth,
		kHavokDirt,
		kHavokGlass,
		kHavokGrass,
		kHavokMetal,
		kHavokOrganic,
		kHavokSkin,
		kHavokWater,
		kHavokWood,
		kHavokHeavyStone,
		kHavokHeavyMetal,
		kHavokHeavyWood,
		kHavokChain,
		kHavokBottlecap,
		kHavokElevator,
		kHavokHollowMetal,
		kHavokSheetMetal,
		kHavokSand,
		kHavokBrokenConcrete,
		kHavokVehicleBody,
		kHavokVehiclePartSolid,
		kHavokVehiclePartHollow,
		kHavokBarrel,
		kHavokBottle,
		kHavokSodaCan,
		kHavokPistol,
		kHavokRifle,
		kHavokShoppingCart,
		kHavokLunchbox,
		kHavokBabyRattle,
		kHavokRubberBall,
		kHavokChainlink,
		kHavokTile,
		kHavokCarpet,
		kHavokTumbleweed
	};
	inline bool SoilMaterial(int material)
	{
		return material == kHavokDirt || material == kHavokSand;
	}
	inline bool LooseGroundMaterial(int material)
	{
		return SoilMaterial(material) || material == kHavokGrass;
	}
	//0x83a910 returns impactmixer sound categories, not sdk MaterialType
	int MaterialSurfaceType(int material);
}
