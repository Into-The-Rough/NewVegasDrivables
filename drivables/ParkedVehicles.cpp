#include "nvse/GameAPI.h"
#include "VehicleProfiles.h"
#include "nvse/GameForms.h"
#include "nvse/GameObjects.h"
#include "nvse/GameData.h"
#include "nvse/GameProcess.h"
#include "nvse/GameOSDepend.h"
#include "nvse/GameUI.h"
#include "nvse/GameSound.h"
#include "nvse/nvse/SafeWrite.h"
#include "drivables/Log.h"
#include "drivables/MotorcycleParking.h"
#include "drivables/PlaneGearCollision.h"
#include "drivables/EngineUI.h"
#include "dynamics/ContactFilter.h"
#include "dynamics/DynamicsCore.h"
#include "dynamics/TumbleCore.h"
#include "dynamics/HavokBody.h"
#include "dynamics/GroundHitSelection.h"
#include "dynamics/TyrePatch.h"
#include "dynamics/SkidMarks.h"
#include "audio/FnvAudioBackend.h"
#include "audio/FnvImpactBackend.h"
#include "audio/BicycleAudioState.h"
#include "camera/VehicleCameraState.h"
#include "drivables/ConfigKeys.h"
#include "drivables/RecoveryHeuristic.h"
#include "drivables/VehicleBailout.h"
#include "drivables/VehicleRadio.h"
#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <string>
#include <vector>
#include <map>
#include <new>
#include <set>
#include <algorithm>
#include <intrin.h>
#include <float.h>
#include <cstddef>
#include <cerrno>
#include <climits>
#include <cstdlib>
#include "drivables/CoreState.h"
#include "drivables/HavokPhysics.h"
#include "drivables/OneBody.h"
#include "drivables/RiderAnim.h"
#include "drivables/BicycleFall.h"
#include "drivables/Tyres.h"
#include "drivables/PuncturedTyre.h"
#include "drivables/ParkedVehicles.h"
#include "src/BicycleMass.h"
#include "drivables/PoseShadow.h"
#include "drivables/ParkedPose.h"
#include "drivables/VehicleRecovery.h"
#include "dynamics/TyreDeformation.h"
#include "drivables/Balloon.h"
#include "drivables/HangGlider.h"
#include "drivables/OneBody.h"
#include "drivables/WorldClock.h"

namespace Drivables
{
	//kHull_Never = structural, never retried. kHull_Retry = transient, backed off.
	enum HullSpawnResult { kHull_Spawned, kHull_Retry, kHull_Never };
	static HullSpawnResult ParkedHullSpawn(Actor* veh);
	static std::map<UInt32, UInt32> s_parkedHullRetry;	//refID -> drain passes to wait

	static const DrivingDynamics::SupportPoint kHotrodSupportHull[] = {
		{ -111.629f, -33.971f, 46.399f },
		{ -111.621f, 35.100f, 39.981f },
		{ -111.326f, 40.432f, 39.981f },
		{ -108.341f, 42.548f, 58.092f },
		{ -105.888f, -40.929f, 64.285f },
		{ -102.957f, -73.019f, 33.888f },
		{ -101.385f, -73.019f, 17.929f },
		{ -101.385f, 73.019f, 39.070f },
		{ -100.388f, -41.356f, 71.116f },
		{ -99.307f, 76.011f, 28.499f },
		{ -98.833f, -73.019f, 13.153f },
		{ -95.397f, -73.019f, 48.031f },
		{ -95.397f, 73.019f, 8.968f },
		{ -95.356f, -76.011f, 15.476f },
		{ -95.356f, 76.011f, 15.476f },
		{ -92.441f, -76.011f, 11.924f },
		{ -91.212f, -73.019f, 5.533f },
		{ -88.590f, 42.686f, 80.117f },
		{ -83.568f, -66.211f, 67.199f },
		{ -83.568f, 66.211f, 67.199f },
		{ -83.245f, 45.207f, 81.759f },
		{ -81.426f, -61.739f, 0.548f },
		{ -81.254f, 73.019f, 1.408f },
		{ -80.439f, 76.011f, 5.509f },
		{ -80.253f, -76.679f, 35.066f },
		{ -80.253f, 76.679f, 35.066f },
		{ -77.340f, 66.975f, 68.202f },
		{ -75.866f, -61.739f, 0.000f },
		{ -75.866f, 73.019f, 0.877f },
		{ 24.592f, -53.936f, 99.905f },
		{ 33.205f, -42.480f, 104.124f },
		{ 33.700f, -43.774f, 103.974f },
		{ 107.027f, 66.520f, 57.025f },
		{ 114.038f, 0.285f, 87.532f },
		{ 116.478f, -65.768f, 1.295f },
		{ 117.668f, 5.252f, 84.717f },
		{ 121.160f, -65.768f, 2.716f },
		{ 121.160f, 65.768f, 2.716f },
		{ 126.915f, 67.374f, 41.081f },
		{ 129.257f, -65.768f, 43.423f },
		{ 129.257f, 65.768f, 8.126f },
		{ 129.607f, 67.374f, 37.801f },
		{ 129.630f, 62.489f, 7.752f },
		{ 132.361f, -65.768f, 39.641f },
		{ 132.361f, 65.768f, 39.641f },
		{ 132.800f, 62.489f, 11.615f },
		{ 134.667f, -65.768f, 16.223f },
		{ 134.667f, 65.768f, 35.326f },
		{ 136.087f, 65.768f, 20.905f },
		{ 136.567f, -65.768f, 25.774f },
		{ 136.865f, -58.739f, 30.798f },
		{ 137.360f, -58.739f, 25.774f },
	};
	static const DrivingDynamics::SupportPoint kBuggySupportHull[] = {
		{-169.536f, -0.000f, 56.523f},
		{-169.398f, -0.000f, 55.754f},
		{-167.451f, -8.027f, 59.694f},
		{-167.451f, 8.027f, 59.694f},
		{-164.139f, -0.000f, 72.054f},
		{-161.409f, -0.000f, 76.132f},
		{-129.016f, 15.268f, 92.386f},
		{-114.968f, 82.779f, 36.894f},
		{-114.773f, -82.340f, 43.765f},
		{-112.734f, 82.339f, 50.465f},
		{-109.480f, -82.340f, 17.151f},
		{-109.075f, -82.779f, 17.421f},
		{-109.075f, 82.779f, 17.421f},
		{-105.107f, 82.339f, 11.816f},
		{-104.758f, -82.779f, 12.154f},
		{-104.745f, -84.352f, 41.770f},
		{-104.745f, 84.352f, 41.770f},
		{-104.694f, -82.779f, 61.606f},
		{-99.698f, -82.340f, 7.369f},
		{-93.519f, -82.339f, 69.623f},
		{-93.340f, 82.779f, 69.172f},
		{-87.189f, -73.627f, 0.707f},
		{-86.917f, 82.340f, 2.075f},
		{-86.917f, 82.340f, 71.622f},
		{-86.822f, 82.779f, 2.551f},
		{-80.053f, 82.339f, 1.395f},
		{-70.826f, 23.102f, 113.720f},
		{-35.152f, -13.194f, 127.196f},
		{-34.186f, -8.505f, 129.105f},
		{-33.816f, -2.047f, 129.933f},
		{127.681f, 73.541f, 0.000f},
		{134.270f, -82.288f, 67.993f},
		{134.360f, -81.868f, 1.983f},
		{140.499f, -82.288f, 4.324f},
		{140.670f, -81.867f, 3.893f},
		{140.670f, 81.867f, 3.893f},
		{146.575f, 81.868f, 63.389f},
		{151.350f, 82.288f, 11.555f},
		{151.411f, 82.288f, 58.815f},
		{151.744f, -81.867f, 59.138f},
		{155.537f, -82.288f, 53.782f},
		{155.537f, 82.288f, 53.782f},
		{155.923f, 81.868f, 54.040f},
		{159.034f, -81.867f, 22.203f},
		{160.983f, 81.868f, 28.605f},
		{161.168f, -82.288f, 35.172f},
		{182.238f, 28.038f, 30.319f},
		{184.227f, 30.739f, 44.276f},
		{184.755f, -28.372f, 44.828f},
		{189.457f, 0.000f, 36.232f},
	};
	static const DrivingDynamics::SupportPoint kBuggy736SupportHull[] = {
		{ -167.236f, -57.705f, 52.978f },
		{ -167.121f, 62.041f, 52.357f },
		{ -166.334f, -65.373f, 52.991f },
		{ -164.941f, 65.016f, 57.668f },
		{ -164.416f, -68.282f, 53.019f },
		{ -164.416f, 68.281f, 52.396f },
		{ -163.920f, -52.485f, 29.045f },
		{ -163.383f, 67.647f, 57.866f },
		{ -163.301f, 46.695f, 21.656f },
		{ -163.301f, 47.255f, 22.014f },
		{ -163.166f, -2.168f, 82.430f },
		{ -162.373f, -6.450f, 82.732f },
		{ -161.557f, -70.234f, 52.437f },
		{ -161.557f, 70.234f, 52.437f },
		{ -160.844f, -69.394f, 58.163f },
		{ -160.844f, 69.394f, 58.163f },
		{ -160.705f, -54.482f, 25.302f },
		{ -159.389f, -54.296f, 23.798f },
		{ -149.761f, 19.518f, 87.946f },
		{ -117.288f, 75.904f, 26.148f },
		{ -115.269f, -75.831f, 8.486f },
		{ -113.164f, -74.929f, 4.303f },
		{ -105.037f, -67.493f, 0.447f },
		{ -105.002f, 74.184f, 0.621f },
		{ -104.844f, 75.448f, 1.418f },
		{ -100.500f, -67.493f, 0.000f },
		{ -100.500f, 74.929f, 0.461f },
		{ -48.324f, 37.385f, 126.570f },
		{ -47.755f, 28.580f, 127.938f },
		{ -47.571f, 41.958f, 124.036f },
		{ -46.628f, -41.783f, 124.124f },
		{ 38.756f, -40.721f, 118.480f },
		{ 39.380f, 39.144f, 118.537f },
		{ 83.489f, -75.904f, 23.250f },
		{ 95.957f, -70.183f, 60.341f },
		{ 104.844f, -75.448f, 1.420f },
		{ 109.021f, -75.448f, 2.687f },
		{ 109.223f, 74.929f, 2.199f },
		{ 109.332f, -74.184f, 1.937f },
		{ 115.269f, 75.831f, 38.026f },
		{ 116.244f, 75.448f, 7.514f },
		{ 121.559f, -74.929f, 14.535f },
		{ 122.203f, 43.487f, 74.579f },
		{ 133.816f, -69.530f, 53.360f },
		{ 133.816f, 69.530f, 53.360f },
		{ 135.173f, -68.856f, 49.469f },
		{ 135.173f, 68.856f, 48.846f },
		{ 135.678f, -68.193f, 52.902f },
		{ 136.748f, 66.644f, 48.872f },
		{ 136.942f, -66.223f, 52.546f },
		{ 136.942f, 66.223f, 52.546f },
		{ 136.964f, 32.296f, 16.601f },
		{ 139.269f, 32.839f, 19.755f },
		{ 139.568f, -40.344f, 52.325f },
		{ 142.650f, 28.136f, 27.213f }
	};
	static const DrivingDynamics::SupportPoint kCorvegaSupportHull[] = {
		{ -238.123f, -89.537f, 55.907f },
		{ -238.123f, 89.537f, 55.907f },
		{ -236.826f, -91.153f, 56.967f },
		{ -236.826f, 91.153f, 56.967f },
		{ -236.826f, 91.413f, 55.283f },
		{ -234.681f, -75.369f, 19.899f },
		{ -234.681f, 75.369f, 19.899f },
		{ -234.675f, -92.010f, 57.824f },
		{ -232.900f, -87.412f, 28.405f },
		{ -231.998f, 91.283f, 33.160f },
		{ -230.499f, -93.108f, 38.660f },
		{ -222.326f, 81.812f, 82.079f },
		{ -221.989f, -79.635f, 84.406f },
		{ -221.989f, 79.635f, 84.406f },
		{ -218.895f, 82.310f, 82.544f },
		{ -131.640f, 74.262f, 0.000f },
		{ -131.299f, 77.893f, 1.494f },
		{ 45.289f, -67.655f, 98.448f },
		{ 50.124f, -54.012f, 104.197f },
		{ 58.144f, -29.413f, 106.821f },
		{ 131.299f, -80.996f, 1.494f },
		{ 131.640f, 56.534f, 0.000f },
		{ 161.209f, -86.107f, 17.519f },
		{ 168.814f, 82.255f, 17.437f },
		{ 173.700f, -96.767f, 47.000f },
		{ 173.700f, 96.767f, 47.000f },
		{ 189.620f, 89.136f, 39.880f },
		{ 190.577f, 88.359f, 68.635f },
		{ 192.963f, -86.150f, 73.737f },
		{ 192.963f, 86.150f, 73.737f },
		{ 194.529f, -81.901f, 77.148f },
		{ 194.529f, 81.901f, 77.148f },
		{ 195.064f, -60.831f, 13.930f },
		{ 195.128f, 76.502f, 77.946f },
		{ 196.306f, 81.088f, 75.155f },
		{ 196.918f, -86.675f, 45.983f },
		{ 196.918f, -85.906f, 43.111f },
		{ 196.918f, 85.906f, 43.111f },
		{ 199.071f, 83.803f, 45.213f },
		{ 204.706f, -0.000f, 80.215f },
		{ 207.521f, -57.194f, 24.351f },
		{ 207.841f, 55.161f, 23.509f },
		{ 213.635f, -27.316f, 50.747f },
		{ 214.218f, -20.298f, 52.583f }
	};
	static const DrivingDynamics::SupportPoint kTruckFlatbedSupportHull[] = {
		{ -390.138f, -81.669f, 60.888f },
		{ -390.138f, 80.436f, 60.888f },
		{ -378.293f, -118.563f, 148.128f },
		{ -378.293f, -118.563f, 151.490f },
		{ -378.293f, -113.747f, 105.589f },
		{ -378.293f, 113.747f, 105.589f },
		{ -378.293f, 118.563f, 148.128f },
		{ -378.293f, 118.563f, 151.490f },
		{ -271.106f, -101.773f, 6.706f },
		{ -260.273f, -87.520f, 1.573f },
		{ -248.326f, -87.520f, 0.000f },
		{ -248.326f, 101.773f, 0.602f },
		{ -248.326f, 105.698f, 6.004f },
		{ 59.113f, -0.000f, 242.587f },
		{ 137.321f, -100.212f, 234.352f },
		{ 137.403f, -97.811f, 236.367f },
		{ 141.844f, 97.627f, 234.742f },
		{ 156.291f, -0.000f, 240.079f },
		{ 174.855f, -101.978f, 2.154f },
		{ 227.592f, -122.642f, 73.439f },
		{ 227.592f, 122.642f, 73.439f },
		{ 229.102f, -111.886f, 34.170f },
		{ 230.842f, 63.449f, 194.448f },
		{ 240.436f, -62.289f, 185.854f },
		{ 250.819f, 121.939f, 103.598f },
		{ 263.637f, 114.060f, 113.873f },
		{ 263.945f, 99.956f, 34.170f },
		{ 264.920f, -116.145f, 105.403f },
		{ 273.125f, 90.477f, 119.580f },
		{ 277.167f, -118.125f, 75.995f },
		{ 277.167f, -116.241f, 68.962f },
		{ 277.167f, 116.240f, 68.962f },
		{ 277.167f, 118.125f, 75.995f },
		{ 282.286f, -81.802f, 34.170f },
		{ 290.929f, 54.010f, 34.170f },
		{ 292.882f, -81.966f, 46.151f },
		{ 300.209f, 59.581f, 46.147f },
		{ 300.733f, -56.763f, 59.121f }
	};
	static const DrivingDynamics::SupportPoint kFormulaSupportHull[] = {
		{-146.870f, 0.000f, 35.664f},
		{-145.860f, 11.535f, 14.653f},
		{-145.695f, 11.212f, 13.568f},
		{-145.681f, -11.697f, 13.698f},
		{-143.749f, -13.076f, 11.858f},
		{-143.396f, 8.817f, 42.953f},
		{-142.878f, -4.001f, 47.134f},
		{-136.252f, -4.058f, 55.664f},
		{-120.446f, 61.191f, 28.605f},
		{-120.011f, -61.191f, 33.572f},
		{-116.613f, 61.191f, 14.303f},
		{-116.613f, 61.191f, 42.908f},
		{-115.414f, 63.160f, 28.605f},
		{-113.753f, -61.191f, 10.218f},
		{-113.753f, 61.191f, 10.218f},
		{-112.256f, -63.160f, 16.818f},
		{-110.421f, 3.457f, 73.881f},
		{-110.228f, -61.191f, 50.518f},
		{-109.899f, -63.160f, 13.452f},
		{-106.143f, -61.191f, 3.832f},
		{-101.624f, -61.191f, 55.485f},
		{-101.624f, 61.191f, 55.485f},
		{-96.808f, 61.191f, 0.435f},
		{-96.808f, 61.191f, 56.775f},
		{-94.801f, 0.629f, 81.280f},
		{-91.841f, -61.191f, 0.000f},
		{-91.841f, 61.191f, 0.000f},
		{-83.778f, -63.160f, 50.757f},
		{-0.572f, -7.447f, 95.096f},
		{-0.353f, 0.000f, 96.073f},
		{91.841f, -61.191f, 57.210f},
		{96.808f, -61.191f, 0.435f},
		{96.808f, -61.191f, 56.775f},
		{101.624f, -61.191f, 1.725f},
		{101.624f, 61.191f, 1.725f},
		{106.143f, 61.191f, 53.378f},
		{109.899f, 63.160f, 43.758f},
		{110.228f, 61.191f, 6.692f},
		{112.256f, 63.160f, 40.392f},
		{113.753f, -61.191f, 46.992f},
		{113.753f, 61.191f, 10.218f},
		{113.753f, 61.191f, 46.992f},
		{116.613f, -61.191f, 14.303f},
		{116.613f, -61.191f, 42.908f},
		{116.613f, 61.191f, 14.303f},
		{118.721f, -61.191f, 18.822f},
		{118.721f, 61.191f, 38.389f},
		{120.011f, 61.191f, 23.638f},
		{120.446f, -61.191f, 28.605f},
		{127.064f, 8.188f, 55.430f},
		{132.054f, -8.315f, 45.443f},
		{132.554f, -0.970f, 48.932f},
		{133.181f, 0.000f, 40.779f}};
	static const DrivingDynamics::SupportPoint kTruckArmySupportHull[] = {
		{-390.826f, 95.907f, 268.044f},
		{-390.782f, 102.903f, 263.139f},
		{-390.336f, 86.869f, 272.446f},
		{-390.229f, 107.547f, 257.667f},
		{-390.138f, -81.669f, 60.888f},
		{-390.138f, 80.436f, 60.888f},
		{-386.839f, 57.289f, 280.807f},
		{-381.392f, 23.527f, 283.912f},
		{-378.293f, -118.563f, 148.128f},
		{-378.293f, -118.563f, 151.490f},
		{-378.293f, -113.747f, 105.589f},
		{-378.293f, 113.747f, 105.589f},
		{-378.293f, 118.563f, 148.128f},
		{-373.518f, -23.527f, 283.912f},
		{-363.478f, -109.190f, 251.851f},
		{-363.143f, -102.903f, 263.139f},
		{-363.099f, -107.547f, 257.667f},
		{-275.411f, 0.000f, 283.912f},
		{-271.106f, -101.773f, 6.706f},
		{-260.273f, -87.520f, 1.573f},
		{-248.326f, -87.520f, 0.000f},
		{-248.326f, 101.773f, 0.602f},
		{-248.326f, 105.698f, 6.004f},
		{1.174f, -107.547f, 257.667f},
		{1.174f, -95.907f, 268.044f},
		{1.174f, -57.289f, 280.807f},
		{1.174f, 23.527f, 283.912f},
		{141.844f, 97.627f, 234.742f},
		{174.855f, -101.978f, 2.154f},
		{227.592f, -122.642f, 73.439f},
		{227.592f, 122.642f, 73.439f},
		{229.102f, -111.886f, 34.170f},
		{230.842f, 63.449f, 194.448f},
		{240.436f, -62.289f, 185.854f},
		{250.819f, 121.939f, 103.598f},
		{263.637f, 114.060f, 113.873f},
		{263.945f, 99.956f, 34.170f},
		{264.920f, -116.145f, 105.403f},
		{273.125f, 90.477f, 119.580f},
		{277.167f, -118.125f, 75.995f},
		{277.167f, -116.241f, 68.962f},
		{277.167f, 116.240f, 68.962f},
		{277.167f, 118.125f, 75.995f},
		{282.286f, -81.802f, 34.170f},
		{290.929f, 54.010f, 34.170f},
		{292.882f, -81.966f, 46.151f},
		{300.209f, 59.581f, 46.147f},
		{300.733f, -56.763f, 59.121f}};

	struct UnoccupiedCoastSlot
	{
		UnoccupiedCoastState state;
		VehicleSessionState bank;
		UInt32 sequence = 0;
	};
	static const DrivingDynamics::SupportPoint kTruckFireSupportHull[] = {
		{-390.138f, -73.357f, 40.341f},
		{-390.138f, 73.589f, 40.341f},
		{-383.119f, -83.097f, 199.652f},
		{-365.321f, 72.087f, 217.492f},
		{-361.396f, -74.497f, 222.501f},
		{-361.396f, 71.671f, 222.590f},
		{-355.836f, 71.476f, 224.977f},
		{-299.998f, -111.882f, 61.057f},
		{-260.273f, -87.520f, 1.573f},
		{-248.326f, -87.520f, 0.000f},
		{-248.326f, 101.773f, 0.602f},
		{-248.326f, 105.698f, 6.004f},
		{-70.572f, -6.891f, 277.025f},
		{-9.051f, -6.891f, 277.025f},
		{111.260f, 0.581f, 256.844f},
		{137.321f, -100.212f, 232.745f},
		{137.403f, -97.811f, 234.759f},
		{141.844f, 97.627f, 233.134f},
		{174.855f, -101.978f, 2.154f},
		{227.592f, -122.642f, 71.831f},
		{227.592f, 122.642f, 71.831f},
		{229.102f, -111.886f, 32.562f},
		{230.842f, 63.449f, 192.840f},
		{240.436f, -62.289f, 184.246f},
		{250.819f, 121.939f, 101.990f},
		{263.637f, 114.060f, 112.265f},
		{263.945f, 99.956f, 32.562f},
		{264.920f, -116.145f, 103.795f},
		{273.125f, 90.477f, 117.973f},
		{277.167f, -118.125f, 74.388f},
		{277.167f, -116.241f, 67.354f},
		{277.167f, 116.240f, 67.354f},
		{277.167f, 118.125f, 74.388f},
		{282.286f, -81.802f, 32.562f},
		{290.929f, 54.010f, 32.562f},
		{292.882f, -81.966f, 44.544f},
		{300.209f, 59.581f, 44.540f},
		{300.733f, -56.763f, 57.514f}};

	static UnoccupiedCoastSlot s_unoccupiedCoasts[kMaxUnoccupiedCoasts];
	static UInt32 s_unoccupiedCoastSequence = 0;

	float s_dbgHullClip = 999.0f, s_dbgHullPost = 999.0f, s_dbgHullAnchorZ = 0;

	std::map<UInt32, ParkedPose> s_parkedPoses;
	std::map<UInt32, ParkedMotionState> s_parkedMotion;

	//the actor rig needs this root body while its character controller is assembled, but
	//layer 7 still pairs with the player's layer 30 controller and its full-envelope box
	//duplicates the dedicated parked hull. remove only that object after the hull is solid;
	//the layer-8 Body child remains in the world for ordinary actor hit handling
	static bool DisableParkedActorEnvelope(Actor* veh)
	{
		UInt8* root = GetVehicleNode(veh);
		NiAVObject* rot = root ? (NiAVObject*)((UInt8*(__cdecl*)(UInt8*, const char*))
			kAddr_GetObjectByName)(root, "RotControl") : nullptr;
		bhkNiCollisionObject* collision = rot ? rot->m_collisionObject : nullptr;
		bhkWorldObject* wrapper = collision ? collision->worldObj : nullptr;
		hkpWorldObject* object = wrapper ? (hkpWorldObject*)wrapper->refObject : nullptr;
		if (!rot || !wrapper || !object) return false;
		if (!object->pWorld && (wrapper->bodyFlags & 0x40)) return true;
		if (object->pWorld)
			((bool(__cdecl*)(NiAVObject*, bool, bool))0xC69EE0)(rot, false, true);
		((bool(__cdecl*)(NiAVObject*, bool, bool, bool))0xC6A200)(
			rot, true, false, true);
		bool disabled = !object->pWorld && (wrapper->bodyFlags & 0x40);
		if (!disabled)
			Log("parked collision: failed to disable RotControl envelope for %08X",
				veh->refID);
		return disabled;
	}

	static std::map<UInt32, NiVector3> s_parkedHullSynced;	//where each hull body was last placed
	//the body the arm pass configured. the ghost and stash checks cover allocator reuse
	//when a cell round trip rebuilds the body at the same address
	static std::map<UInt32, UInt8*> s_parkedHullArmedBody;
	struct ParkedHullQuarantine
	{
		NiVector3 lastVehiclePosition = {};
		float lastVehicleYaw = 0;
		UInt32 stableFrames = 0;
		UInt32 syncAttempts = 0;
		bool reported = false;
		bool verifyReported = false;
	};
	static std::map<UInt32, ParkedHullQuarantine> s_parkedHullQuarantine;
	constexpr float kHullReferenceTolerance = 4.0f;
	constexpr float kHullStableDistanceSq = 0.25f;
	constexpr float kHullStableYaw = 0.002f;
	constexpr UInt32 kHullStableFrames = 8;
	static float ParkedYawDifference(float a, float b);

	//the global switch outranks every profile. a partial disable would leave armed boxes
	//standing while the comparison run believes there are none
	static bool ParkedHullsEnabled() { return s_cfgGlobal.parkedHull != 0; }

	void ParkedHullDrop(UInt32 vehRefID)
	{
		auto it = s_parkedHull.find(vehRefID);
		if (it == s_parkedHull.end()) return;
		UInt32 hullID = it->second;
		s_parkedHull.erase(it);
		s_parkedHullArm.erase(vehRefID);
		s_parkedHullSynced.erase(vehRefID);
		s_parkedHullArmedBody.erase(vehRefID);
		s_parkedHullQuarantine.erase(vehRefID);
		TESForm* f = LookupForm(hullID);
		if (f && f->typeID == kFormType_TESObjectREFR)
			DeleteTemporaryReference((TESObjectREFR*)f);
		Log("parked hull %08X dropped for %08X", hullID, vehRefID);
	}

	constexpr float kHullStashDrop = 30000.0f;	//game units below the world while ghosted

	static bool ParkedHullForceInert(TESObjectREFR* hullRef, UInt8* worldObj,
		bool* changed = nullptr)
	{
		if (changed) *changed = false;
		if (!hullRef || !worldObj) return false;
		hkpWorldObject* body = (hkpWorldObject*)((bhkWorldObject*)worldObj)->refObject;
		if (!body) return false;
		bool touched = false;
		if (!(body->filterFlags & hkpWorldObject::kFilterFlag_NoCollision)) {
			body->filterFlags |= hkpWorldObject::kFilterFlag_NoCollision;
			((bhkWorldObject*)worldObj)->UpdateCollisionFilter();
			touched = true;
		}
		bhkRigidBody* rigid = (bhkRigidBody*)worldObj;
		hkVector4 position;
		rigid->GetPosition(&position);
		if (!HavokBody::Finite(position.x) || !HavokBody::Finite(position.y)
			|| !HavokBody::Finite(position.z))
			return false;
		if (changed) *changed = touched;
		return true;
	}

	//the hull is a permanent property of its vehicle: created once, then only switched.
	//ghosted while the car is driven, solid and repositioned whenever it parks
	void ParkedHullGhost(UInt32 vehRefID)
	{
		auto it = s_parkedHull.find(vehRefID);
		if (it == s_parkedHull.end()) return;
		TESForm* f = LookupForm(it->second);
		if (!f || f->typeID != kFormType_TESObjectREFR) return;
		UInt8* worldObj = nullptr;
		NiAVObject* root = nullptr;
		UInt8* body = HkResolveBody((TESObjectREFR*)f, &worldObj, &root);
		if (!body || !worldObj) return;
		bool changed = false;
		if (ParkedHullForceInert((TESObjectREFR*)f, worldObj, &changed) && changed)
			Log("parked hull %08X ghosted for %08X", it->second, vehRefID);
	}

	static bool ParkedHullVehicleStable(UInt32 vehID, const NiVector3& position,
		float yaw)
	{
		auto inserted = s_parkedHullQuarantine.emplace(vehID, ParkedHullQuarantine());
		ParkedHullQuarantine& state = inserted.first->second;
		if (inserted.second) {
			state.lastVehiclePosition = position;
			state.lastVehicleYaw = yaw;
			state.stableFrames = 1;
			return false;
		}
		float dx = position.x - state.lastVehiclePosition.x;
		float dy = position.y - state.lastVehiclePosition.y;
		float dz = position.z - state.lastVehiclePosition.z;
		if (dx * dx + dy * dy + dz * dz > kHullStableDistanceSq
			|| ParkedYawDifference(yaw, state.lastVehicleYaw) > kHullStableYaw) {
			state.lastVehiclePosition = position;
			state.lastVehicleYaw = yaw;
			state.stableFrames = 1;
			state.syncAttempts = 0;
			state.reported = false;
			state.verifyReported = false;
			return false;
		}
		if (state.stableFrames < kHullStableFrames) state.stableFrames++;
		return state.stableFrames >= kHullStableFrames;
	}

	enum ParkedHullFault
	{
		kHullFault_None = 0,
		kHullFault_World = 1 << 0,
		kHullFault_Motion = 1 << 1,
		kHullFault_Layer = 1 << 2,
		kHullFault_Group = 1 << 3,
		kHullFault_Flags = 1 << 4,
		kHullFault_Friction = 1 << 5,
		kHullFault_Position = 1 << 6
	};

	static UInt32 ParkedHullFaults(UInt8* body, UInt8* worldObj, UInt16 group,
		const hkVector4& expectedPosition, bool solid)
	{
		if (!body || !worldObj) return kHullFault_World;
		hkpWorldObject* object = (hkpWorldObject*)body;
		UInt32 faults = object->pWorld ? 0 : kHullFault_World;
		if (((hkpRigidBody*)body)->motion.type != hkpMotion::kMotionType_FixedRigid)
			faults |= kHullFault_Motion;
		if ((object->layerType & 0x7F) != 3) faults |= kHullFault_Layer;
		if (object->group != group) faults |= kHullFault_Group;
		UInt8 forbidden = hkpWorldObject::kFilterFlag_Linked;
		if (solid) forbidden |= hkpWorldObject::kFilterFlag_NoCollision;
		if ((object->filterFlags & forbidden)
			|| (!solid && !(object->filterFlags & hkpWorldObject::kFilterFlag_NoCollision)))
			faults |= kHullFault_Flags;
		float friction = ((hkpRigidBody*)body)->friction;
		if (!HavokBody::Finite(friction) || fabsf(friction - 0.1f) > 0.001f)
			faults |= kHullFault_Friction;
		hkVector4 actual;
		((bhkRigidBody*)worldObj)->GetPosition(&actual);
		float dx = actual.x - expectedPosition.x;
		float dy = actual.y - expectedPosition.y;
		float dz = actual.z - expectedPosition.z;
		if (!HavokBody::Finite(actual.x) || !HavokBody::Finite(actual.y)
			|| !HavokBody::Finite(actual.z) || dx * dx + dy * dy + dz * dz > 0.0004f)
			faults |= kHullFault_Position;
		return faults;
	}

	void ParkedHullEnsure(Actor* veh)
	{
		if (!ParkedHullsEnabled()) return;
		if (Config* obp = ProfileForForm(veh->baseForm->refID))
			if (obp->oneBody) return;	//the live hull is the parked presence
		auto it = s_parkedHull.find(veh->refID);
		if (it == s_parkedHull.end()) {
			if (!s_parkedHullSkip.count(veh->refID)
				&& !s_parkedHullRetry.count(veh->refID))
				s_parkedHullQueue.push_back(veh->refID);
			return;
		}
		if (s_parkedHullArm.count(veh->refID)) return;	//first arm still pending
		TESForm* f = LookupForm(it->second);
		if (!f || f->typeID != kFormType_TESObjectREFR) {
			s_parkedHull.erase(it);
			s_parkedHullArm.erase(veh->refID);
			s_parkedHullSynced.erase(veh->refID);
			s_parkedHullArmedBody.erase(veh->refID);
			s_parkedHullQuarantine.erase(veh->refID);
			return;
		}
		TESObjectREFR* hullRef = (TESObjectREFR*)f;
		UInt8* worldObj = nullptr;
		NiAVObject* root = nullptr;
		UInt8* body = HkResolveBody(hullRef, &worldObj, &root);
		if (!body || !worldObj) return;	//3d rebuilding, the engine delivers it again
		//a rebuilt body carries the nif's own layer, motion, group and friction, so it
		//is a hull in name only until the arm pass runs over it again
		auto armed = s_parkedHullArmedBody.find(veh->refID);
		if (armed == s_parkedHullArmedBody.end() || armed->second != body) {
			if (!AnySessionDriving(veh->refID)) {
				ParkedHullForceInert(hullRef, worldObj);
				s_parkedHullArmedBody.erase(veh->refID);
				s_parkedHullQuarantine.erase(veh->refID);
				s_parkedHullArm[veh->refID] = kParkedHullArmFrames;
				Log("parked hull %08X body rebuilt for %08X, re-arming", it->second,
					veh->refID);
			}
			return;
		}
		hkpWorldObject* hkBody = (hkpWorldObject*)body;
		bool ghosted = (hkBody->filterFlags & hkpWorldObject::kFilterFlag_NoCollision) != 0;
		bhkRigidBody* rigidWrapper = (bhkRigidBody*)worldObj;
		hkVector4 bodyPosition;
		rigidWrapper->GetPosition(&bodyPosition);
		bool stashed = bodyPosition.z * kGameUnitsPerHavok
			<= hullRef->position.z - kHullStashDrop * 0.5f;
		auto sy = s_parkedHullSynced.find(veh->refID);
		const NiVector3& datum = sy != s_parkedHullSynced.end() ? sy->second : hullRef->position;
		float dx = veh->position.x - datum.x;
		float dy = veh->position.y - datum.y;
		float dz = veh->position.z - datum.z;
		bool moved = dx * dx + dy * dy + dz * dz > 0.25f;
		if (!ghosted && !stashed && !moved) {
			DisableParkedActorEnvelope(veh);
			return;
		}
		ParkedHullForceInert(hullRef, worldObj);
		s_parkedHullArmedBody.erase(veh->refID);
		s_parkedHullQuarantine.erase(veh->refID);
		s_parkedHullArm[veh->refID] = kParkedHullArmFrames;
	}

	//proxy refs accumulate across saves and loads: every spawn, adoption and crash can
	//leave an armed solid box the map no longer owns. the reconciler walks the loaded
	//cells and deletes every proxy-form ref that is not the owned hull of some vehicle
	//and not a session's live driving body, and every aircraft gear block no live slot placed
	void ParkedHullReconcile()
	{
		std::set<UInt32> proxyForms, gearForms;
		for (auto& entry : VehicleProfiles::Entries()) {
			if (entry.cfg.gearCollisionLow) gearForms.insert(ProfileFormID(entry.cfg, entry.formID, entry.cfg.gearCollisionLow));
			//a onebody profile's proxy form is the persistent car itself, owned by
			//the OneBody registry, never this module's litter
			if (entry.cfg.oneBody) continue;
			if (entry.cfg.proxyLow) proxyForms.insert(ProfileFormID(entry.cfg, entry.formID, entry.cfg.proxyLow));
			if (entry.cfg.parkedProxyLow) proxyForms.insert(ProfileFormID(entry.cfg, entry.formID, entry.cfg.parkedProxyLow));
		}
		if (proxyForms.empty() && gearForms.empty()) return;
		std::set<UInt32> owned;
		for (auto& kv : s_parkedHull) owned.insert(kv.second);
		if (s_playerSession.hkProxyID) owned.insert(s_playerSession.hkProxyID);
		if (s_playerSession.hkFollowID) owned.insert(s_playerSession.hkFollowID);
		for (UInt32 i = 0; i < kMaxAiSessions; i++) {
			if (s_aiSessions[i].hkProxyID) owned.insert(s_aiSessions[i].hkProxyID);
			if (s_aiSessions[i].hkFollowID) owned.insert(s_aiSessions[i].hkFollowID);
		}
		PlayerCharacter* pc = PlayerCharacter::GetSingleton();
		TESObjectCELL* base = pc ? pc->parentCell : nullptr;
		if (!base) return;
		TESObjectCELL* cells[26] = { base };
		UInt32 cellCount = 1;
		UInt8* tes = *(UInt8**)kAddr_TESPtr;
		GridCellArray* grid = tes ? *(GridCellArray**)(tes + 0x08) : nullptr;
		if (!base->IsInterior() && grid && grid->gridCells) {
			UInt32 n = grid->gridSize * grid->gridSize;
			for (UInt32 g = 0; g < n && cellCount < 26; g++)
				if (grid->gridCells[g] && grid->gridCells[g] != base)
					cells[cellCount++] = grid->gridCells[g];
		}
		struct OrphanProxy { UInt32 refID; UInt32 baseID; };
		std::vector<OrphanProxy> orphans;
		for (UInt32 ci = 0; ci < cellCount; ci++) {
			cells[ci]->RefLockEnter();
			for (auto it = cells[ci]->objectList.Begin(); (bool)it; ++it) {
				TESObjectREFR* r = it.Get();
				if (!r || !r->baseForm || (r->flags & 0x20)) continue;
				if (gearForms.count(r->baseForm->refID)) {
					if (!PlaneGearCollision::Owns(r->refID)) orphans.push_back({r->refID, r->baseForm->refID});
					continue;
				}
				if (!proxyForms.count(r->baseForm->refID)) continue;
				if (owned.count(r->refID)) continue;
				orphans.push_back({ r->refID, r->baseForm->refID });
			}
			cells[ci]->RefLockLeave();
		}
		for (const OrphanProxy& orphan : orphans) {
			TESForm* form = LookupForm(orphan.refID);
			if (!form || form->typeID != kFormType_TESObjectREFR) continue;
			TESObjectREFR* ref = (TESObjectREFR*)form;
			if (!ref->baseForm || ref->baseForm->refID != orphan.baseID
				|| owned.count(orphan.refID) || PlaneGearCollision::Owns(orphan.refID)) continue;
			DeleteTemporaryReference(ref);
			Log("parked: orphan proxy %08X (form %06X) permanently deleted",
				orphan.refID, orphan.baseID & 0xFFFFFF);
		}
	}

	void ParkedHullDropAll()
	{
		while (!s_parkedHull.empty())
			ParkedHullDrop(s_parkedHull.begin()->first);
		s_parkedHullQueue.clear();
		s_parkedHullSkip.clear();
		s_parkedHullArm.clear();
		s_parkedHullSynced.clear();
		s_parkedHullArmedBody.clear();
		s_parkedHullQuarantine.clear();
		s_parkedHullRetry.clear();
	}

	void ParkedHullDrainQueue()
	{
		if (!ParkedHullsEnabled()) {
			s_parkedHullQueue.clear();
			if (!s_parkedHull.empty()) {
				Log("parked hull: bParkedHull is off globally, dropping %u placed hulls",
					(UInt32)s_parkedHull.size());
				ParkedHullDropAll();
			}
			return;
		}
		for (auto it = s_parkedHullRetry.begin(); it != s_parkedHullRetry.end(); )
			if (--it->second == 0) it = s_parkedHullRetry.erase(it); else ++it;
		if (s_parkedHullQueue.empty()) return;
		std::vector<UInt32> pending;
		pending.swap(s_parkedHullQueue);
		std::sort(pending.begin(), pending.end());
		pending.erase(std::unique(pending.begin(), pending.end()), pending.end());
		for (UInt32 refID : pending) {
			if (s_parkedHull.count(refID) || s_parkedHullSkip.count(refID)
				|| s_parkedHullRetry.count(refID)) continue;
			TESForm* f = LookupForm(refID);
			if (!f || !f->IsActor()) continue;
			HullSpawnResult r = ParkedHullSpawn((Actor*)f);
			if (r == kHull_Never) s_parkedHullSkip.insert(refID);
			else if (r == kHull_Retry) s_parkedHullRetry[refID] = 300;	//~5s of frames
		}
	}

	static HullSpawnResult ParkedHullSpawn(Actor* veh)
	{
		if (!veh || !ParkedHullsEnabled() || s_parkedHull.count(veh->refID))
			return kHull_Never;
		const ParkedPose* pose = FindParkedPose(veh);
		if (!pose) {
			Log("parked hull: %08X has no pose yet, retrying", veh->refID);
			return kHull_Retry;
		}
		bool fromProxy = pose->fromProxy;
		Config* profile = ProfileForForm(veh->baseForm ? veh->baseForm->refID : 0);
		if (!profile || !profile->parkedHull
			|| (!profile->parkedProxyLow && !profile->proxyLow)) {
			Log("parked hull: %08X profile has no hull (base %06X)", veh->refID,
				veh->baseForm ? veh->baseForm->refID & 0xFFFFFF : 0);
			return kHull_Never;
		}
		UInt32 proxyLow = profile->parkedProxyLow ? profile->parkedProxyLow : profile->proxyLow;
		TESForm* proxy = LookupForm(SiblingFormID(veh, proxyLow));
		if (!proxy) {
			Log("parked hull: %08X proxy form %06X not found", veh->refID, proxyLow);
			return kHull_Never;
		}
		TESObjectREFR* ref = ((TESObjectREFR*(__cdecl*)(TESObjectREFR*, TESForm*,
			UInt32, UInt32, UInt32, float))kAddr_PlaceAtMe)(veh, proxy, 1, 0, 0, 0);
		if (!ref) {
			Log("parked hull: %08X placeatme failed, retrying", veh->refID);
			return kHull_Retry;
		}
		//hull is x forward, the actor convention is y forward
		ref->rotation.z = veh->rotation.z - 1.57079633f;
		s_parkedHull[veh->refID] = ref->refID;
		//the 3D is not loaded in the frame the ref is placed, so the rigid body cannot
		//be resolved yet. the driving path has the same problem and polls for it in
		//HkFramePrep, so arm the same wait here
		s_parkedHullArm[veh->refID] = kParkedHullArmFrames;
		Log("parked hull %08X placed for %08X form %06X at %.1f/%.1f/%.1f, pose %u",
			ref->refID, veh->refID, proxyLow, ref->position.x, ref->position.y, ref->position.z,
			fromProxy ? 1 : 0);
		return kHull_Spawned;
	}

	void ParkedHullArmPending()
	{
		if (!ParkedHullsEnabled()) return;
		for (auto it = s_parkedHullArm.begin(); it != s_parkedHullArm.end(); ) {
			UInt32 vehID = it->first;
			auto hull = s_parkedHull.find(vehID);
			if (hull == s_parkedHull.end()) { it = s_parkedHullArm.erase(it); continue; }
			TESForm* vf = LookupForm(vehID);
			Actor* veh = vf && vf->IsActor() ? (Actor*)vf : nullptr;
			if (!veh) {
				UInt32 hullID = hull->second;
				it = s_parkedHullArm.erase(it);
				ParkedHullDrop(vehID);
				Log("parked hull %08X lost its vehicle %08X, dropped", hullID, vehID);
				continue;
			}
			if (AnySessionDriving(vehID)) { ++it; continue; }
			TESForm* f = LookupForm(hull->second);
			UInt8* worldObj = nullptr;
			NiAVObject* root = nullptr;
			UInt8* body = (f && f->typeID == kFormType_TESObjectREFR)
				? HkResolveBody((TESObjectREFR*)f, &worldObj, &root) : nullptr;
			if (!body || !worldObj || !root) {
				//the engine builds the placed ref's 3d on its own schedule, dropping and
				//re-placing restarts that queue from zero, so wait on the same ref
				if (it->second > 0 && --it->second == 0)
					Log("parked hull %08X body still loading for %08X, waiting",
						hull->second, vehID);
				++it;
				continue;
			}
			TESObjectREFR* hullRef = (TESObjectREFR*)f;
			if (!ParkedHullForceInert(hullRef, worldObj)) {
				Log("parked hull %08X could not be made inert for %08X, dropping",
					hull->second, vehID);
				it = s_parkedHullArm.erase(it);
				ParkedHullDrop(vehID);
				s_parkedHullRetry[vehID] = 300;
				continue;
			}
			const ParkedPose* pose = nullptr;
			bool vehicleReady = GetVehicleNode(veh)
				&& LookupParkedPose(veh, &pose) == kParkedPose_Held;
			if (!vehicleReady) {
				s_parkedHullQuarantine[vehID].stableFrames = 0;
				++it;
				continue;
			}
			float alignX = veh->position.x - hullRef->position.x;
			float alignY = veh->position.y - hullRef->position.y;
			float alignZ = veh->position.z - hullRef->position.z;
			float alignSq = alignX * alignX + alignY * alignY + alignZ * alignZ;
			bool wrongCell = hullRef->parentCell != veh->parentCell;
			ParkedHullQuarantine& quarantine = s_parkedHullQuarantine[vehID];
			if ((alignSq > kHullReferenceTolerance * kHullReferenceTolerance || wrongCell)
				&& !quarantine.reported) {
				quarantine.reported = true;
				Log("parked hull %08X quarantined for %08X, stale ref align %.2f/%.2f/%.2f cell %08X/%08X",
					hull->second, vehID, alignX, alignY, alignZ,
					hullRef->parentCell ? hullRef->parentCell->refID : 0,
					veh->parentCell ? veh->parentCell->refID : 0);
			}
			if (!ParkedHullVehicleStable(vehID, veh->position, veh->rotation.z)) {
				++it;
				continue;
			}
			if (alignSq > kHullReferenceTolerance * kHullReferenceTolerance || wrongCell) {
				if (quarantine.syncAttempts >= 3) {
					if (!quarantine.verifyReported) {
						quarantine.verifyReported = true;
						Log("parked hull %08X remains inert for %08X, reference sync exhausted",
							hull->second, vehID);
					}
					++it;
					continue;
				}
				UInt32 attempt = ++quarantine.syncAttempts;
				MoveToRef(hullRef, veh, 0, 0, 0);
				TESForm* refreshed = LookupForm(hull->second);
				TESObjectREFR* moved = refreshed && refreshed->typeID == kFormType_TESObjectREFR
					? (TESObjectREFR*)refreshed : nullptr;
				if (moved) SetAngleZ(moved, 0, 0, pose->refYaw - 1.57079633f);
				UInt8* inertWorld = nullptr;
				NiAVObject* inertRoot = nullptr;
				UInt8* inertBody = moved
					? HkResolveBody(moved, &inertWorld, &inertRoot) : nullptr;
				if (inertBody && inertWorld)
					ParkedHullForceInert(moved, inertWorld);
				float postX = moved ? veh->position.x - moved->position.x : 0;
				float postY = moved ? veh->position.y - moved->position.y : 0;
				float postZ = moved ? veh->position.z - moved->position.z : 0;
				bool synced = moved && moved->parentCell == veh->parentCell
					&& postX * postX + postY * postY + postZ * postZ
					<= kHullReferenceTolerance * kHullReferenceTolerance;
				quarantine.stableFrames = 0;
				s_parkedHullSynced.erase(vehID);
				s_parkedHullArmedBody.erase(vehID);
				Log("parked hull %08X reference sync for %08X attempt %u result %d align %.2f/%.2f/%.2f",
					hull->second, vehID, attempt, synced ? 1 : 0, postX, postY, postZ);
				++it;
				continue;
			}

			bhkRigidBody* rigidWrapper = (bhkRigidBody*)worldObj;
			hkVector4 zero(0, 0, 0, 0);
			((hkpRigidBody*)body)->motion.SetLinearVelocity(&zero);
			((hkpRigidBody*)body)->motion.SetAngularVelocity(&zero);
			if (bhkNiCollisionObject* collision = root->m_collisionObject)
				collision->SetMotionType(hkpMotion::kMotionType_FixedRigid,
					rigidWrapper, true);
			body = HkResolveBody(hullRef, &worldObj, &root);
			if (!body || !worldObj || !root || !ParkedHullForceInert(hullRef, worldObj)) {
				++it;
				continue;
			}
			rigidWrapper = (bhkRigidBody*)worldObj;
			//a body the loader never added to a world collides with nothing no matter
			//what is written on it, the driven path's restore-dynamic call is the
			//proven way in, then it gets pinned fixed again
			if (!((hkpWorldObject*)body)->pWorld) {
				bool added = ((bool(__thiscall*)(UInt8*, UInt32))
					(*(UInt32**)worldObj)[0xE4 / 4])(worldObj, 3);
				body = HkResolveBody(hullRef, &worldObj, &root);
				if (!body || !worldObj || !root || !ParkedHullForceInert(hullRef, worldObj)) {
					Log("parked hull %08X world add %d left no inert body for %08X",
						hull->second, added ? 1 : 0, vehID);
					++it;
					continue;
				}
				rigidWrapper = (bhkRigidBody*)worldObj;
				if (bhkNiCollisionObject* collision = root->m_collisionObject)
					collision->SetMotionType(hkpMotion::kMotionType_FixedRigid,
						rigidWrapper, true);
				body = HkResolveBody(hullRef, &worldObj, &root);
				if (!body || !worldObj || !ParkedHullForceInert(hullRef, worldObj)) {
					++it;
					continue;
				}
				rigidWrapper = (bhkRigidBody*)worldObj;
				Log("parked hull %08X world add %d -> world %p", hull->second,
					added ? 1 : 0, ((hkpWorldObject*)body)->pWorld);
			}
			UInt32 fi = 0;
			((UInt32*(__thiscall*)(Actor*, UInt32*))kAddr_GetActorFilterInfo)(veh, &fi);
			UInt16 group = (UInt16)(fi >> 16);
			hkpWorldObject* hkBody = (hkpWorldObject*)body;
			hkBody->layerType = 3;
			hkBody->group = group;
			hkBody->filterFlags |= hkpWorldObject::kFilterFlag_NoCollision;
			hkBody->filterFlags &= ~hkpWorldObject::kFilterFlag_Linked;
			//near-ice like the driven hull: a passing car glides along the box instead
			//of grinding to a crawl on authored container friction, rams still land
			((hkpRigidBody*)body)->friction = 0.1f;
			((bhkWorldObject*)worldObj)->UpdateCollisionFilter();
			((hkpRigidBody*)body)->motion.SetLinearVelocity(&zero);
			((hkpRigidBody*)body)->motion.SetAngularVelocity(&zero);
			hkVector4 position;
			rigidWrapper->GetPosition(&position);
			if (position.z * kGameUnitsPerHavok
				<= hullRef->position.z - kHullStashDrop * 0.5f)
				position.z += kHullStashDrop / kGameUnitsPerHavok;
			position.x += alignX / kGameUnitsPerHavok;
			position.y += alignY / kGameUnitsPerHavok;
			position.z += alignZ / kGameUnitsPerHavok;
			hkQuaternion rotation = pose->bodyRotation;
			UInt8* configuredBody = body;
			rigidWrapper->SetPositionAndRotation(&position, &rotation);
			body = HkResolveBody(hullRef, &worldObj, &root);
			UInt32 faults = body == configuredBody
				? ParkedHullFaults(body, worldObj, group, position, false)
				: kHullFault_World;
			if (faults) {
				if (body && worldObj) ParkedHullForceInert(hullRef, worldObj);
				if (!quarantine.verifyReported) {
					quarantine.verifyReported = true;
					Log("parked hull %08X inert verification failed for %08X faults %02X",
						hull->second, vehID, faults);
				}
				++it;
				continue;
			}
			hkBody = (hkpWorldObject*)body;
			hkBody->filterFlags &= ~hkpWorldObject::kFilterFlag_NoCollision;
			((bhkWorldObject*)worldObj)->UpdateCollisionFilter();
			body = HkResolveBody(hullRef, &worldObj, &root);
			faults = body == configuredBody
				? ParkedHullFaults(body, worldObj, group, position, true)
				: kHullFault_World;
			if (faults) {
				if (body && worldObj) ParkedHullForceInert(hullRef, worldObj);
				if (!quarantine.verifyReported) {
					quarantine.verifyReported = true;
					Log("parked hull %08X solid verification failed for %08X faults %02X",
						hull->second, vehID, faults);
				}
				++it;
				continue;
			}
			hkBody = (hkpWorldObject*)body;
			Log("parked hull %08X armed for %08X body %08X motion %u type %u layer %u filter %02X group %04X world %p align %.2f/%.2f/%.2f",
				hull->second, vehID, (UInt32)body, ((hkpRigidBody*)body)->motion.type,
				hkBody->collisionType, hkBody->layerType & 0x7F, hkBody->filterFlags,
				group, hkBody->pWorld, alignX, alignY, alignZ);
			s_parkedHullSynced[vehID] = veh->position;
			s_parkedHullArmedBody[vehID] = body;
			s_parkedHullQuarantine.erase(vehID);
			DisableParkedActorEnvelope(veh);
			it = s_parkedHullArm.erase(it);
		}
	}

	bool ResolveSupportHull(UInt32 id, const DrivingDynamics::SupportPoint*& supportHull,
		size_t& supportHullCount)
	{
		switch (id) {
			case 1:
				supportHull = kHotrodSupportHull;
				supportHullCount = sizeof(kHotrodSupportHull) / sizeof(kHotrodSupportHull[0]);
				break;
			case 2:
				supportHull = kBuggySupportHull;
				supportHullCount = sizeof(kBuggySupportHull) / sizeof(kBuggySupportHull[0]);
				break;
			case 3:
				supportHull = kBuggy736SupportHull;
				supportHullCount = sizeof(kBuggy736SupportHull) / sizeof(kBuggy736SupportHull[0]);
				break;
			case 4:
				supportHull = kCorvegaSupportHull;
				supportHullCount = sizeof(kCorvegaSupportHull) / sizeof(kCorvegaSupportHull[0]);
				break;
			case 5:
				supportHull = kTruckFlatbedSupportHull;
				supportHullCount = sizeof(kTruckFlatbedSupportHull) / sizeof(kTruckFlatbedSupportHull[0]);
				break;
			case 6:
				supportHull = kTruckArmySupportHull;
				supportHullCount = sizeof(kTruckArmySupportHull) / sizeof(kTruckArmySupportHull[0]);
				break;
			case 7:
				supportHull = kTruckFireSupportHull;
				supportHullCount = sizeof(kTruckFireSupportHull) / sizeof(kTruckFireSupportHull[0]);
				break;
			case 8:
				supportHull = kFormulaSupportHull;
				supportHullCount = sizeof(kFormulaSupportHull) / sizeof(kFormulaSupportHull[0]);
				break;
			default:
				return false;
		}
		return true;
	}

	float SupportHullReach(UInt32 id)
	{
		static UInt32 cachedId = 0;
		static float cachedReach = 0;
		if (id && id == cachedId) return cachedReach;
		const DrivingDynamics::SupportPoint* points = nullptr;
		size_t count = 0;
		if (!ResolveSupportHull(id, points, count)) return 0;
		float reach = 0;
		for (size_t i = 0; i < count; i++) {
			float r = sqrtf(points[i].forward * points[i].forward
				+ points[i].left * points[i].left + points[i].up * points[i].up);
			if (r > reach) reach = r;
		}
		cachedId = id;
		cachedReach = reach;
		return reach;
	}

	void ApplyParkedFlats(TESObjectREFR* veh, UInt8 mask, UInt8 prevMask)
	{
		UInt8* root = GetVehicleNode(veh);
		if (!root) return;
		static const char* wn[6] = { "WheelFL", "WheelFR", "WheelRL", "WheelRR", "WheelR2L", "WheelR2R" };
		TyreVisualBase& base = s_tyreVisualBase[veh->refID];
		for (int i = 0; i < 6; i++) {
			bool popped = ((mask >> i) & 1) != 0;
			bool was = ((prevMask >> i) & 1) != 0;
			if (!popped && !was) continue;	//wheels never popped are never touched
			UInt8* n = FindWheelNode(root, wn[i]);
			if (!n) continue;
			if (!(base.valid & (1 << i))) {
				base.z[i] = ((float*)(n + 0x58))[2]
					+ PuncturedTyre::CurrentDrop((NiAVObject*)n);
				base.valid |= 1 << i;
			}
			UInt8* tyre = FindTyreBone(root, wn[i]);
			NiNode* puncture = PuncturedTyre::Find((NiAVObject*)n);
			UInt32 profileID = OneBody::ProfileFormForRef(veh);
			Config* profile = veh->baseForm ? ProfileForForm(profileID ? profileID : veh->baseForm->refID) : nullptr;
			const Config& c = profile ? *profile : s_cfgGlobal;
			float radius = i < 2 ? c.wheelRadF : c.wheelRadR;
			float drop = puncture ? PuncturedTyre::Drop(puncture, popped ? 1.0f : 0)
				: TyreDeformation::StanceDrop(radius, popped ? 1.0f : 0);
			float shrink = radius > 1.0f ? 1.0f - drop / radius : 1.0f;
			if (puncture) *(float*)(n + 0x64) = 1.0f;
			else if (tyre) {
				*(float*)(n + 0x64) = 1.0f;
				((NiAVObject*)tyre)->m_transformLocal.scale = shrink;
			}
			else *(float*)(n + 0x64) = shrink;
			((float*)(n + 0x58))[2] = base.z[i] - drop;
			UpdateSceneObject(n);
			if (puncture) PuncturedTyre::ApplyParked(veh, puncture, popped ? 1.0f : 0, i);
		}
		if (!veh->IsActor() && !MotorcycleParking::Settle(veh)) OneBody::RequestParkedDatum(veh->refID);
	}

	bool ParkedPoseFinite(const ParkedPose& pose)
	{
		const float* values[] = {
			&pose.refPosition.x, &pose.refPosition.y, &pose.refPosition.z, &pose.refYaw,
			&pose.bodyRotation.x, &pose.bodyRotation.y, &pose.bodyRotation.z, &pose.bodyRotation.w,
			&pose.leanTranslation.x, &pose.leanTranslation.y, &pose.leanTranslation.z
		};
		for (const float* value : values)
			if (!HavokBody::Finite(*value)) return false;
		if (fabsf(pose.refPosition.x) > 1.0e8f || fabsf(pose.refPosition.y) > 1.0e8f
			|| fabsf(pose.refPosition.z) > 1.0e8f || fabsf(pose.refYaw) > 1000.0f
			|| fabsf(pose.leanTranslation.x) > 5000.0f
			|| fabsf(pose.leanTranslation.y) > 5000.0f
			|| fabsf(pose.leanTranslation.z) > 5000.0f)
			return false;
		const float* m = &pose.leanRotation.cr[0][0];
		for (int i = 0; i < 9; i++)
			if (!HavokBody::Finite(m[i]) || fabsf(m[i]) > 1.1f) return false;
		for (int row = 0; row < 3; row++) {
			float len = m[row * 3] * m[row * 3] + m[row * 3 + 1] * m[row * 3 + 1]
				+ m[row * 3 + 2] * m[row * 3 + 2];
			if (len < 0.8f || len > 1.2f) return false;
		}
		if (fabsf(m[0] * m[3] + m[1] * m[4] + m[2] * m[5]) > 0.2f
			|| fabsf(m[0] * m[6] + m[1] * m[7] + m[2] * m[8]) > 0.2f
			|| fabsf(m[3] * m[6] + m[4] * m[7] + m[5] * m[8]) > 0.2f)
			return false;
		float det = m[0] * (m[4] * m[8] - m[5] * m[7])
			- m[1] * (m[3] * m[8] - m[5] * m[6])
			+ m[2] * (m[3] * m[7] - m[4] * m[6]);
		if (det < 0.8f || det > 1.2f) return false;
		float qn = pose.bodyRotation.x * pose.bodyRotation.x
			+ pose.bodyRotation.y * pose.bodyRotation.y
			+ pose.bodyRotation.z * pose.bodyRotation.z
			+ pose.bodyRotation.w * pose.bodyRotation.w;
		return qn > 0.8f && qn < 1.2f;
	}

	static float ParkedYawDifference(float a, float b)
	{
		float d = fmodf(fabsf(a - b), 6.2831853f);
		return d > 3.14159265f ? 6.2831853f - d : d;
	}

	static std::map<UInt32, UInt32> s_parkedHoldFight;	//consecutive hold corrections

	//how far a command-parked vehicle may sit from its pose and still be described by it
	constexpr float kParkedPoseHoldRadiusSq = 64.0f * 64.0f;
	constexpr float kParkedPoseHoldRise = 160.0f;
	constexpr float kParkedPoseHoldYaw = 0.5f;

	ParkedPoseState LookupParkedPose(Actor* veh, const ParkedPose** outPose)
	{
		if (outPose) *outPose = nullptr;
		if (!veh) return kParkedPose_None;
		auto found = s_parkedPoses.find(veh->refID);
		if (found == s_parkedPoses.end()) return kParkedPose_None;
		const ParkedPose& pose = found->second;
		if (!ParkedPoseFinite(pose)) {
			Log("parked: dropped unusable pose for %08X", veh->refID);
			s_parkedPoses.erase(found);
			return kParkedPose_None;
		}
		if (outPose) *outPose = &found->second;
		float dx = veh->position.x - pose.refPosition.x;
		float dy = veh->position.y - pose.refPosition.y;
		if (dx * dx + dy * dy > kParkedPoseHoldRadiusSq
			|| fabsf(veh->position.z - pose.refPosition.z) > kParkedPoseHoldRise
			|| ParkedYawDifference(veh->rotation.z, pose.refYaw) > kParkedPoseHoldYaw)
			return kParkedPose_Displaced;
		return kParkedPose_Held;
	}

	const ParkedPose* FindParkedPose(Actor* veh)
	{
		const ParkedPose* pose = nullptr;
		return LookupParkedPose(veh, &pose) == kParkedPose_Held ? pose : nullptr;
	}

	void ResetParkedChildPose(TESObjectREFR* veh)
	{
		UInt8* root = GetVehicleNode(veh);
		if (!root) return;
		Config* profile = ProfileForVehicle(veh);
		if (profile ? profile->nodeWheels : s_cfg.nodeWheels)
			NodeLean(root, 0, 0, 0);
	}

	void ResetParkedPoseChannels(TESObjectREFR* veh)
	{
		ResetParkedChildPose(veh);
		UInt8* root = GetVehicleNode(veh);
		if (!root) return;
		if (UInt8* node = ((UInt8*(__cdecl*)(UInt8*, const char*))kAddr_GetObjectByName)(root, "##DrvLean")) {
			NiAVObject* lean = (NiAVObject*)node;
			memset(&lean->m_transformLocal.rotate, 0, sizeof(lean->m_transformLocal.rotate));
			lean->m_transformLocal.rotate.cr[0][0] = 1.0f;
			lean->m_transformLocal.rotate.cr[1][1] = 1.0f;
			lean->m_transformLocal.rotate.cr[2][2] = 1.0f;
			lean->m_transformLocal.translate = { 0, 0, 0 };
			UpdateSceneObject(node);
		}
	}

	bool ApplyLeanMatrix(Actor* veh, const float* rotation, float zOff)
	{
		UInt8* root = GetVehicleNode(veh);
		if (!root) return false;
		UInt8* node = SpliceNode(root, "Bip01", "##DrvLean");
		if (!node) return false;
		UInt8** kids = *(UInt8***)(node + 0xA0);
		UInt8* chassis = kids ? kids[0] : nullptr;
		if (!chassis) return false;
		NiAVObject* lean = (NiAVObject*)node;
		memcpy(&lean->m_transformLocal.rotate.cr[0][0], rotation, sizeof(float) * 9);
		const NiVector3& q = ((NiAVObject*)chassis)->m_transformLocal.translate;
		NiVector3& t = lean->m_transformLocal.translate;
		t.x = q.x - (rotation[0] * q.x + rotation[1] * q.y + rotation[2] * q.z);
		t.y = q.y - (rotation[3] * q.x + rotation[4] * q.y + rotation[5] * q.z);
		t.z = q.z - (rotation[6] * q.x + rotation[7] * q.y + rotation[8] * q.z) + zOff;
		UpdateSceneObject(node);
		return true;
	}

	static bool ApplyReferencePose(Actor* veh)
	{
		UInt8* root = GetVehicleNode(veh);
		if (!root) return false;
		float full[9];
		((void(__thiscall*)(float*, float, float, float))kAddr_MatrixFromEuler)(
			full, veh->rotation.x, veh->rotation.y, veh->rotation.z);
		const float* actor = &((NiAVObject*)root)->m_transformWorld.rotate.cr[0][0];
		float lean[9];
		for (int r = 0; r < 3; r++)
			for (int c = 0; c < 3; c++)
				lean[r * 3 + c] = actor[r] * full[c]
					+ actor[3 + r] * full[3 + c] + actor[6 + r] * full[6 + c];
		return ApplyLeanMatrix(veh, lean, 0);
	}

	bool ApplyParkedPose(Actor* veh, const ParkedPose& pose)
	{
		if (!ParkedPoseFinite(pose)) return false;
		ResetParkedPoseChannels(veh);
		UInt8* root = GetVehicleNode(veh);
		if (!root) return false;
		UInt8* node = SpliceNode(root, "Bip01", "##DrvLean");
		if (!node) return false;
		NiAVObject* lean = (NiAVObject*)node;
		lean->m_transformLocal.rotate = pose.leanRotation;
		lean->m_transformLocal.translate = pose.leanTranslation;
		UpdateSceneObject(node);
		return true;
	}

	bool CaptureParkedPose(Actor* veh, bool fromProxy)
	{
		if (!veh) return false;
		UInt8* root = GetVehicleNode(veh);
		if (!root) return false;
		UInt8* node = SpliceNode(root, "Bip01", "##DrvLean");
		if (!node) return false;
		ParkedPose pose;
		pose.refPosition = veh->position;
		pose.refYaw = veh->rotation.z;
		NiAVObject* lean = (NiAVObject*)node;
		pose.leanRotation = lean->m_transformLocal.rotate;
		pose.leanTranslation = lean->m_transformLocal.translate;
		UInt8* worldObj = nullptr;
		NiAVObject* bodyRoot = nullptr;
		if (fromProxy && HkResolveBodyByID(s_hkProxyID, &worldObj, &bodyRoot)) {
			((bhkRigidBody*)worldObj)->GetRotation(&pose.bodyRotation);
			pose.fromProxy = true;
		}
		else {
			float bodyMatrix[9];
			HavokBody::BodyMatrixFromLean(
				&((NiAVObject*)root)->m_transformWorld.rotate.cr[0][0],
				&pose.leanRotation.cr[0][0], bodyMatrix);
			HavokBody::Rotation rotation = HavokBody::RotationFromMatrix(bodyMatrix);
			pose.bodyRotation = hkQuaternion(rotation.x, rotation.y, rotation.z, rotation.w);
			pose.fromProxy = false;
		}
		if (!ParkedPoseFinite(pose)) return false;
		s_parkedPoses[veh->refID] = pose;
		s_parkedHoldFight.erase(veh->refID);	//new pose, new incident
		return true;
	}

	bool ParkedConform(Actor* veh)
	{
		Config* pp = ProfileForForm(veh->baseForm->refID);
		const Config& c = pp ? *pp : s_cfgGlobal;
		float front = EffectiveDynamicsFrontDistance(c);
		float rear = EffectiveDynamicsRearDistance(c);
		float halfTrack = c.bicycle ? 0 : EffectiveDynamicsHalfTrack(c);
		float wheelbase = front + rear, track = halfTrack * 2.0f;
		UInt32 fi = 0;
		((UInt32*(__thiscall*)(Actor*, UInt32*))kAddr_GetActorFilterInfo)(veh, &fi);
		fi = (fi & 0xFFFF0000) | 37;
		PlayerCharacter* pc = PlayerCharacter::GetSingleton();
		float sh = sinf(veh->rotation.z), ch = cosf(veh->rotation.z);
		float px = veh->position.x, py = veh->position.y, pz = veh->position.z;
		float zFL, zFR, zRL, zRR;
		bool rearLeft = c.tandemRear
			? ProbeTandemSideGround(veh, pc, c,
				sh, ch, pz, fi, -halfTrack, &zRL)
			: ProbeGround(px - sh * rear - ch * halfTrack, py - ch * rear + sh * halfTrack,
				pz, fi, &zRL, nullptr, nullptr, veh, pc);
		bool rearRight = c.tandemRear
			? ProbeTandemSideGround(veh, pc, c,
				sh, ch, pz, fi, halfTrack, &zRR)
			: ProbeGround(px - sh * rear + ch * halfTrack, py - ch * rear - sh * halfTrack,
				pz, fi, &zRR, nullptr, nullptr, veh, pc);
		if (!ProbeGround(px + sh * front - ch * halfTrack, py + ch * front + sh * halfTrack,
			pz, fi, &zFL, nullptr, nullptr, veh, pc)
			|| !ProbeGround(px + sh * front + ch * halfTrack, py + ch * front - sh * halfTrack,
				pz, fi, &zFR, nullptr, nullptr, veh, pc)
			|| !rearLeft || !rearRight)
			return false;
		//a flat corner rides a smaller wheel, the body solves as if the ground sat lower there
		auto flats = s_tyreStateMap.find(veh->refID);
		if (s_cfgGlobal.tyrePop && flats != s_tyreStateMap.end()) {
			UInt8 mask = flats->second;
			float frontDrop = TyreDeformation::StanceDrop(c.wheelRadF, 1);
			float rearDrop = TyreDeformation::StanceDrop(c.wheelRadR, 1);
			if (mask & 1) zFL -= frontDrop;
			if (mask & 2) zFR -= frontDrop;
			if (c.tandemRear) {
				//two tyres per rear corner, each flat drops the bogie half way
				zRL -= 0.5f * rearDrop * (((mask >> 2) & 1) + ((mask >> 4) & 1));
				zRR -= 0.5f * rearDrop * (((mask >> 3) & 1) + ((mask >> 5) & 1));
			}
			else {
				if (mask & 4) zRL -= rearDrop;
				if (mask & 8) zRR -= rearDrop;
			}
		}
		float tp = atanf(((zFL + zFR) - (zRL + zRR)) * 0.5f / wheelbase);
		float tr = c.bicycle ? 0 : -atanf(((zFR + zRR) - (zFL + zRL)) * 0.5f / track);
		if (tp > 0.45f) tp = 0.45f; else if (tp < -0.45f) tp = -0.45f;
		if (tr > 0.45f) tr = 0.45f; else if (tr < -0.45f) tr = -0.45f;
		float gc[4] = { zFL, zFR, zRL, zRR };
		ApplyChassisLeanImpl(veh, tp, tr, 0);
		float hov = RestHover(veh, c, gc);
		float drop = hov > -900.0f ? hov : (pp ? pp->rigDrop : 0);
		if (drop < -20.0f) drop = -20.0f; else if (drop > 45.0f) drop = 45.0f;
		ApplyChassisLeanImpl(veh, tp, tr, -drop);
		Log("parked: conformed %08X on rotated wheels hover %.2f drop %.2f",
			veh->refID, hov, drop);
		return true;
	}

	//the ref z that puts this vehicle's wheels on the ground under it. the same four
	//corners ParkedConform probes, resolved to a datum instead of a lean
	bool ParkedSupportDatum(Actor* veh, float* outDatum, float* outCorners)
	{
		if (!veh || !veh->baseForm) return false;
		Config* pp = ProfileForForm(veh->baseForm->refID);
		const Config& c = pp ? *pp : s_cfgGlobal;
		float front = EffectiveDynamicsFrontDistance(c);
		float rear = EffectiveDynamicsRearDistance(c);
		float halfTrack = c.bicycle ? 0
			: EffectiveDynamicsHalfTrack(c);
		UInt32 fi = 0;
		((UInt32*(__thiscall*)(Actor*, UInt32*))kAddr_GetActorFilterInfo)(veh, &fi);
		fi = (fi & 0xFFFF0000) | 37;
		PlayerCharacter* pc = PlayerCharacter::GetSingleton();
		float sh = sinf(veh->rotation.z), ch = cosf(veh->rotation.z);
		float px = veh->position.x, py = veh->position.y, pz = veh->position.z + 150.0f;
		float zFL, zFR, zRL, zRR;
		if (!ProbeGround(px + sh * front - ch * halfTrack, py + ch * front + sh * halfTrack,
				pz, fi, &zFL, nullptr, nullptr, veh, pc)
			|| !ProbeGround(px + sh * front + ch * halfTrack, py + ch * front - sh * halfTrack,
				pz, fi, &zFR, nullptr, nullptr, veh, pc)
			|| !ProbeGround(px - sh * rear - ch * halfTrack, py - ch * rear + sh * halfTrack,
				pz, fi, &zRL, nullptr, nullptr, veh, pc)
			|| !ProbeGround(px - sh * rear + ch * halfTrack, py - ch * rear - sh * halfTrack,
				pz, fi, &zRR, nullptr, nullptr, veh, pc))
			return false;
		if (outCorners) {
			outCorners[0] = zFL; outCorners[1] = zFR;
			outCorners[2] = zRL; outCorners[3] = zRR;
			outCorners[4] = front; outCorners[5] = rear;
		}
		return VehicleBailout::SupportPlaneDatum(zFL, zFR, zRL, zRR, front, rear, *outDatum);
	}

	void PrepareFreshParkedPose(Actor* veh)
	{
		ResetParkedPoseChannels(veh);
		if ((veh->refID & 0xFF000000) == 0xFF000000) {
			if (fabsf(veh->rotation.x) > 0.001f || fabsf(veh->rotation.y) > 0.001f) {
				Log("parked: discarded inherited temporary tilt for %08X", veh->refID);
				SetAngleZ(veh, 0, 0, veh->rotation.z);
			}
			ParkedConform(veh);
			return;
		}
		if ((fabsf(veh->rotation.x) > 0.001f || fabsf(veh->rotation.y) > 0.001f)
			&& ApplyReferencePose(veh))
			return;
		ParkedConform(veh);
	}

	//held vehicles, read by the move hook on whichever thread the engine services the
	//actor, written on the main thread only
	static volatile UInt32 s_frozenVehicles[64];
	static UInt8* s_frozenRoots[64];	//main thread, pose re-applied when the 3d rebuilds

	bool ParkedFrozenContains(UInt32 refID)
	{
		if (!refID) return false;
		for (int i = 0; i < 64; i++)
			if (s_frozenVehicles[i] == refID) return true;
		return false;
	}

	//the ref only owns a vehicle's position while it is held. without this the engine
	//overwrites the ref from the character proxy's phantom every frame, which is why a
	//zeroed move delta never held a parked car still
	static void ParkedRefOwnsPosition(UInt32 refID, bool owns)
	{
		TESForm* f = LookupForm(refID);
		if (!f || !f->IsActor()) return;
		((void(__thiscall*)(Actor*, char))kAddr_SetProxyFollowsRef)((Actor*)f, owns ? 1 : 0);
	}

	//xnvse has no linked native setter here. jip's command writes proxy+0x10, while
	//controller Move mirrors that value through cc+0x4F0 in the current frame
	void SetWalkerVelocity(Actor* veh, float x, float y, float z)
	{
		bhkCharacterController* cc = (bhkCharacterController*)GetCharCtrl(veh);
		if (!cc) return;
		cc->velocity = { x, y, z, 0 };
		if (hkpCharacterProxy* proxy = (hkpCharacterProxy*)cc->refObject)
			proxy->velocity = { x, y, z, 0 };
	}

	void ClearWalkerVelocity(Actor* veh)
	{
		SetWalkerVelocity(veh, 0, 0, 0);
	}

	static void ParkedFrozenAdd(UInt32 refID, UInt8* root)
	{
		if (!refID) return;
		ParkedRefOwnsPosition(refID, true);
		//once, on the transition. clearing it every step instead made the controller
		//solve against a velocity that kept vanishing under it
		if (TESForm* f = LookupForm(refID))
			if (f->IsActor()) ClearWalkerVelocity((Actor*)f);
		for (int i = 0; i < 64; i++)
			if (s_frozenVehicles[i] == refID) { s_frozenRoots[i] = root; return; }
		for (int i = 0; i < 64; i++)
			if (!s_frozenVehicles[i]) { s_frozenRoots[i] = root; s_frozenVehicles[i] = refID; return; }
	}

	void ParkedFrozenRemove(UInt32 refID)
	{
		ParkedRefOwnsPosition(refID, false);
		for (int i = 0; i < 64; i++)
			if (s_frozenVehicles[i] == refID) { s_frozenVehicles[i] = 0; s_frozenRoots[i] = nullptr; }
	}

	void MarkParkedFrozen(Actor* veh)
	{
		if (!veh) return;
		ParkedMotionState state;
		state.root = GetVehicleNode(veh);
		state.lastPosition = veh->position;
		state.frozen = true;
		state.poseBound = FindParkedPose(veh) != nullptr;
		s_parkedMotion[veh->refID] = state;
		ParkedFrozenAdd(veh->refID, state.root);
	}

	//past this the move is a lifecycle relocation, not a shove: one exterior cell is
	//4096 units across and no observed physics accident has come close
	constexpr float kParkedRelocateRadiusSq = 4096.0f * 4096.0f;
	constexpr float kParkedRelocateRise = 1024.0f;

	bool ParkedPoseBeyondEnvelope(const NiVector3& position, const ParkedPose& pose)
	{
		float dx = position.x - pose.refPosition.x;
		float dy = position.y - pose.refPosition.y;
		return dx * dx + dy * dy > kParkedRelocateRadiusSq
			|| fabsf(position.z - pose.refPosition.z) > kParkedRelocateRise;
	}
	//the budget is spent in wall clock, not in visits: the load sweep parks every vehicle
	//every frame, which would burn twenty visits in twenty frames
	constexpr UInt32 kParkedRestoreAttempts = 20;
	constexpr UInt32 kParkedRestoreSpacing = 30;	//frames between attempts that cost budget
	struct ParkedRestoreBudget { UInt32 spent; UInt32 lastFrame; };
	static std::map<UInt32, ParkedRestoreBudget> s_parkedRestoreAttempt;

	enum ParkedRestoreResult { kParkedRestore_Restored, kParkedRestore_Blocked,
		kParkedRestore_Adopted };

	void ResetParkedPoseRecovery() { s_parkedRestoreAttempt.clear(); }

	//distance from a commanded pose is evidence of failure, not of intent. the vehicle
	//goes back where it was told to stand, and only an obstruction that outlasts the
	//budget converts the displacement into the new parking spot
	static ParkedRestoreResult RestoreDisplacedPose(Actor* veh, ParkedPose pose)
	{
		float dx = veh->position.x - pose.refPosition.x;
		float dy = veh->position.y - pose.refPosition.y;
		float dz = veh->position.z - pose.refPosition.z;
		float flat = sqrtf(dx * dx + dy * dy);
		auto adopt = [&](const char* why) {
			s_parkedPoses.erase(veh->refID);
			s_parkedRestoreAttempt.erase(veh->refID);
			Log("parked: adopted the displacement of %08X, %s (moved %.1f/%.1f/%.1f, %.1f flat)",
				veh->refID, why, dx, dy, dz, flat);
			return kParkedRestore_Adopted;
		};
		if (ParkedPoseBeyondEnvelope(veh->position, pose))
			return adopt("it left the parked envelope");
		ParkedRestoreBudget& budget = s_parkedRestoreAttempt[veh->refID];
		UInt32 frame = DrivablesFrame();
		if (budget.lastFrame && frame - budget.lastFrame < kParkedRestoreSpacing)
			return kParkedRestore_Blocked;
		budget.lastFrame = frame;
		UInt32 attempt = ++budget.spent;
		if (attempt > kParkedRestoreAttempts)
			return adopt("its pose could not be reclaimed");
		//the hull is the prime suspect for the shove and stands in the destination either
		//way, so it goes inert before the actor moves
		ParkedHullGhost(veh->refID);
		Config* profile = ProfileForForm(veh->baseForm ? veh->baseForm->refID : 0);
		const Config& c = profile ? *profile : s_cfgGlobal;
		float front = EffectiveDynamicsFrontDistance(c);
		float rear = EffectiveDynamicsRearDistance(c);
		if (c.tandemRear && -c.probeRear2X > rear) rear = -c.probeRear2X;
		float halfTrack = c.dynamicsHalfTrack > 35.0f ? c.dynamicsHalfTrack : 35.0f;
		UInt32 fi = 0;
		((UInt32*(__thiscall*)(Actor*, UInt32*))kAddr_GetActorFilterInfo)(veh, &fi);
		//line of sight in the vehicle's own group. bhkCollisionFilter::IsCollisionEnabled
		//rejects same-group unlinked pairs, so the car and its own hull are transparent
		fi = (fi & 0xFFFF0000) | 37;
		if (!RecoveryBodyClear(pose.refPosition.x, pose.refPosition.y, pose.refPosition.z,
				pose.refYaw, front, rear, halfTrack, c, fi, 0)) {
			Log("parked: %08X displaced %.1f flat from its pose, destination blocked, attempt %u/%u",
				veh->refID, flat, attempt, kParkedRestoreAttempts);
			return kParkedRestore_Blocked;
		}
		TeleportActor(veh, pose.refPosition);
		SetAngleZ(veh, 0, 0, pose.refYaw);
		ClearWalkerVelocity(veh);
		ResetFallTime(veh, GetCharCtrl(veh));
		Log("parked: %08X displaced %.1f/%.1f/%.1f from its pose, restored on attempt %u",
			veh->refID, dx, dy, dz, attempt);
		return kParkedRestore_Restored;
	}

	//parking is a command: snap to the ground, capture the pose from the transform we
	//imposed, hold the vehicle still, build the hull. idempotent per scan visit.
	void ParkVehicle(Actor* veh)
	{
		if (!veh || !veh->parentCell || veh->GetDead() || !veh->baseForm) return;
		if (AnySessionDriving(veh->refID)) return;
		if (IsUnoccupiedCoasting(veh->refID)) return;
		if (s_bailoutCoastPending.active && veh->refID == s_bailoutCoastPending.vehRefID) return;
		//one-body hulls park themselves, the sleeping body is the pose truth and the
		//module's freeze/restore/settle pipeline stages roots in the actor frame
		if (Config* profile = ProfileForForm(veh->baseForm->refID))
			if (profile->oneBody) return;
		UInt8* root = GetVehicleNode(veh);
		if (!root) {
			Log("parked: %08X has no scene root yet", veh->refID);
			return;
		}
		const ParkedPose* pose = nullptr;
		ParkedPoseState poseState = LookupParkedPose(veh, &pose);
		bool attempted = poseState == kParkedPose_Displaced;
		if (attempted && !s_cfgGlobal.parkedPoseRestore) {
			//the control setting: report the displacement, correct nothing, adopt nothing, so
			//whatever moves the vehicle is observed without this pass in the way
			UInt32& seen = s_parkedRestoreAttempt[veh->refID].spent;
			if (!(seen++ % 60))
				Log("parked: %08X displaced %.1f/%.1f/%.1f from its pose, restore disabled",
					veh->refID, veh->position.x - pose->refPosition.x,
					veh->position.y - pose->refPosition.y,
					veh->position.z - pose->refPosition.z);
			return;
		}
		if (attempted) {
			ParkedRestoreResult restore = RestoreDisplacedPose(veh, *pose);
			//the restore moves the actor, so nothing read before it is reused
			root = GetVehicleNode(veh);
			if (!root) return;
			poseState = LookupParkedPose(veh, &pose);
			//a restore the engine did not honour still spends a try, so the budget holds
			if (restore != kParkedRestore_Adopted && poseState != kParkedPose_Held) return;
		}
		//only a visit that found the vehicle already on its pose refunds the budget. a car
		//shoved off it again every visit would otherwise restore for ever
		else s_parkedRestoreAttempt.erase(veh->refID);
		if (CanonicalParkedEnabled()) {
			//the module owns freeze, hull policy and settle timing for its poses, and its
			//own bound path is the cheap per-visit case. the legacy tail must not run: it
			//arms hulls directly and would solidify an unverified hold
			ParkedPoseClaim(veh);
			return;
		}
		int slot = -1;
		for (int i = 0; i < 64; i++)
			if (s_frozenVehicles[i] == veh->refID) { slot = i; break; }
		if (slot >= 0 && poseState == kParkedPose_Held && s_frozenRoots[slot] == root) {
			ParkedHullEnsure(veh);
			return;
		}
		//the engine placed this vehicle, its transform is the truth. a genuinely falling one
		//gets a short grace to land, then parks anyway, held beats an eternal faller.
		//hkpSurfaceInfo 2 is supported, so anything else is off the ground
		bhkCharacterController* cc = (bhkCharacterController*)GetCharCtrl(veh);
		if (cc && cc->surfaceInfo.supportedState != 2) {
			static std::map<UInt32, UInt8> s_parkWait;
			UInt8& wait = s_parkWait[veh->refID];
			if (wait < 6) {
				wait++;
				return;
			}
			Log("parked: %08X is still off the ground, holding it anyway", veh->refID);
			wait = 0;
		}
		if (poseState == kParkedPose_Held) {
			//a captured pose restores the saved attitude on this 3d
			if (!ApplyParkedPose(veh, *pose)) {
				s_parkedPoses.erase(veh->refID);	//unusable, the next visit captures fresh
				return;
			}
			PoseShadowRecord(veh, "apply");
			Log("parked: held %08X on its pose", veh->refID);
		}
		else {
			PrepareFreshParkedPose(veh);
			PoseShadowRecord(veh, "park");
			CaptureParkedPose(veh, false);
			Log("parked: %08X held where it stands (%.1f/%.1f/%.1f)",
				veh->refID, veh->position.x, veh->position.y, veh->position.z);
		}
		FreezeAllSequences(veh);
		ClearWalkerVelocity(veh);
		ResetFallTime(veh, GetCharCtrl(veh));
		ParkedFrozenAdd(veh->refID, root);
		ParkedHullEnsure(veh);
	}


	//while a vehicle is command-parked its position is dictated, not reconciled. correcting
	//in the frame the drift happens is the difference between invisible and a car sliding
	//about for half a second until the round robin reaches it
	//a second writer that reasserts the vehicle's position every frame cannot be won
	//against, and trading its slow drift for a sixty hertz fight is the worse of the two.
	//hold briefly, then yield and say what the push looks like
	constexpr UInt32 kParkedHoldFightFrames = 8;

	void ResetParkedHoldFight() { s_parkedHoldFight.clear(); }

	bool ParkedHold(Actor* veh)
	{
		if (!s_cfgGlobal.parkedPoseRestore || !ParkedFrozenContains(veh->refID)) return false;
		const ParkedPose* pose = nullptr;
		if (LookupParkedPose(veh, &pose) != kParkedPose_Held) return false;
		float dx = veh->position.x - pose->refPosition.x;
		float dy = veh->position.y - pose->refPosition.y;
		float dz = veh->position.z - pose->refPosition.z;
		float yaw = ParkedYawDifference(veh->rotation.z, pose->refYaw);
		//the pose owns where a vehicle is parked, the ground owns how high it sits. holding
		//z against gravity is what left cars hanging in the air and made mounting them snap
		if (dx * dx + dy * dy <= 0.01f && yaw <= 0.002f) {
			s_parkedHoldFight.erase(veh->refID);
			return false;
		}
		UInt32 fight = ++s_parkedHoldFight[veh->refID];
		if (fight > kParkedHoldFightFrames) {
			if (fight == kParkedHoldFightFrames + 1)
				Log("parked: %08X is pushed %.2f/%.2f/%.2f every frame by another writer, hold yielded",
					veh->refID, dx, dy, dz);
			return false;
		}
		ParkedPose held = *pose;
		NiVector3 target = held.refPosition;
		target.z = veh->position.z;
		TeleportActor(veh, target);
		if (yaw > 0.002f) SetAngleZ(veh, 0, 0, held.refYaw);
		ClearWalkerVelocity(veh);
		ResetFallTime(veh, GetCharCtrl(veh));
		return true;
	}

	BailoutCoastPending s_bailoutCoastPending;

	static VehicleBailout::Vector3 CurrentVehicleAngularVelocity()
	{
		if (HkActive()) {
			const hkVector4& av = ((hkpRigidBody*)s_hkBody)->motion.angVelocity;
			return { av.x, av.y, av.z };
		}
		constexpr float degToRad = 0.0174532925f;
		float sh = sinf(s_heading), ch = cosf(s_heading);
		float roll = (s_rollover ? s_tumble.rollRate : s_fRollVel * 8.0f) * degToRad;
		float pitch = (s_rollover ? s_tumble.pitchRate : s_fPitchVel * 8.0f) * degToRad;
		VehicleBailout::Vector3 angular;
		angular.x = sh * roll - ch * pitch;
		angular.y = ch * roll + sh * pitch;
		angular.z = s_rollover ? s_tumble.yawRate * degToRad : -s_fSpeedAlpha;
		return angular;
	}

	bool CapturePresentedBodyRotation(Actor* veh, HavokBody::Rotation& rotation)
	{
		UInt8* root = GetVehicleNode(veh);
		UInt8* leanNode = root
			? ((UInt8*(__cdecl*)(UInt8*, const char*))kAddr_GetObjectByName)(root, "##DrvLean")
			: nullptr;
		if (!leanNode) return false;
		const float* rootMatrix = &((NiAVObject*)root)->m_transformWorld.rotate.cr[0][0];
		const float* leanMatrix = &((NiAVObject*)leanNode)->m_transformLocal.rotate.cr[0][0];
		for (int i = 0; i < 9; i++)
			if (!HavokBody::Finite(rootMatrix[i]) || !HavokBody::Finite(leanMatrix[i]))
				return false;
		float bodyMatrix[9];
		HavokBody::BodyMatrixFromLean(rootMatrix, leanMatrix, bodyMatrix);
		rotation = HavokBody::RotationFromMatrix(bodyMatrix);
		return true;
	}

	static UnoccupiedCoastSlot* FindUnoccupiedCoast(UInt32 vehRefID)
	{
		for (int i = 0; i < kMaxUnoccupiedCoasts; i++)
			if (s_unoccupiedCoasts[i].state.active
				&& s_unoccupiedCoasts[i].state.vehRefID == vehRefID)
				return &s_unoccupiedCoasts[i];
		return nullptr;
	}

	bool AnyUnoccupiedCoast()
	{
		for (int i = 0; i < kMaxUnoccupiedCoasts; i++)
			if (s_unoccupiedCoasts[i].state.active) return true;
		return false;
	}

	bool IsUnoccupiedCoasting(UInt32 vehRefID)
	{
		return FindUnoccupiedCoast(vehRefID) != nullptr;
	}

	float UnoccupiedCoastSpeed(UInt32 vehRefID)
	{
		UnoccupiedCoastSlot* slot = FindUnoccupiedCoast(vehRefID);
		return slot ? slot->state.speed : HUGE_VALF;
	}

	VehicleSessionState* UnoccupiedCoastBank(UInt32 vehRefID)
	{
		UnoccupiedCoastSlot* slot = FindUnoccupiedCoast(vehRefID);
		return slot ? &slot->bank : nullptr;
	}

	bool ResumeUnoccupiedCoast(UInt32 vehRefID, VehicleSessionState& destination)
	{
		UnoccupiedCoastSlot* slot = FindUnoccupiedCoast(vehRefID);
		if (!slot) return false;
		destination = slot->bank;
		destination.passiveMotion = false;
		destination.departingRiderID = destination.departingRiderGroup = 0;
		//rider consequences belong to the previous occupant, not the moving hull
		destination.impactBailoutPending = destination.balanceBailoutPending = false;
		destination.riderBalance = VehicleBailout::BalanceLossState();
		destination.hkLive = false;
		destination.hkBody = nullptr;
		destination.hkWorldObj = nullptr;
		destination.hkRoot = nullptr;
		destination.hkRef = nullptr;
		UInt32 proxyID = destination.hkProxyID;
		*slot = UnoccupiedCoastSlot();
		Log("coast: remount retained live proxy %08X for %08X", proxyID, vehRefID);
		return true;
	}

	static void FinishUnoccupiedCoastSlot(UnoccupiedCoastSlot& slot,
		const char* reason, bool capturePose);

	void BeginUnoccupiedCoast(TESObjectREFR* veh)
	{
		if (!veh || !HkActive() || !s_hkProxyID) return;
		UnoccupiedCoastSlot* slot = FindUnoccupiedCoast(veh->refID);
		if (!slot) {
			for (int i = 0; i < kMaxUnoccupiedCoasts; i++)
				if (!s_unoccupiedCoasts[i].state.active) {
					slot = &s_unoccupiedCoasts[i];
					break;
				}
		}
		if (!slot) {
			slot = &s_unoccupiedCoasts[0];
			for (int i = 1; i < kMaxUnoccupiedCoasts; i++)
				if (s_unoccupiedCoasts[i].sequence < slot->sequence)
					slot = &s_unoccupiedCoasts[i];
			{
				BankScope coast(&slot->bank);
				FinishUnoccupiedCoastSlot(*slot, "coast capacity", true);
			}
		}
		slot->bank = *s_cur;
		slot->bank.passiveMotion = true;
		slot->bank.driving = false;
		slot->bank.driveActive = false;
		//coast banks are outside the flight scheduler; a copied command would never expire
		slot->bank.flightAuthority = false;
		slot->bank.flightCmdValid = false;
		slot->bank.flight = FlightPlanner::State();
		slot->bank.flightCmd = FlightPlanner::Command();
		slot->bank.hoverHop = HoverBikeHop::State();
		slot->bank.hoverDodge = HoverBikeDodge::State();
		slot->bank.hoverAscend = slot->bank.hoverVertCmd = 0;
		slot->bank.hoverClimbRequested = false;
		slot->bank.aiDriving = false;
		slot->bank.actions = DriveActions();
		slot->bank.hkLastContactAge = 1000.0f;
		slot->state = UnoccupiedCoastState();
		slot->state.active = true;
		slot->state.vehRefID = veh->refID;
		slot->sequence = ++s_unoccupiedCoastSequence;
		HkHandOffContactListener();
		{
			BankScope coast(&slot->bank);
			s_hkMountAlignValid = false;
			s_hkPrevCmdValid = false;
			s_hkPrevVzValid = false;
			s_hkDvAccum = s_hkDvLatAccum = s_hkDYawAccum = 0;
			s_hkDrainAccum = s_hkDrainLatAccum = s_hkDrainYawAccum = 0;
			BicycleMass::Release(s_hkProxyID, s_cfg);
			((hkpRigidBody*)s_hkBody)->friction = 0.75f;
			bool released = HkReleaseDriverFilter();
			if (s_cur->departingRiderID)
				Log("bicycle fall: coast %08X retains rider %08X group %04X until separation",
					veh->refID, s_cur->departingRiderID, s_cur->departingRiderGroup);
			if (s_cfg.motorcycle && s_cfg.oneBody && !s_cfg.hoverBike) {
				hkpRigidBody* body = (hkpRigidBody*)s_hkBody;
				const auto& rotation = body->motion.motionState.transform.rotation;
				const auto& a = body->motion.angVelocity;
				float matrix[9], angular[3] = { a.x, a.y, a.z }, departing[3];
				for (unsigned r = 0; r < 3; ++r)
					for (unsigned c = 0; c < 3; ++c) matrix[r * 3 + c] = rotation.cr[c][r];
				if (!s_airborne && HavokBody::ReleaseMotorcycleBalance(matrix, angular,
					s_bicycleLean, departing)) {
					hkVector4 velocity(departing[0], departing[1], departing[2], 0);
					body->motion.SetAngularVelocity(&velocity);
					body->UpdateMotion();
				}
				for (int w = 0; w < 4; ++w) {
					s_cur->springs.fWheelSupport[w] = s_hkSuspN[w] = 0;
					s_cur->springs.fWheelGnd[w] = s_fPhHit[w] = false;
				}
				ResetParkedPoseChannels(veh);
				Log("coast: motorcycle %08X handed to native gravity/contact, linear hk %.2f/%.2f/%.2f angular %.2f/%.2f/%.2f",
					veh->refID, body->motion.linVelocity.x, body->motion.linVelocity.y,
					body->motion.linVelocity.z, body->motion.angVelocity.x,
					body->motion.angVelocity.y, body->motion.angVelocity.z);
			}
			Log("coast: began vehicle %08X proxy %08X speed %.2f",
				veh->refID, s_hkProxyID,
				sqrtf(s_cur->planarMotion.fvWX * s_cur->planarMotion.fvWX + s_cur->planarMotion.fvWY * s_cur->planarMotion.fvWY
					+ s_fVertVel * s_fVertVel));
			if (UsesHoverBikeThrusters(s_cfg))
				Log("coast: hoverbike %08X released flight command, native gravity/contact owns motion", veh->refID);
			Log("coast: unoccupied filter %s", released ? "restored" : "failed");
		}
		s_parkedMotion.erase(veh->refID);
		s_cur->departingRiderID = s_cur->departingRiderGroup = 0;
		s_hkProxyID = 0;
		s_hkLive = false;
		s_hkBody = nullptr;
		s_hkWorldObj = nullptr;
		s_hkRoot = nullptr;
		s_hkRef = nullptr;
		s_vehRefID = 0;
		s_cur->planarMotion.speed = 0;
		s_cfg = s_cfgGlobal;
	}

	static void FinishUnoccupiedCoastSlot(UnoccupiedCoastSlot& slot,
		const char* reason, bool capturePose)
	{
		if (!slot.state.active) return;
		UInt32 vehRefID = slot.state.vehRefID;
		bool captured = false;
		bool canonicalCoast = false;
		TESForm* form = LookupForm(vehRefID);
		Actor* veh = form && form->IsActor() ? (Actor*)form : nullptr;
		if (capturePose && veh && veh->parentCell && HkActive()) {
			HkPoseVehicle(veh);
			if (CanonicalParkedEnabled()) {
				//no datum correction and no visual lift, those are the channels that
				//baked the saturated mount trim into coast captures. the module's
				//transient gate rejects a poisoned stance and settles it instead
				ResetParkedChildPose(veh);
				ApplyChassisLeanBody(veh);
				PoseShadowRecord(veh, "coast");
				captured = ParkedPoseBeginCapture(veh, &slot.bank, "coast");
				canonicalCoast = true;
			}
			else {
				ResetParkedChildPose(veh);
				ApplyChassisLeanBody(veh);
				PoseShadowRecord(veh, "coast");
				captured = CaptureParkedPose(veh, true);
			}
		}
		//direct hulls bypass actor pose capture; discard their transient lean before
		//the next mount can mistake it for a parked chassis height
		form = LookupForm(vehRefID);
		if (capturePose && form && form->typeID == kFormType_TESObjectREFR
			&& OneBody::IsHull(vehRefID) && !slot.bank.mountSuspension.restingWheelPose)
			ResetParkedPoseChannels((TESObjectREFR*)form);
		HkDespawnProxy();
		form = LookupForm(vehRefID);
		veh = form && form->IsActor() ? (Actor*)form : nullptr;
		if (capturePose && veh && veh->parentCell && !veh->GetDead() && !canonicalCoast) {
			if (!captured) {
				PrepareFreshParkedPose(veh);
				captured = CaptureParkedPose(veh, false);
			}
			if (captured) {
				if (const ParkedPose* pose = FindParkedPose(veh)) ApplyParkedPose(veh, *pose);
				MarkParkedFrozen(veh);
				if (s_cfg.parkedHull && !s_cfg.oneBody
					&& (s_cfg.parkedProxyLow || s_cfg.proxyLow))
					s_parkedHullQueue.push_back(vehRefID);
			}
			else {
				//the coast moved the vehicle on purpose and nothing captured where it came
				//to rest, so the pose it rolled away from is void rather than somewhere to
				//put it back
				s_parkedPoses.erase(vehRefID);
				s_parkedMotion.erase(vehRefID);
				ResetParkedPoseChannels(veh);
				Log("coast: no pose captured for %08X, its old pose dropped", vehRefID);
			}
		}
		else {
			s_parkedPoses.erase(vehRefID);
			s_parkedMotion.erase(vehRefID);
		}
		if (s_cfg.tyrePop) {
			s_tyreStateMap[vehRefID] = s_tyrePopped;
			s_tyreLeakMap[vehRefID] = s_tyreLeak;
			NoteSeenVehicle(vehRefID);
		}
		s_vehRefID = 0;
		s_cur->planarMotion.speed = 0;
		s_cur->planarMotion.fvWX = s_cur->planarMotion.fvWY = s_fVertVel = 0;
		s_cfg = s_cfgGlobal;
		Log("coast: finished vehicle %08X reason %s pose %u", vehRefID,
			reason ? reason : "unknown", captured ? 1 : 0);
		slot = UnoccupiedCoastSlot();
	}

	void UpdateUnoccupiedCoast(float dt)
	{
		if (WorldClock::Held() || !std::isfinite(dt) || dt <= 0) return;
		for (int i = 0; i < kMaxUnoccupiedCoasts; i++) {
			UnoccupiedCoastSlot& slot = s_unoccupiedCoasts[i];
			if (!slot.state.active) continue;
			BankScope coast(&slot.bank);
			UInt32 vehRefID = slot.state.vehRefID;
			TESForm* form = LookupForm(vehRefID);
			Actor* actor = form && form->IsActor() ? (Actor*)form : nullptr;
			TESObjectREFR* veh = actor ? actor
				: (form && form->typeID == kFormType_TESObjectREFR
					? (TESObjectREFR*)form : nullptr);
			if (!veh || !veh->parentCell || !veh->parentCell->IsAttached()) {
				FinishUnoccupiedCoastSlot(slot, "vehicle unloaded", false);
				continue;
			}
			if (actor && actor->GetDead()) {
				FinishUnoccupiedCoastSlot(slot, "vehicle destroyed", false);
				form = LookupForm(vehRefID);
				if (form && form->IsActor()) HulkSwap((Actor*)form);
				continue;
			}
			if (actor) FreezeAllSequences(actor);
			slot.state.age += dt;
			if (!UpdatePassiveVehiclePhysics(veh, dt)) {
				slot.state.missingTime += dt;
				if (!s_hkProxyID || slot.state.missingTime > 1.5f)
					FinishUnoccupiedCoastSlot(slot, "proxy lost", true);
				continue;
			}
			slot.state.missingTime = 0;
			if (!HkActive()) {
				FinishUnoccupiedCoastSlot(slot, "proxy lost", true);
				continue;
			}
			hkpRigidBody* body = (hkpRigidBody*)s_hkBody;
			if (slot.bank.departingRiderID) {
				TESForm* form = LookupForm(slot.bank.departingRiderID);
				Actor* rider = form && form->IsActor() ? (Actor*)form : nullptr;
				bool gone = !rider || rider->IsDeleted() || !rider->GetRefNiNode();
				bool capped = (slot.state.departingHeld += dt) >= VehicleBailout::kDepartingRiderHoldSeconds;
				if (gone || capped || BicycleFall::Separated(rider, body, (bhkCharacterController*)GetCharCtrl(rider))) {
					UInt32 riderID = slot.bank.departingRiderID;
					UInt16 group = slot.bank.departingRiderGroup;
					slot.bank.departingRiderGroup = 0;
					if (HkReleaseDriverFilter()) {
						slot.bank.departingRiderID = 0;
						Log("bicycle fall: coast %08X released rider %08X filter, %s", vehRefID, riderID,
							gone ? "rider unloaded" : capped ? "hold time up"
															 : "collision bounds separated");
					}
					else slot.bank.departingRiderGroup = group;
				}
			}
			//an unpiloted hover craft has nobody holding the collective, lift bleeds
			//away and it comes down. the passive sim republishes its own vertical
			//each step, so the sink is dictated on both the body and the sim mirrors,
			//ground contact then feeds the normal impact and settle paths
			float driftX = s_cur->planarMotion.fvWX, driftY = s_cur->planarMotion.fvWY, driftZ = s_fVertVel;
			if ((IsBalloon(s_cfg) && Balloon::Coast(vehRefID, s_cfg, s_airborne, dt, driftX, driftY, driftZ))
				|| (IsHangGlider(s_cfg) && HangGlider::Coast(vehRefID, s_cfg, s_airborne, dt, driftX, driftY, driftZ))) {
				//unpiloted balloon cools and drifts, unpiloted hang glider glides gently down
				float driftScale = kHavokPerGameVel * 70.0f * s_hkImpScale;
				s_cur->planarMotion.fvWX = driftX;
				s_cur->planarMotion.fvWY = driftY;
				s_fVertVel = driftZ;
				float grav = IsHangGlider(s_cfg) ? GliderDynamics::kGravity : BalloonDynamics::kGravity;
				hkVector4 drift(driftX * driftScale, driftY * driftScale,
					(driftZ + grav * dt) * driftScale, 0);
				body->motion.SetLinearVelocity(&drift);
				slot.state.liftLoss = 0;
			} else if (s_cfg.hoverBike && !UsesHoverBikeThrusters(s_cfg) && s_airborne) {
				slot.state.liftLoss += dt;
				float sinkMS = slot.state.liftLoss * 4.0f;
				if (sinkMS > 14.0f) sinkMS = 14.0f;
				float planarKeep = 1.0f - dt * 0.25f;
				if (planarKeep < 0) planarKeep = 0;
				s_cur->planarMotion.fvWX *= planarKeep;
				s_cur->planarMotion.fvWY *= planarKeep;
				if (s_fVertVel > -sinkMS) s_fVertVel = -sinkMS;
				float sinkScale = kHavokPerGameVel * 70.0f * s_hkImpScale;
				hkVector4 sunk = body->motion.linVelocity;
				sunk.x = s_cur->planarMotion.fvWX * sinkScale;
				sunk.y = s_cur->planarMotion.fvWY * sinkScale;
				if (sunk.z > s_fVertVel * sinkScale) sunk.z = s_fVertVel * sinkScale;
				body->motion.SetLinearVelocity(&sunk);
			} else slot.state.liftLoss = 0;
			const hkVector4& linear = body->motion.linVelocity;
			const hkVector4& angular = body->motion.angVelocity;
			float linearSpeed = 0, angularSpeed = 0;
			float publishScale = kHavokPerGameVel * 70.0f * s_hkImpScale;
			if (!HavokBody::MotionSpeeds(linear.x, linear.y, linear.z,
				angular.x, angular.y, angular.z, publishScale,
				linearSpeed, angularSpeed)) {
				slot.state.rest.stableTime = 0;
				continue;
			}
			slot.state.speed = linearSpeed;
			if (slot.bank.departingRiderID) continue;
			if (slot.state.rest.Advance(linearSpeed, angularSpeed, dt))
				FinishUnoccupiedCoastSlot(slot, "settled", true);
			else if (VehicleBailout::CoastTimedOut(slot.state.age, s_cfgGlobal.coastMaxSeconds, OneBody::IsHull(vehRefID),
						 linearSpeed, s_cfg.takeControlSpeedMax))
				FinishUnoccupiedCoastSlot(slot, "timeout", true);
		}
	}

	void ClearUnoccupiedCoasts()
	{
		for (int i = 0; i < kMaxUnoccupiedCoasts; i++) {
			UnoccupiedCoastSlot& slot = s_unoccupiedCoasts[i];
			if (!slot.state.active) continue;
			UInt32 vehRefID = slot.state.vehRefID;
			BankScope coast(&slot.bank);
			FinishUnoccupiedCoastSlot(slot, "world reset", false);
			Log("coast: world reset cleared vehicle %08X", vehRefID);
		}
	}

	bool ArmBailoutCoast(Actor* veh, const BailoutSnapshot& snapshot)
	{
		if (!veh || snapshot.outcome.kind == VehicleBailout::kSafe
			|| snapshot.retainVehicleMotion || s_bailoutCoastPending.active
			|| !HasExposedRider(s_cfg) || s_cfg.havokDrive || !s_cfg.proxyLow)
			return false;
		BailoutCoastPending pending;
		pending.bailout = snapshot;
		pending.linear = { s_cur->planarMotion.fvWX, s_cur->planarMotion.fvWY, s_fVertVel };
		pending.angular = CurrentVehicleAngularVelocity();
		VehicleBailout::Vector3 rawAngular = pending.angular;
		pending.stabilized = UsesStabilizedAttitude(s_cfg);
		if (pending.stabilized
			&& !VehicleBailout::SeedStabilizedCoastAngular(rawAngular, pending.angular))
			return false;
		pending.bodyRotationValid = CapturePresentedBodyRotation(veh, pending.bodyRotation);
		pending.vehRefID = veh->refID;
		pending.active = true;
		HkSpawnProxy(veh, false, true);
		if (!s_hkProxyID) return false;
		s_bailoutCoastPending = pending;
		if (pending.stabilized)
			Log("coast: stabilized bailout angular %.2f/%.2f/%.2f -> %.2f/%.2f/%.2f",
				rawAngular.x, rawAngular.y, rawAngular.z,
				pending.angular.x, pending.angular.y, pending.angular.z);
		Log("coast: bailout proxy armed vehicle %08X linear %.2f/%.2f/%.2f angular %.2f/%.2f/%.2f pose %u",
			veh->refID, pending.linear.x, pending.linear.y, pending.linear.z,
			pending.angular.x, pending.angular.y, pending.angular.z,
			pending.bodyRotationValid ? 1 : 0);
		return true;
	}

	bool SeedBailoutCoastBody(const BailoutCoastPending& pending)
	{
		if (!HkActive() || !s_hkWorldObj || !s_hkBody) return false;
		if (!VehicleBailout::Finite(pending.linear.x)
			|| !VehicleBailout::Finite(pending.linear.y)
			|| !VehicleBailout::Finite(pending.linear.z)
			|| !VehicleBailout::Finite(pending.angular.x)
			|| !VehicleBailout::Finite(pending.angular.y)
			|| !VehicleBailout::Finite(pending.angular.z))
			return false;
		float publishScale = kHavokPerGameVel * 70.0f * s_hkImpScale;
		if (!VehicleBailout::Finite(publishScale) || publishScale <= 0) return false;
		if (pending.bodyRotationValid) {
			hkQuaternion rotation(pending.bodyRotation.x, pending.bodyRotation.y,
				pending.bodyRotation.z, pending.bodyRotation.w);
			((bhkRigidBody*)s_hkWorldObj)->SetRotation(&rotation);
		}
		hkVector4 linear(pending.linear.x * publishScale,
			pending.linear.y * publishScale, pending.linear.z * publishScale, 0);
		hkVector4 angular(pending.angular.x, pending.angular.y, pending.angular.z, 0);
		hkpRigidBody* body = (hkpRigidBody*)s_hkBody;
		body->motion.SetLinearVelocity(&linear);
		body->motion.SetAngularVelocity(&angular);
		s_cur->planarMotion.fvWX = pending.linear.x;
		s_cur->planarMotion.fvWY = pending.linear.y;
		s_fVertVel = pending.linear.z;
		s_fSpeedAlpha = -pending.angular.z;
		s_hkPrevVzRaw = linear.z;
		s_hkPrevVzValid = true;
		return true;
	}

	bool IsRecoveryParkedProxy(TESForm* baseForm)
	{
		if (!baseForm) return false;
		for (const VehicleProfiles::Entry& entry : VehicleProfiles::Entries()) {
			if (!entry.cfg.parkedProxyLow) continue;
				UInt32 proxyID = ProfileFormID(entry.cfg, entry.formID, entry.cfg.parkedProxyLow);
			if (baseForm->refID == proxyID) return true;
		}
		return false;
	}
}
