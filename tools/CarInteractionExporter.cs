using System;
using System.Collections.Generic;
using System.Globalization;
using System.IO;
using System.Linq;
using System.Text;
using UnityEditor;
using UnityEngine;

[InitializeOnLoad]
public static class CarInteractionExporter
{
	const string kExporterVersion = "1";
	const string kPackFolder = "Assets/CarInteractionAnims/Animations";
	const string kRiderModel = "Assets/Malbers Animations/Horse AnimSet Pro/7 - Models/CowBoy/Rider.FBX";
	const int kExpectedClips = 110;

	struct ClipSpec
	{
		public string path;
		public string clip;
		public string stem;
		public string category;
		public bool loop;

		public ClipSpec(string path, string clip, string stem, string category, bool loop)
		{
			this.path = path;
			this.clip = clip;
			this.stem = stem;
			this.category = category;
			this.loop = loop;
		}
	}

	static CarInteractionExporter()
	{
		EditorApplication.delayCall += ExportIfNeeded;
	}

	[MenuItem("Tools/Car Interaction/Export FNV clips")]
	public static void ExportNow()
	{
		Export(true);
	}

	static void ExportIfNeeded()
	{
		if (EditorApplication.isCompiling || EditorApplication.isUpdating)
		{
			EditorApplication.delayCall += ExportIfNeeded;
			return;
		}
		try
		{
			if (!ExportIsFresh()) Export(true);
		}
		catch (Exception exception)
		{
			Debug.LogException(exception);
		}
	}

	static ClipSpec[] FindClips()
	{
		var specs = new List<ClipSpec>();
		foreach (string guid in AssetDatabase.FindAssets("t:Model", new[] { kPackFolder }))
		{
			string path = AssetDatabase.GUIDToAssetPath(guid);
			if (!path.EndsWith(".fbx", StringComparison.OrdinalIgnoreCase)) continue;
			string stem = Path.GetFileNameWithoutExtension(path);
			if (stem.EndsWith("_Sedan", StringComparison.OrdinalIgnoreCase)) continue;
			ModelImporter importer = AssetImporter.GetAtPath(path) as ModelImporter;
			if (!importer || importer.animationType != ModelImporterAnimationType.Human)
			{
				throw new InvalidOperationException("character FBX is not Humanoid: " + path);
			}
			AnimationClip[] clips = AssetDatabase.LoadAllAssetsAtPath(path)
				.OfType<AnimationClip>()
				.Where(clip => !clip.name.StartsWith("__preview__", StringComparison.Ordinal))
				.ToArray();
			if (clips.Length != 1)
			{
				throw new InvalidOperationException(path + " has " + clips.Length + " clips; expected 1");
			}
			string relative = path.Substring(kPackFolder.Length).TrimStart('/');
			string category = Path.GetDirectoryName(relative).Replace('\\', '/');
			specs.Add(new ClipSpec(path, clips[0].name, stem, category,
				LoopTime(importer, clips[0].name)));
		}
		specs.Sort((left, right) => string.Compare(left.stem, right.stem,
			StringComparison.OrdinalIgnoreCase));
		if (specs.Count != kExpectedClips)
		{
			throw new InvalidOperationException("expected " + kExpectedClips
				+ " Car Interaction character clips, found " + specs.Count);
		}
		string duplicate = specs.GroupBy(spec => SafeName(spec.stem),
			StringComparer.OrdinalIgnoreCase)
			.Where(group => group.Count() > 1)
			.Select(group => group.Key)
			.FirstOrDefault();
		if (duplicate != null) throw new InvalidOperationException(
			"duplicate Car Interaction source stem: " + duplicate);
		return specs.ToArray();
	}

	static bool LoopTime(ModelImporter importer, string clipName)
	{
		ModelImporterClipAnimation[] settings = importer.clipAnimations;
		if (settings == null || settings.Length == 0) settings = importer.defaultClipAnimations;
		ModelImporterClipAnimation[] matches = settings
			.Where(setting => setting.name == clipName || setting.takeName == clipName)
			.ToArray();
		if (matches.Length == 1) return matches[0].loopTime;
		if (settings.Length == 1) return settings[0].loopTime;
		throw new InvalidOperationException("could not resolve loop setting: "
			+ importer.assetPath + " :: " + clipName);
	}

	static void Export(bool force)
	{
		ClipSpec[] specs = FindClips();
		string directory = OutputDirectory();
		Directory.CreateDirectory(directory);
		var outputs = new List<string>();
		foreach (ClipSpec spec in specs)
		{
			AnimationClip clip = LoadClip(spec);
			string file = SafeName(spec.stem) + ".json";
			string output = Path.Combine(directory, file);
			if (force || !CompleteJson(output)) BakeClip(clip, spec.path, output);
			outputs.Add(file);
		}
		var manifest = new StringBuilder();
		manifest.Append("{\"schema\":\"car-interaction-fnv-unity-export-v1\",\"fingerprint\":");
		AppendString(manifest, InputFingerprint(specs));
		manifest.Append(",\"clips\":[");
		for (int i = 0; i < specs.Length; i++)
		{
			if (i > 0) manifest.Append(',');
			AnimationClip clip = LoadClip(specs[i]);
			manifest.Append("{\"file\":");
			AppendString(manifest, outputs[i]);
			manifest.Append(",\"clip\":");
			AppendString(manifest, specs[i].clip);
			manifest.Append(",\"stem\":");
			AppendString(manifest, specs[i].stem);
			manifest.Append(",\"source\":");
			AppendString(manifest, specs[i].path);
			manifest.Append(",\"category\":");
			AppendString(manifest, specs[i].category);
			manifest.Append(",\"loop\":").Append(specs[i].loop ? "true" : "false");
			manifest.Append(",\"fps\":").Append(Float(clip.frameRate > 0 ? clip.frameRate : 30f));
			manifest.Append(",\"length\":").Append(Float(clip.length)).Append('}');
		}
		manifest.Append("]}");
		WriteAtomic(Path.Combine(directory, "manifest.json"), manifest.ToString());
		Debug.Log("Car Interaction FNV export complete: " + specs.Length
			+ " character clips in " + directory);
	}

	static bool ExportIsFresh()
	{
		ClipSpec[] specs = FindClips();
		string directory = OutputDirectory();
		string manifest = Path.Combine(directory, "manifest.json");
		if (!CompleteJson(manifest)) return false;
		string fingerprint = "\"fingerprint\":\"" + InputFingerprint(specs) + "\"";
		if (!File.ReadAllText(manifest).Contains(fingerprint)) return false;
		return specs.All(spec => CompleteJson(
			Path.Combine(directory, SafeName(spec.stem) + ".json")));
	}

	static string InputFingerprint(IEnumerable<ClipSpec> specs)
	{
		var values = new List<string>
		{
			kExporterVersion,
			AssetDatabase.GetAssetDependencyHash(kRiderModel).ToString(),
		};
		foreach (ClipSpec spec in specs)
		{
			values.Add(spec.path);
			values.Add(spec.clip);
			values.Add(spec.stem);
			values.Add(spec.category);
			values.Add(spec.loop.ToString());
			values.Add(AssetDatabase.GetAssetDependencyHash(spec.path).ToString());
		}
		string script = AssetDatabase.FindAssets("CarInteractionExporter t:MonoScript")
			.Select(AssetDatabase.GUIDToAssetPath)
			.FirstOrDefault(path => Path.GetFileNameWithoutExtension(path) == "CarInteractionExporter");
		if (!string.IsNullOrEmpty(script))
		{
			values.Add(AssetDatabase.GetAssetDependencyHash(script).ToString());
		}
		return Hash128.Compute(string.Join("|", values)).ToString();
	}

	static AnimationClip LoadClip(ClipSpec spec)
	{
		AnimationClip clip = AssetDatabase.LoadAllAssetsAtPath(spec.path)
			.OfType<AnimationClip>()
			.SingleOrDefault(asset => asset.name == spec.clip);
		if (!clip) throw new InvalidOperationException(
			"clip not found: " + spec.path + " :: " + spec.clip);
		return clip;
	}

	static void BakeClip(AnimationClip clip, string sourcePath, string output)
	{
		GameObject source = AssetDatabase.LoadAssetAtPath<GameObject>(kRiderModel);
		if (!source) throw new InvalidOperationException("rider model not found: " + kRiderModel);
		GameObject instance = UnityEngine.Object.Instantiate(source);
		instance.name = "CarInteractionExport";
		instance.hideFlags = HideFlags.HideAndDontSave;
		instance.transform.SetPositionAndRotation(Vector3.zero, Quaternion.identity);
		instance.transform.localScale = Vector3.one;
		try
		{
			Animator animator = instance.GetComponentInChildren<Animator>();
			if (!animator) throw new InvalidOperationException("rider model has no Animator");
			if (!animator.avatar)
			{
				animator.avatar = AssetDatabase.LoadAllAssetsAtPath(kRiderModel)
					.OfType<Avatar>().FirstOrDefault();
			}
			if (!animator.avatar || !animator.avatar.isValid || !animator.avatar.isHuman)
			{
				throw new InvalidOperationException("rider model has no valid Humanoid avatar");
			}
			Transform[] bones = animator.GetComponentsInChildren<Transform>(true)
				.Where(transform => transform.name.StartsWith("R_", StringComparison.Ordinal)
					&& transform.name != "R_Footsteps")
				.ToArray();
			if (bones.Length != 53) throw new InvalidOperationException(
				"expected 53 R_ bones, found " + bones.Length);
			if (bones.Select(transform => transform.name).Distinct().Count() != bones.Length)
			{
				throw new InvalidOperationException("rider skeleton has duplicate bone names");
			}
			Matrix4x4[] rest = bones.Select(transform => transform.localToWorldMatrix).ToArray();
			float fps = clip.frameRate > 0 ? clip.frameRate : 30f;
			int frames = Mathf.Max(2, Mathf.RoundToInt(clip.length * fps) + 1);
			var contents = new StringBuilder(1 << 22);
			contents.Append("{\"schema\":\"hap-fnv-matrix-animation-v1\",\"action\":");
			AppendString(contents, clip.name);
			contents.Append(",\"source\":");
			AppendString(contents, sourcePath);
			contents.Append(",\"fps\":").Append(Float(fps));
			contents.Append(",\"length\":").Append(Float(clip.length));
			contents.Append(",\"rest\":");
			AppendPose(contents, bones, rest);
			contents.Append(",\"frames\":[");
			AnimationMode.StartAnimationMode();
			try
			{
				for (int frame = 0; frame < frames; frame++)
				{
					float time = Mathf.Min(clip.length, frame / fps);
					AnimationMode.BeginSampling();
					AnimationMode.SampleAnimationClip(animator.gameObject, clip, time);
					AnimationMode.EndSampling();
					if (frame > 0) contents.Append(',');
					AppendPose(contents, bones,
						bones.Select(transform => transform.localToWorldMatrix).ToArray());
				}
			}
			finally
			{
				AnimationMode.StopAnimationMode();
			}
			contents.Append("]}");
			WriteAtomic(output, contents.ToString());
		}
		finally
		{
			UnityEngine.Object.DestroyImmediate(instance);
		}
	}

	static void AppendPose(StringBuilder contents, Transform[] bones, Matrix4x4[] matrices)
	{
		contents.Append('{');
		for (int i = 0; i < bones.Length; i++)
		{
			if (i > 0) contents.Append(',');
			AppendString(contents, bones[i].name);
			contents.Append(':');
			AppendMatrix(contents, matrices[i]);
		}
		contents.Append('}');
	}

	static void AppendMatrix(StringBuilder contents, Matrix4x4 matrix)
	{
		contents.Append('[');
		for (int row = 0; row < 4; row++)
		{
			if (row > 0) contents.Append(',');
			contents.Append('[');
			for (int column = 0; column < 4; column++)
			{
				if (column > 0) contents.Append(',');
				contents.Append(Float(matrix[row, column]));
			}
			contents.Append(']');
		}
		contents.Append(']');
	}

	static void AppendString(StringBuilder contents, string value)
	{
		contents.Append('"').Append(value.Replace("\\", "\\\\").Replace("\"", "\\\""))
			.Append('"');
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
		return Path.GetFullPath(Path.Combine(Application.dataPath,
			"../CarInteractionExports/vol01"));
	}
}
