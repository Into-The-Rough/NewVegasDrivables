	//the v25 row count is fixed; new discovery initialization must preserve old tank state
	for (bool repaired : {false, true}) {
		W::OnWorldReset(false); makeRefs(); fuel.clear(); faults.clear(); config=Config();
		NVSESerializationInterface old;
		old.WriteRecord32(kAlienCount);
		for(unsigned i=0;i<kAlienCount;++i){old.WriteRecord32(loadPrefix|kVehicleIDs[i]);old.WriteRecord8(kInitialized|kClaimed);}
		faults[pershing]=repaired ? "" : "Engine seized. Repair 100 and two Car Repair Tools required.";
		fuel[pershing]=79; refs[pershing].position={100,200,300};
		W::OnWorldReset(true); W::PrepareLoad(); W::Load(&old,25,old.data.size()); W::OnPostLoad(true);
		priorWrites=writes; W::Update(config);
		UInt32 common=loadPrefix|kVehicleIDs[kCommonwealth];
		UInt32 commonParent=loadPrefix|kParentIDs[kCommonwealth];
		UInt32 commonCover=loadPrefix|CoverParent(kCommonwealth);
		UInt32 pershingCover=loadPrefix|CoverParent(kPershing);
		assert(writes == priorWrites + kSeeded - kAlienCount && fuel[pershing] == 79 && refs[pershing].position.x == 100);
		assert(refs[pershingParent].disabled==!repaired && refs[pershingCover].disabled==repaired);
		assert(refs[commonParent].disabled && !refs[commonCover].disabled && fuel[common]==0);
		assert(parts[common]==(loadPrefix|VehicleServicePolicy::kCarRepairToolsLocal));
		assert(requirements[common]==100 && W::RestorationCount(common,parts[common])==2);
		assert(!W::RecoverRestored(common,true) && !W::CoveredRepairAvailable(common+1));
		config.worldCommonwealthTank=false; W::Update(config);
		assert(refs[commonCover].disabled && !W::CoveredRepairAvailable(common));
		assert(!W::FinishCoveredRepair(common) && refs[pershingParent].disabled==!repaired);
		config.worldCommonwealthTank=true; W::Update(config);
		assert(W::CoveredRepairAvailable(common) && W::FinishCoveredRepair(common)); W::Update(config);
		assert(!refs[commonParent].disabled && refs[commonCover].disabled && faults[common].empty());
		assert(!W::FinishCoveredRepair(common) && W::RecoverRestored(common,false));
		if (!repaired) { assert(W::FinishCoveredRepair(pershing)); W::Update(config); }
		assert(!refs[pershingParent].disabled && refs[pershingCover].disabled);
		fuel[common]=47; refs[common].position={400,500,600};
		NVSESerializationInterface both; W::Save(&both);
		assert(both.version == kSaveVersion && both.data.size() == 4 + 5 * kCount);
		assert(both.data[8+5*kCommonwealth]==7 && both.data[8+5*kPershing]==7);
		config.worldPlacements=false; config.worldPershing=false; config.worldCommonwealthTank=false;
		W::OnWorldReset(true);
		W::PrepareLoad();
		W::Load(&both, both.version, both.data.size());
		W::OnPostLoad(true);
		W::Update(config);
		assert(refs[pershingCover].disabled && refs[commonCover].disabled);
		assert(!refs[pershingParent].disabled && !refs[commonParent].disabled);
		assert(fuel[common]==47 && refs[common].position.x==400 && fuel[pershing]==79);
		priorLookups=lookups; priorQueued=queued;
		for(unsigned i=0;i<10000;++i)W::Update(config);
		assert(lookups==priorLookups && queued==priorQueued);
	}
	puts("Tank covers: v25 migration, current save rows, independent switches, two-toolbox recipes, persistent reveals and idle cost passed");
