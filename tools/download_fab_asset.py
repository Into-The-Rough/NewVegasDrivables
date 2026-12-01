import argparse
import hashlib
import json
import os
import shutil
import urllib.request
from concurrent.futures import ThreadPoolExecutor, as_completed
from pathlib import Path

from legendary.models.chunk import Chunk
from legendary.models.manifest import Manifest


USER_AGENT = "EpicGamesLauncher/17.2.0-37553500+++Portal+Release-Live Windows/10.0.22631.1.256.64bit"


def request_json(url, token, body):
	request = urllib.request.Request(
		url,
		data=json.dumps(body).encode("utf-8"),
		headers={
			"Authorization": f"Bearer {token}",
			"Content-Type": "application/json",
			"User-Agent": USER_AGENT,
		},
	)
	with urllib.request.urlopen(request, timeout=30) as response:
		return json.load(response)


def request_bytes(url, timeout=60):
	request = urllib.request.Request(url, headers={"User-Agent": USER_AGENT})
	with urllib.request.urlopen(request, timeout=timeout) as response:
		return response.read()


def download_chunk(base_url, chunk, cache_dir):
	target = cache_dir / f"{chunk.guid_str}.chunk"
	if target.exists() and target.stat().st_size == chunk.file_size:
		return target, False
	data = request_bytes(f"{base_url.rstrip('/')}/{chunk.path}", timeout=120)
	if len(data) != chunk.file_size:
		raise RuntimeError(f"short chunk {chunk.guid_str}: {len(data)} != {chunk.file_size}")
	temporary = target.with_suffix(".tmp")
	temporary.write_bytes(data)
	os.replace(temporary, target)
	return target, True


def safe_output_path(root, filename):
	root = root.resolve()
	target = (root / filename).resolve()
	if root != target and root not in target.parents:
		raise RuntimeError(f"manifest path escapes output root: {filename}")
	return target


def assemble_files(manifest, output, cache_dir):
	chunk_data = {}
	for chunk in manifest.chunk_data_list.elements:
		path = cache_dir / f"{chunk.guid_str}.chunk"
		parsed = Chunk.read_buffer(path.read_bytes())
		chunk_data[chunk.guid] = parsed.data

	for index, file_manifest in enumerate(manifest.file_manifest_list.elements, 1):
		target = safe_output_path(output, file_manifest.filename)
		target.parent.mkdir(parents=True, exist_ok=True)
		digest = hashlib.sha1()
		with target.open("wb") as stream:
			for part in file_manifest.chunk_parts:
				data = chunk_data[part.guid][part.offset:part.offset + part.size]
				if len(data) != part.size:
					raise RuntimeError(f"short chunk part in {file_manifest.filename}")
				stream.write(data)
				digest.update(data)
		if digest.digest() != file_manifest.hash:
			raise RuntimeError(f"SHA1 mismatch: {file_manifest.filename}")
		if index % 20 == 0 or index == len(manifest.file_manifest_list.elements):
			print(f"assembled {index}/{len(manifest.file_manifest_list.elements)} files", flush=True)


def main():
	parser = argparse.ArgumentParser()
	parser.add_argument("--artifact-id", required=True)
	parser.add_argument("--namespace", required=True)
	parser.add_argument("--asset-id", required=True)
	parser.add_argument("--credentials", required=True)
	parser.add_argument("--output", required=True)
	parser.add_argument("--workers", type=int, default=8)
	parser.add_argument("--keep-chunks", action="store_true")
	args = parser.parse_args()

	credentials = json.loads(Path(args.credentials).read_text(encoding="utf-8"))
	token = credentials.get("access_token")
	if not token:
		raise RuntimeError("credentials do not contain an access token")

	response = request_json(
		f"https://www.fab.com/e/artifacts/{args.artifact_id}/manifest",
		token,
		{
			"item_id": args.asset_id,
			"namespace": args.namespace,
			"platform": "Windows",
		},
	)
	infos = response.get("downloadInfo", [])
	if not infos:
		raise RuntimeError("Fab returned no download manifest")
	info = infos[0]
	base_urls = info.get("distributionPointBaseUrls", [])
	points = info.get("distributionPoints", [])
	if not base_urls or not points:
		raise RuntimeError("Fab returned no distribution point")

	manifest_data = request_bytes(points[0]["manifestUrl"])
	if hashlib.sha1(manifest_data).hexdigest() != info["manifestHash"]:
		raise RuntimeError("manifest SHA1 mismatch")
	manifest = Manifest.read_all(manifest_data)
	output = Path(args.output)
	cache_dir = output / ".fab-download"
	cache_dir.mkdir(parents=True, exist_ok=True)
	(cache_dir / "asset.manifest").write_bytes(manifest_data)

	chunks = manifest.chunk_data_list.elements
	print(
		f"downloading {len(chunks)} chunks, "
		f"{sum(chunk.file_size for chunk in chunks) / 1024 / 1024:.1f} MiB",
		flush=True,
	)
	new_count = 0
	with ThreadPoolExecutor(max_workers=args.workers) as executor:
		futures = [executor.submit(download_chunk, base_urls[0], chunk, cache_dir) for chunk in chunks]
		for index, future in enumerate(as_completed(futures), 1):
			_, downloaded = future.result()
			new_count += int(downloaded)
			if index % 20 == 0 or index == len(futures):
				print(f"downloaded {index}/{len(futures)} chunks", flush=True)

	assemble_files(manifest, output, cache_dir)
	if not args.keep_chunks:
		manifest_copy = output / "FabAsset.manifest"
		shutil.copy2(cache_dir / "asset.manifest", manifest_copy)
		shutil.rmtree(cache_dir)
	print(
		f"complete: {len(manifest.file_manifest_list.elements)} files, "
		f"{sum(item.file_size for item in manifest.file_manifest_list.elements) / 1024 / 1024:.1f} MiB "
		f"({new_count} chunks fetched)",
		flush=True,
	)


if __name__ == "__main__":
	main()
