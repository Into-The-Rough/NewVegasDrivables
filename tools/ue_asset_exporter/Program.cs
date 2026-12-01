using CUE4Parse.FileProvider;
using CUE4Parse.UE4.Assets.Exports.Animation;
using CUE4Parse.UE4.Assets.Exports.SkeletalMesh;
using CUE4Parse.UE4.Versions;
using CUE4Parse_Conversion;
using CUE4Parse_Conversion.Animations;
using CUE4Parse_Conversion.Meshes;
using Newtonsoft.Json;

if (args.Length != 2)
{
	Console.Error.WriteLine("usage: ue_asset_exporter <content root> <output directory>");
	return 2;
}

var input = Path.GetFullPath(args[0]);
var output = Path.GetFullPath(args[1]);
var provider = new DefaultFileProvider(
	input,
	SearchOption.AllDirectories,
	new VersionContainer(EGame.GAME_UE5_8),
	StringComparer.OrdinalIgnoreCase);
provider.Initialize();

var packageCount = 0;
var animationCount = 0;
var dataModelCount = 0;
var skeletonCount = 0;
var meshCount = 0;
var exportedCount = 0;
var failures = new List<string>();
var probeName = Environment.GetEnvironmentVariable("UE_ASSET_PROBE");
var outputDirectory = Directory.CreateDirectory(output);
var options = new ExporterOptions
{
	MeshFormat = EMeshFormat.UEFormat,
	AnimFormat = EAnimFormat.UEFormat,
	ExportMaterials = false,
	ExportMorphTargets = false,
	SocketFormat = ESocketFormat.Bone,
};

foreach (var packageFile in provider.Files.Values.OrderBy(file => file.Path))
{
	if (!packageFile.Path.EndsWith(".uasset", StringComparison.OrdinalIgnoreCase))
		continue;
	try
	{
		if (!provider.TryLoadPackage(packageFile, out var package))
		{
			failures.Add($"load failed: {packageFile.Path}");
			continue;
		}
		packageCount++;
		var exports = package.GetExports();
		if (!string.IsNullOrEmpty(probeName) && packageFile.Path.Contains(probeName, StringComparison.OrdinalIgnoreCase))
		{
			var probePath = Path.Combine(output, "probe.json");
			await File.WriteAllTextAsync(probePath, JsonConvert.SerializeObject(exports, Formatting.Indented));
			Console.WriteLine($"wrote probe for {packageFile.Path}");
		}
		foreach (var export in exports)
		{
			if (export.ExportType == "AnimDataModel")
			{
				var contentIndex = packageFile.Path.IndexOf("Content/", StringComparison.OrdinalIgnoreCase);
				var relativePath = contentIndex >= 0 ? packageFile.Path[contentIndex..] : packageFile.Path;
				var jsonPath = Path.ChangeExtension(Path.Combine(output, "raw", relativePath), ".anim.json");
				Directory.CreateDirectory(Path.GetDirectoryName(jsonPath)!);
				await File.WriteAllTextAsync(jsonPath, JsonConvert.SerializeObject(export, Formatting.None));
				dataModelCount++;
				continue;
			}
			var selected = false;
			switch (export)
			{
				case UAnimSequence:
					animationCount++;
					break;
				case USkeleton skeleton:
					skeletonCount++;
					selected = true;
					break;
				case USkeletalMesh mesh:
					meshCount++;
					break;
			}
			if (!selected)
				continue;
			try
			{
				var exporter = new Exporter(export, options);
				if (exporter.TryWriteToDir(outputDirectory, out _, out var savedPath))
				{
					exportedCount++;
					if (exportedCount % 10 == 0)
						Console.WriteLine($"exported {exportedCount} assets");
				}
				else
				{
					failures.Add($"export failed: {export.GetPathName()} -> {savedPath}");
				}
			}
			catch (Exception exception)
			{
				failures.Add($"export failed: {export.GetPathName()}: {exception.GetType().Name}: {exception.Message}");
			}
		}
	}
	catch (Exception exception)
	{
		failures.Add($"{packageFile.Path}: {exception.GetType().Name}: {exception.Message}");
	}
}

Console.WriteLine(
	$"loaded {packageCount} packages; wrote {dataModelCount}/{animationCount} raw animations, " +
	$"{skeletonCount} skeletons, {meshCount} skeletal meshes");

Directory.CreateDirectory(output);
await File.WriteAllLinesAsync(Path.Combine(output, "failures.txt"), failures);
Console.WriteLine($"finished with {exportedCount} exports and {failures.Count} failures");
return failures.Count == 0 ? 0 : 1;
