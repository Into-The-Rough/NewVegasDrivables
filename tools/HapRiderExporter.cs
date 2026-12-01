using System;
using System.Collections.Generic;
using System.Globalization;
using System.IO;
using System.Linq;
using System.Text;
using UnityEditor;
using UnityEngine;

[InitializeOnLoad]
public static class HapRiderExporter
{
	const string kExporterVersion = "13";
	const string kRiderModel = "Assets/Malbers Animations/Horse AnimSet Pro/7 - Models/CowBoy/Rider.FBX";
	const string kIdleSource = "Assets/Malbers Animations/Horse AnimSet Pro/2 - Animations/Animations Clips/Rider/Rider_Idle_01.FBX";
	const string kWalkSource = "Assets/Malbers Animations/Horse AnimSet Pro/2 - Animations/Animations Clips/Rider/Rider_Walk.FBX";
	const string kWalkBackSource = "Assets/Malbers Animations/Horse AnimSet Pro/2 - Animations/Animations Clips/Rider/Rider_WalkBack.FBX";
	const string kWalkLeftSource = "Assets/Malbers Animations/Horse AnimSet Pro/2 - Animations/Animations Clips/Rider/Rider_Walk_Left.FBX";
	const string kWalkRightSource = "Assets/Malbers Animations/Horse AnimSet Pro/2 - Animations/Animations Clips/Rider/Rider_Walk_Right.FBX";
	const string kTrotSource = "Assets/Malbers Animations/Horse AnimSet Pro/2 - Animations/Animations Clips/Rider/Rider_Trot.FBX";
	const string kTrotLeftSource = "Assets/Malbers Animations/Horse AnimSet Pro/2 - Animations/Animations Clips/Rider/Rider_Trot_Left.FBX";
	const string kTrotRightSource = "Assets/Malbers Animations/Horse AnimSet Pro/2 - Animations/Animations Clips/Rider/Rider_Trot_Right.FBX";
	const string kSprintSource = "Assets/Malbers Animations/Horse AnimSet Pro/2 - Animations/Animations Clips/Rider/Rider_Sprint.FBX";
	const string kSprintLeftSource = "Assets/Malbers Animations/Horse AnimSet Pro/2 - Animations/Animations Clips/Rider/Rider_Sprint_Left.FBX";
	const string kSprintRightSource = "Assets/Malbers Animations/Horse AnimSet Pro/2 - Animations/Animations Clips/Rider/Rider_Sprint_Right.FBX";
	const string kJumpCanterSource = "Assets/Malbers Animations/Horse AnimSet Pro/2 - Animations/Animations Clips/Rider/Rider_Jump_Canter.FBX";
	const string kJumpGallopSource = "Assets/Malbers Animations/Horse AnimSet Pro/2 - Animations/Animations Clips/Rider/Rider_Jump_Gallop.FBX";
	const string kJumpSprintSource = "Assets/Malbers Animations/Horse AnimSet Pro/2 - Animations/Animations Clips/Rider/Rider_Jump_Sprint.FBX";
	const string kCanterSource = "Assets/Malbers Animations/Horse AnimSet Pro/2 - Animations/Animations Clips/Rider/Rider_Canter.FBX";
	const string kCanterLeftSource = "Assets/Malbers Animations/Horse AnimSet Pro/2 - Animations/Animations Clips/Rider/Rider_Canter_Left.FBX";
	const string kCanterRightSource = "Assets/Malbers Animations/Horse AnimSet Pro/2 - Animations/Animations Clips/Rider/Rider_Canter_Right.FBX";
	const string kGallopSource = "Assets/Malbers Animations/Horse AnimSet Pro/2 - Animations/Animations Clips/Rider/Rider_Gallop.FBX";
	const string kGallopLeftSource = "Assets/Malbers Animations/Horse AnimSet Pro/2 - Animations/Animations Clips/Rider/Rider_Gallop_Left.FBX";
	const string kGallopRightSource = "Assets/Malbers Animations/Horse AnimSet Pro/2 - Animations/Animations Clips/Rider/Rider_Gallop_Right.FBX";
	const string kJumpForwardSource = "Assets/Malbers Animations/Horse AnimSet Pro/2 - Animations/Animations Clips/Rider/Rider_Jump_Forward.FBX";
	const string kNeighSource = "Assets/Malbers Animations/Horse AnimSet Pro/2 - Animations/Animations Clips/Rider/Rider_Neigh.FBX";
	const string kSwordSource = "Assets/Malbers Animations/Common/Human Anims/Weapons/Sword_OneHand/Rider_Weapon_Sword_New.FBX";
	const string kTurnLeftSource = "Assets/Malbers Animations/Horse AnimSet Pro/2 - Animations/Animations Clips/Rider/Rider_Turn_Left.FBX";
	const string kTurnRightSource = "Assets/Malbers Animations/Horse AnimSet Pro/2 - Animations/Animations Clips/Rider/Rider_Turn_Right.FBX";
	const string kGunSource = "Assets/Malbers Animations/Horse AnimSet Pro/2 - Animations/Animations Clips/Rider/Weapons While Riding/Rider_Weapon_Gun.FBX";
	const string kGunReloadSource = "Assets/Malbers Animations/Horse AnimSet Pro/2 - Animations/Animations Clips/Rider/Weapons While Riding/Rider_Weapon_Gun_Reload.FBX";
	const string kRifleSource = "Assets/Malbers Animations/Common/Human Anims/Weapons/Rifle/S_Rifle_Aim.fbx";
	const string kDeath01Source = "Assets/Malbers Animations/Horse AnimSet Pro/2 - Animations/Animations Clips/Rider/Rider_Death01.FBX";
	const string kDeath01OppSource = "Assets/Malbers Animations/Horse AnimSet Pro/2 - Animations/Animations Clips/Rider/Rider_Death01_Opp.FBX";
	const string kDeath02Source = "Assets/Malbers Animations/Horse AnimSet Pro/2 - Animations/Animations Clips/Rider/Rider_Death02.FBX";
	const string kDeath02OppSource = "Assets/Malbers Animations/Horse AnimSet Pro/2 - Animations/Animations Clips/Rider/Rider_Death02_Opp.FBX";
	const string kDeathGallopSource = "Assets/Malbers Animations/Horse AnimSet Pro/2 - Animations/Animations Clips/Rider/Rider_Death_Gallop.FBX";
	const string kHitFrontLeftSource = "Assets/Malbers Animations/Horse AnimSet Pro/2 - Animations/Animations Clips/Rider/Rider_Get Hit_Front_Left.FBX";
	const string kHitFrontRightSource = "Assets/Malbers Animations/Horse AnimSet Pro/2 - Animations/Animations Clips/Rider/Rider_Get Hit_Front_Right.FBX";
	const string kHitLeftSource = "Assets/Malbers Animations/Horse AnimSet Pro/2 - Animations/Animations Clips/Rider/Rider_Get Hit_Left.FBX";
	const string kHitRightSource = "Assets/Malbers Animations/Horse AnimSet Pro/2 - Animations/Animations Clips/Rider/Rider_Get Hit_Right.FBX";
	const string kHitBackLeftSource = "Assets/Malbers Animations/Horse AnimSet Pro/2 - Animations/Animations Clips/Rider/Rider_Get Hit_Back_Left.FBX";
	const string kHitBackRightSource = "Assets/Malbers Animations/Horse AnimSet Pro/2 - Animations/Animations Clips/Rider/Rider_Get Hit_Back_Right.FBX";

	struct ClipSpec
	{
		public string path;
		public string clip;

		public ClipSpec(string path, string clip)
		{
			this.path = path;
			this.clip = clip;
		}
	}

	static readonly ClipSpec[] kSpikeClips =
	{
		new ClipSpec(kIdleSource, "Rider_Idle"),
		new ClipSpec(kWalkSource, "Rider_Walk"),
		new ClipSpec(kWalkBackSource, "Rider_WalkBack"),
		new ClipSpec(kWalkLeftSource, "Rider_Walk_Left"),
		new ClipSpec(kWalkRightSource, "Rider_Walk_Right"),
		new ClipSpec(kTrotSource, "Rider_Trot"),
		new ClipSpec(kTrotLeftSource, "Rider_Trot_Left"),
		new ClipSpec(kTrotRightSource, "Rider_Trot_Right"),
		new ClipSpec(kSprintSource, "Rider_Sprint"),
		new ClipSpec(kSprintLeftSource, "Rider_Sprint_Left"),
		new ClipSpec(kSprintRightSource, "Rider_Sprint_Right"),
		new ClipSpec(kJumpCanterSource, "Rider_Jump_Canter"),
		new ClipSpec(kJumpGallopSource, "Rider_Jump_Gallop"),
		new ClipSpec(kJumpSprintSource, "Rider_Jump_Sprint"),
		new ClipSpec(kCanterSource, "Rider_Canter"),
		new ClipSpec(kCanterLeftSource, "Rider_Canter_Left"),
		new ClipSpec(kCanterRightSource, "Rider_Canter_Right"),
		new ClipSpec(kGallopSource, "Rider_Gallop"),
		new ClipSpec(kGallopLeftSource, "Rider_Gallop_Left"),
		new ClipSpec(kGallopRightSource, "Rider_Gallop_Right"),
		new ClipSpec(kJumpForwardSource, "Rider_Jump_Forward"),
		new ClipSpec(kNeighSource, "Rider_Neigh"),
		new ClipSpec(kTurnLeftSource, "Rider_Turn_Left"),
		new ClipSpec(kTurnRightSource, "Rider_Turn_Right"),
		new ClipSpec(kSwordSource, "Sword Attack Right Forward RH"),
		new ClipSpec(kSwordSource, "Sword Attack Right Backward RH"),
		new ClipSpec(kSwordSource, "Sword Attack Left Forward RH"),
		new ClipSpec(kSwordSource, "Sword Attack Left Backward RH"),
		new ClipSpec(kGunSource, "Rider Gun Aim +S"),
		new ClipSpec(kGunSource, "Rider Gun Aim E"),
		new ClipSpec(kGunSource, "Rider Gun Aim N"),
		new ClipSpec(kGunSource, "Rider Gun Aim W"),
		new ClipSpec(kGunSource, "Rider Gun Aim -S"),
		new ClipSpec(kGunSource, "Rider Gun Fire +S R"),
		new ClipSpec(kGunSource, "Rider Gun Fire E R"),
		new ClipSpec(kGunSource, "Rider Gun Fire N R"),
		new ClipSpec(kGunSource, "Rider Gun Fire W R"),
		new ClipSpec(kGunSource, "Rider Gun Fire -S R"),
		new ClipSpec(kGunReloadSource, "Pistol Reload Right"),
		new ClipSpec(kRifleSource, "S_Rifle_S+_ImposibleAngle"),
		new ClipSpec(kRifleSource, "S_Rifle_Aim_E"),
		new ClipSpec(kRifleSource, "S_Rifle_Aim_N"),
		new ClipSpec(kRifleSource, "S_Rifle_Aim_W"),
		new ClipSpec(kRifleSource, "S_Rifle_Aim_S-"),
		new ClipSpec(kDeath01Source, "Rider_Death01"),
		new ClipSpec(kDeath01OppSource, "Rider_Death01_Opp"),
		new ClipSpec(kDeath02Source, "Rider_Death02"),
		new ClipSpec(kDeath02OppSource, "Rider_Death02_Opp"),
		new ClipSpec(kDeathGallopSource, "Rider_Death_Gallop"),
		new ClipSpec(kHitFrontLeftSource, "Rider_Get Hit_Front_Left"),
		new ClipSpec(kHitFrontRightSource, "Rider_Get Hit_Front_Right"),
		new ClipSpec(kHitLeftSource, "Rider_Get Hit_Left"),
		new ClipSpec(kHitRightSource, "Rider_Get Hit_Right"),
		new ClipSpec(kHitBackLeftSource, "Rider_Get Hit_Back_Left"),
		new ClipSpec(kHitBackRightSource, "Rider_Get Hit_Back_Right"),
	};

	static HapRiderExporter()
	{
		EditorApplication.delayCall += ExportSpikeIfNeeded;
	}

	[MenuItem("Tools/Horse Animset Pro/Export FNV rider spike")]
	public static void ExportSpike()
	{
		Export(kSpikeClips, true);
	}

	static void ExportSpikeIfNeeded()
	{
		if (EditorApplication.isCompiling || EditorApplication.isUpdating)
		{
			EditorApplication.delayCall += ExportSpikeIfNeeded;
			return;
		}
		if (ExportIsFresh()) return;
		try
		{
			Export(kSpikeClips, true);
		}
		catch (Exception exception)
		{
			Debug.LogException(exception);
		}
	}

	static void Export(IEnumerable<ClipSpec> specs, bool force)
	{
		string directory = OutputDirectory();
		Directory.CreateDirectory(directory);
		var outputs = new List<string>();
		foreach (ClipSpec spec in specs)
		{
			AnimationClip clip = LoadClip(spec.path, spec.clip);
			string output = Path.Combine(directory, SafeName(spec.clip) + ".json");
			if (force || !File.Exists(output)) BakeClip(clip, spec.path, output);
			outputs.Add(Path.GetFileName(output));
		}
		var manifest = new StringBuilder();
		manifest.Append("{\"schema\":\"hap-fnv-rider-export-v1\",\"fingerprint\":");
		AppendString(manifest, InputFingerprint());
		manifest.Append(",\"files\":[");
		for (int i = 0; i < outputs.Count; i++)
		{
			if (i > 0) manifest.Append(',');
			AppendString(manifest, outputs[i]);
		}
		manifest.Append("]}");
		WriteAtomic(Path.Combine(directory, "manifest.json"), manifest.ToString());
		Debug.Log("HAP rider export complete: " + directory);
	}

	static bool ExportIsFresh()
	{
		string directory = OutputDirectory();
		string manifest = Path.Combine(directory, "manifest.json");
		if (!CompleteJson(manifest)) return false;
		string fingerprint = "\"fingerprint\":\"" + InputFingerprint() + "\"";
		if (!File.ReadAllText(manifest).Contains(fingerprint)) return false;
		return kSpikeClips.All(spec => CompleteJson(
			Path.Combine(directory, SafeName(spec.clip) + ".json")));
	}

	static string InputFingerprint()
	{
		var values = new List<string>
		{
			kExporterVersion,
			AssetDatabase.GetAssetDependencyHash(kRiderModel).ToString(),
		};
		foreach (ClipSpec spec in kSpikeClips)
		{
			values.Add(spec.path);
			values.Add(spec.clip);
			values.Add(AssetDatabase.GetAssetDependencyHash(spec.path).ToString());
		}
		string script = AssetDatabase.FindAssets("HapRiderExporter t:MonoScript")
			.Select(AssetDatabase.GUIDToAssetPath)
			.FirstOrDefault(path => Path.GetFileNameWithoutExtension(path) == "HapRiderExporter");
		if (!string.IsNullOrEmpty(script))
		{
			values.Add(AssetDatabase.GetAssetDependencyHash(script).ToString());
		}
		return Hash128.Compute(string.Join("|", values)).ToString();
	}

	static bool CompleteJson(string path)
	{
		if (!File.Exists(path) || new FileInfo(path).Length < 2) return false;
		using (var stream = new FileStream(path, FileMode.Open, FileAccess.Read, FileShare.Read))
		{
			if (stream.ReadByte() != '{') return false;
			stream.Seek(-1, SeekOrigin.End);
			return stream.ReadByte() == '}';
		}
	}

	static void WriteAtomic(string path, string contents)
	{
		string temporary = path + ".tmp";
		File.WriteAllText(temporary, contents);
		if (File.Exists(path)) File.Delete(path);
		File.Move(temporary, path);
	}

	static AnimationClip LoadClip(string path, string name)
	{
		AnimationClip clip = AssetDatabase.LoadAllAssetsAtPath(path)
			.OfType<AnimationClip>()
			.SingleOrDefault(asset => asset.name == name);
		if (!clip) throw new InvalidOperationException("clip not found: " + path + " :: " + name);
		return clip;
	}

	static void BakeClip(AnimationClip clip, string sourcePath, string output)
	{
		GameObject source = AssetDatabase.LoadAssetAtPath<GameObject>(kRiderModel);
		if (!source) throw new InvalidOperationException("rider model not found: " + kRiderModel);
		GameObject instance = UnityEngine.Object.Instantiate(source);
		instance.name = "HapRiderExport";
		instance.hideFlags = HideFlags.HideAndDontSave;
		instance.transform.SetPositionAndRotation(Vector3.zero, Quaternion.identity);
		instance.transform.localScale = Vector3.one;
		try
		{
			Animator animator = instance.GetComponentInChildren<Animator>();
			if (!animator) throw new InvalidOperationException("rider model has no Animator");
			if (!animator.avatar)
			{
				animator.avatar = AssetDatabase.LoadAllAssetsAtPath(kRiderModel).OfType<Avatar>().FirstOrDefault();
			}
			if (!animator.avatar || !animator.avatar.isValid || !animator.avatar.isHuman)
			{
				throw new InvalidOperationException("rider model has no valid Humanoid avatar");
			}
			Transform[] bones = animator.GetComponentsInChildren<Transform>(true)
				.Where(transform => transform.name.StartsWith("R_", StringComparison.Ordinal)
					&& transform.name != "R_Footsteps")
				.ToArray();
			if (bones.Length != 53) throw new InvalidOperationException("expected 53 R_ bones, found " + bones.Length);
			if (bones.Select(transform => transform.name).Distinct().Count() != bones.Length)
			{
				throw new InvalidOperationException("rider skeleton has duplicate bone names");
			}
			Matrix4x4[] rest = bones.Select(transform => transform.localToWorldMatrix).ToArray();
			float fps = clip.frameRate > 0 ? clip.frameRate : 30f;
			int frames = Mathf.Max(2, Mathf.RoundToInt(clip.length * fps) + 1);
			var text = new StringBuilder(1 << 22);
			text.Append("{\"schema\":\"hap-fnv-matrix-animation-v1\",\"action\":");
			AppendString(text, clip.name);
			text.Append(",\"source\":");
			AppendString(text, sourcePath);
			text.Append(",\"fps\":").Append(Float(fps));
			text.Append(",\"length\":").Append(Float(clip.length));
			text.Append(",\"rest\":");
			AppendPose(text, bones, rest);
			text.Append(",\"frames\":[");
			AnimationMode.StartAnimationMode();
			try
			{
				for (int frame = 0; frame < frames; frame++)
				{
					float time = Mathf.Min(clip.length, frame / fps);
					AnimationMode.BeginSampling();
					AnimationMode.SampleAnimationClip(animator.gameObject, clip, time);
					AnimationMode.EndSampling();
					if (frame > 0) text.Append(',');
					AppendPose(text, bones, bones.Select(transform => transform.localToWorldMatrix).ToArray());
				}
			}
			finally
			{
				AnimationMode.StopAnimationMode();
			}
			text.Append("]}");
			WriteAtomic(output, text.ToString());
		}
		finally
		{
			UnityEngine.Object.DestroyImmediate(instance);
		}
	}

	static void AppendPose(StringBuilder text, Transform[] bones, Matrix4x4[] matrices)
	{
		text.Append('{');
		for (int i = 0; i < bones.Length; i++)
		{
			if (i > 0) text.Append(',');
			AppendString(text, bones[i].name);
			text.Append(':');
			AppendMatrix(text, matrices[i]);
		}
		text.Append('}');
	}

	static void AppendMatrix(StringBuilder text, Matrix4x4 matrix)
	{
		text.Append('[');
		for (int row = 0; row < 4; row++)
		{
			if (row > 0) text.Append(',');
			text.Append('[');
			for (int column = 0; column < 4; column++)
			{
				if (column > 0) text.Append(',');
				text.Append(Float(matrix[row, column]));
			}
			text.Append(']');
		}
		text.Append(']');
	}

	static void AppendString(StringBuilder text, string value)
	{
		text.Append('"').Append(value.Replace("\\", "\\\\").Replace("\"", "\\\"")).Append('"');
	}

	static string SafeName(string value)
	{
		foreach (char invalid in Path.GetInvalidFileNameChars()) value = value.Replace(invalid, '_');
		return value;
	}

	static string Float(float value)
	{
		return value.ToString("R", CultureInfo.InvariantCulture);
	}

	static string OutputDirectory()
	{
		return Path.GetFullPath(Path.Combine(Application.dataPath, "../HapExports/rider_spike"));
	}
}
