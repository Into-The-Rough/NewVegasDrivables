#pragma once

namespace Drivables::RoadsideSafety
{
	constexpr UInt32 kMailboxBase = 0x00017F2E;
	constexpr UInt32 kCrateBase = 0x000E2A08;
	struct Profile
	{
		UInt32 baseID;
		const char* editorID;
	};

	//falloutnv.esm identities, ini names only tune these.
	inline constexpr Profile profiles[] = {
		{0x000153E5, "Sign25MPH01"},
		{0x000153EA, "SignDoNotEnter01"},
		{0x000153ED, "SignNoParking01"},
		{0x000153F1, "SignNoUTurn01"},
		{0x000153FD, "SignOneWay01"},
		{0x00015474, "Sign50MPH01"},
		{0x00015475, "Sign125MPH01"},
		{0x00015476, "SignFalloutShelter01"},
		{0x00015477, "SignPEDXing01"},
		{0x00015478, "SignScenic01"},
		{0x00015479, "SignStop01"},
		{0x0001547A, "SignYield01"},
		{0x0001D47C, "SignStop02"},
		{0x0001F970, "StreetLight01"},
		{0x00020765, "StreetLight02"},
		{0x00021362, "StreetLight03"},
		{0x00022609, "UtilityPoleWSingle01"},
		{0x0002260A, "UtilityPoleWSingle02"},
		{0x00028FA2, "MovieSpeakers01"},
		{0x0008D47C, "TreeJoshANV"},
		{0x0008D47D, "TreeJoshBNV"},
		{0x0008D47E, "TreeJoshCNV"},
		{0x0008D47F, "TreeJoshDNV"},
		{0x0008D480, "TreeJoshENV"},
		{0x000BE80B, "RoadBlock01"},
		{0x000CCF68, "RRSign"},
		{0x000E2869, "HVNVSign01"},
		{0x000E286A, "HVNVSign02"},
		{0x000E286B, "HVNVSign03"},
		{0x000E286C, "HVNVSign04"},
		{0x000E286D, "HVNVSign05"},
		{0x000E286E, "HVNVSign06"},
		{0x000E294B, "RangerStationCharlieSign"},
		{0x000E2A08, "CrateGenericNV"},
		{0x000E8A9B, "YuccaANV"},
		{0x000E8AA1, "YuccaBNV"},
		{0x000E8B32, "YuccaCNV"},
		{0x000EAC99, "NVBananaYucca"},
		{0x000EAC9A, "NVBananaYuccaPicked"},
		{0x000EAC9B, "NVBananaYuccaWithered"},
		{0x000EADDC, "Fallrocksign"},
		{0x000EB3F5, "NVSignFallingRocks"},
		{0x000EB40F, "NVSignHighwayI1501"},
		{0x000EB410, "NVSignHighwayI1502"},
		{0x000EB411, "NVSignHighwayI1503"},
		{0x000EB412, "NVSignHighwayI1504"},
		{0x000EB413, "NVSignHighwayI9501"},
		{0x000EB414, "NVSignHighwayI9502"},
		{0x000EB415, "NVSignHighwayI9503"},
		{0x000EB416, "NVSignHighwayI9504"},
		{0x000F1D4B, "dlc04boardwalkbarricade01"},
		{0x000F1D4C, "dlc04boardwalkbarricade02"},
		{0x000F1D4D, "dlc04boardwalkbarricade03"},
		{0x00106563, "NVSignHighway15901"},
		{0x00106564, "NVSignHighway15902"},
		{0x00106565, "NVSignHighway15903"},
		{0x00106566, "NVSignHighway16001"},
		{0x00106567, "NVSignHighway16002"},
		{0x00106568, "NVSignHighway16003"},
		{0x001068F5, "RedCanyonArrowSign"},
		{0x00109A8C, "NVNellisDangerSignA"},
		{0x00109A8D, "NVNellisDangerSignB"},
		{0x00109A8E, "NVNellisDangerSignC"},
		{0x00109A8F, "NVNellisDangerSignD"},
		{0x00109A90, "NVNellisDangerSignE"},
		{0x0010A713, "NVWoodCart"},
		{0x0010B598, "NVSignJPLroad"},
		{0x0012761F, "UtilityPoleWSingle01NV"},
		{0x00127620, "UtilityPoleWSingle02NV"},
		{0x001375CB, "NVSignStateRoad"},
		{0x001375CC, "NVSignStateNev"},
		{0x001375CD, "NVSignStateCal"},
		{0x00137CC6, "NVBSSignA"},
		{0x00137CC7, "NVBSSignB"},
		{0x0014072C, "CampGuardianSign"},
		{0x00141819, "NVSignKhan"},
		{0x00147349, "NVSignChurchSL"},
		{0x001482E0, "NVSignRad"},
		{0x0015A15E, "NVSandwichBoard02"},
		{0x0015A15F, "NVSandwichBoard01"},
		{0x0015CA40, "NVSharecropSign"},
		{0x00165977, "NCRCFsign01"},
		{0x00165978, "NCRCFsign03"},
		{0x00165979, "NCRCFsign04"},
		{0x0016597A, "NCRCFsign02"},
		{0x0016597C, "NCRCFsign05"},
		{0x0016597D, "NCRCFsign06"},
		{0x0017909C, "BonnieSpringsArrowSign"},
	};

	inline const Profile* Find(UInt32 baseID)
	{
		unsigned first = 0, last = sizeof(profiles) / sizeof(profiles[0]);
		while (first < last) {
			unsigned middle = first + (last - first) / 2;
			if (baseID < profiles[middle].baseID) last = middle;
			else if (baseID > profiles[middle].baseID) first = middle + 1;
			else return &profiles[middle];
		}
		return nullptr;
	}

	inline const char* Rejection(TESObjectREFR* ref, bool keepMailbox = false)
	{
		if (!ref || ref->typeID != kFormType_TESObjectREFR || !ref->baseForm) return "invalid-reference";
		if (ref->IsDeleted() || ref->GetDisabled()) return "unavailable";
		auto base = ref->baseForm;
		bool mailbox = keepMailbox && base->refID == kMailboxBase && base->typeID == kFormType_TESObjectCONT;
		if (base->typeID == kFormType_BGSStaticCollection) return "protected-scol";
		//only stat assets may be removed, the exact mailbox has a separate in-place damage path.
		if (base->typeID != kFormType_TESObjectSTAT && !mailbox) return "protected-functional-type";
		if (mailbox && ((TESObjectCONT*)base)->scriptForm.script) return "protected-script";
		if (ref->IsPersistent() || ref->BaseIsQuestItem()) return "protected-persistent-or-quest";
		const auto& extra = ref->extraDataList;
		if (extra.HasType(kXData_ExtraScript)) return "protected-script";
		if ((!mailbox && extra.HasType(kXData_ExtraContainerChanges))
			|| extra.HasType(kXData_ExtraDroppedItemList)) return "protected-inventory";
		if (extra.HasType(kXData_ExtraOwnership) || extra.HasType(kXData_ExtraLock)
			|| extra.HasType(kXData_ExtraMerchantContainer)) return "protected-owned-or-locked";
		if (extra.HasType(kXData_ExtraEnableStateParent) || extra.HasType(kXData_ExtraEnableStateChildren)
			|| extra.HasType(kXData_ExtraLinkedRef) || extra.HasType(kXData_ExtraLinkedRefChildren)
			|| extra.HasType(kXData_ExtraActivateRef) || extra.HasType(kXData_ExtraActivateRefChildren)
			|| extra.HasType(kXData_ExtraOpenCloseActivateRef)
			|| extra.HasType(kXData_ExtraAshPileRef)) return "protected-links";
		if (extra.HasType(kXData_ExtraAction) || extra.HasType(kXData_ExtraUsedMarkers)
			|| extra.HasType(kXData_ExtraReservedMarkers) || extra.HasType(kXData_ExtraPackage)
			|| extra.HasType(kXData_ExtraPackageStartLocation) || extra.HasType(kXData_ExtraRunOncePacks)
			|| extra.HasType(kXData_ExtraPackageData) || extra.HasType(kXData_ExtraPatrolRefData)
			|| extra.HasType(kXData_ExtraPatrolRefInUseData)) return "protected-interaction";
		if (extra.HasType(kXData_ExtraTeleport) || extra.HasType(kXData_ExtraMapMarker)
			|| extra.HasType(kXData_ExtraXTarget) || extra.HasType(kXData_ExtraNavMeshPortal)
			|| extra.HasType(kXData_ExtraModelSwap)) return "protected-special-reference";
		const auto* profile = Find(base->refID);
		const char* editorID = profile || mailbox ? base->GetEditorID() : nullptr;
		if ((!profile && !mailbox) || !editorID
			|| _stricmp(mailbox ? "MailboxDestroyed" : profile->editorID, editorID)) return "unapproved-base";
		return nullptr;
	}
}
