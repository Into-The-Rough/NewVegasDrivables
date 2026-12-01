using System.Collections.Generic;
using System.Globalization;
using System.IO;
using System.Text;
using UnityEditor;
using UnityEngine;

public static class BakeHumanoidClips
{
	const string kPackFolder = "Assets/Parachute & Skydive Animation";
	const string kPrefabPath = kPackFolder + "/Assets/Prefabs/Armature.prefab";
	const float kFps = 30f;

	[MenuItem("Tools/Bake Parachute Clips")]
	public static void Bake()
	{
		var prefab = AssetDatabase.LoadAssetAtPath<GameObject>(kPrefabPath);
		if (!prefab) { Debug.LogError("prefab not found: " + kPrefabPath); return; }
		var outDir = Path.Combine(Path.GetDirectoryName(Application.dataPath), "BakedClips");
		Directory.CreateDirectory(outDir);
		var go = (GameObject)PrefabUtility.InstantiatePrefab(prefab);
		go.transform.position = Vector3.zero;
		go.transform.rotation = Quaternion.identity;
		var animator = go.GetComponentInChildren<Animator>();
		if (!animator) { Debug.LogError("no Animator on prefab"); Object.DestroyImmediate(go); return; }
		var bones = animator.GetComponentsInChildren<Transform>();
		WriteRest(bones, Path.Combine(outDir, "_rest.json"));
		var guids = AssetDatabase.FindAssets("t:AnimationClip", new[] { kPackFolder });
		int done = 0;
		AnimationMode.StartAnimationMode();
		try
		{
			foreach (var guid in guids)
			{
				var path = AssetDatabase.GUIDToAssetPath(guid);
				var clip = AssetDatabase.LoadAssetAtPath<AnimationClip>(path);
				if (!clip) continue;
				BakeClip(animator.gameObject, bones, clip, outDir);
				done++;
				EditorUtility.DisplayProgressBar("Baking", clip.name, done / (float)guids.Length);
			}
		}
		finally
		{
			AnimationMode.StopAnimationMode();
			EditorUtility.ClearProgressBar();
			Object.DestroyImmediate(go);
		}
		Debug.Log("baked " + done + " clips to " + outDir);
		EditorUtility.RevealInFinder(outDir);
	}

	static void BakeClip(GameObject go, Transform[] bones, AnimationClip clip, string outDir)
	{
		int frames = Mathf.Max(2, Mathf.CeilToInt(clip.length * kFps) + 1);
		var sb = new StringBuilder(1 << 20);
		sb.Append("{\"clip\":\"").Append(clip.name).Append("\",\"fps\":").Append(kFps)
			.Append(",\"length\":").Append(F(clip.length))
			.Append(",\"frames\":").Append(frames).Append(",\"bones\":{");
		var tracks = new List<StringBuilder>();
		foreach (var b in bones) tracks.Add(new StringBuilder(1 << 14));
		for (int f = 0; f < frames; f++)
		{
			float t = Mathf.Min(clip.length, f / kFps);
			AnimationMode.BeginSampling();
			AnimationMode.SampleAnimationClip(go, clip, t);
			AnimationMode.EndSampling();
			for (int i = 0; i < bones.Length; i++)
			{
				var tr = bones[i];
				var s = tracks[i];
				s.Append(f == 0 ? "[" : ",[");
				var p = tr.localPosition; var q = tr.localRotation;
				s.Append(F(p.x)).Append(',').Append(F(p.y)).Append(',').Append(F(p.z)).Append(',');
				s.Append(F(q.x)).Append(',').Append(F(q.y)).Append(',').Append(F(q.z)).Append(',').Append(F(q.w));
				s.Append(']');
			}
		}
		for (int i = 0; i < bones.Length; i++)
		{
			if (i > 0) sb.Append(',');
			sb.Append('\"').Append(BonePath(bones[i])).Append("\":[").Append(tracks[i]).Append(']');
		}
		sb.Append("}}");
		File.WriteAllText(Path.Combine(outDir, clip.name + ".json"), sb.ToString());
	}

	static void WriteRest(Transform[] bones, string path)
	{
		var sb = new StringBuilder(1 << 16);
		sb.Append("{\"bones\":{");
		for (int i = 0; i < bones.Length; i++)
		{
			var tr = bones[i];
			if (i > 0) sb.Append(',');
			var p = tr.localPosition; var q = tr.localRotation;
			sb.Append('\"').Append(BonePath(tr)).Append("\":[");
			sb.Append(F(p.x)).Append(',').Append(F(p.y)).Append(',').Append(F(p.z)).Append(',');
			sb.Append(F(q.x)).Append(',').Append(F(q.y)).Append(',').Append(F(q.z)).Append(',').Append(F(q.w));
			sb.Append(']');
		}
		sb.Append("}}");
		File.WriteAllText(path, sb.ToString());
	}

	static string BonePath(Transform t)
	{
		var parts = new List<string>();
		while (t != null) { parts.Insert(0, t.name); t = t.parent; }
		return string.Join("/", parts);
	}

	static string F(float v)
	{
		return v.ToString("R", CultureInfo.InvariantCulture);
	}
}
