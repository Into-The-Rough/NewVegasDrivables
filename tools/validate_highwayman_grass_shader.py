#!/usr/bin/env python3
"""assemble the Highwayman grass trim into every FNV grass vertex shader."""
import argparse
import ctypes
import math
import re
import struct
from pathlib import Path


BLOCK = """    mov r8.xyz, {position}
    mov r8.w, c254.w
    dp4 r9.x, r8, c250
    dp4 r9.y, r8, c251
    dp4 r9.z, r8, c252
    abs r9.xy, r9
    add r9.xy, r9, -c253
    max r9.xy, r9, c255.x
    mul r8.xy, r9, r9
    add r8.x, r8.x, r8.y
    slt r8.x, r8.x, c253.w
    slt r8.y, c253.z, r9.z
    mul r8.x, r8.x, r8.y
    add r9.z, r9.z, -c253.z
    mul r9.z, r9.z, r8.x
    mad {position}.xyz, r9.z, c254, {position}
"""


def parse_package(path):
	data = path.read_bytes()
	version, count, _ = struct.unpack_from("<III", data, 0)
	if version != 100:
		raise RuntimeError(f"{path}: shader package version is {version}")
	offset = 12
	entries = {}
	for _ in range(count):
		name = data[offset:offset + 0x100].split(b"\xfd")[0].split(b"\0")[0].decode("ascii")
		size = struct.unpack_from("<I", data, offset + 0x100)[0]
		entries[name] = data[offset + 0x104:offset + 0x104 + size]
		offset += 0x104 + size
	return entries


class D3DX:
	def __init__(self):
		self.dll = ctypes.WinDLL("d3dx9_38.dll")

	@staticmethod
	def buffer_bytes(pointer):
		if not pointer:
			return b""
		vtable = ctypes.cast(pointer,
			ctypes.POINTER(ctypes.POINTER(ctypes.c_void_p))).contents
		get_pointer = ctypes.WINFUNCTYPE(ctypes.c_void_p, ctypes.c_void_p)(vtable[3])
		get_size = ctypes.WINFUNCTYPE(ctypes.c_ulong, ctypes.c_void_p)(vtable[4])
		return ctypes.string_at(get_pointer(pointer), get_size(pointer))

	@staticmethod
	def release(pointer):
		if not pointer:
			return
		vtable = ctypes.cast(pointer,
			ctypes.POINTER(ctypes.POINTER(ctypes.c_void_p))).contents
		ctypes.WINFUNCTYPE(ctypes.c_ulong, ctypes.c_void_p)(vtable[2])(pointer)

	def disassemble(self, bytecode):
		buffer = ctypes.create_string_buffer(bytecode)
		output = ctypes.c_void_p()
		result = self.dll.D3DXDisassembleShader(
			ctypes.cast(buffer, ctypes.POINTER(ctypes.c_uint32)), 0, None,
			ctypes.byref(output))
		if result != 0:
			raise RuntimeError(f"D3DXDisassembleShader returned 0x{result & 0xffffffff:08X}")
		try:
			return self.buffer_bytes(output).decode("ascii")
		finally:
			self.release(output)

	def assemble(self, source):
		code = ctypes.c_void_p()
		errors = ctypes.c_void_p()
		encoded = source.encode("ascii")
		result = self.dll.D3DXAssembleShader(encoded, len(encoded), None, None, 0,
			ctypes.byref(code), ctypes.byref(errors))
		try:
			if result != 0:
				message = self.buffer_bytes(errors).decode("ascii", errors="replace")
				raise RuntimeError(message.strip())
			return self.buffer_bytes(code)
		finally:
			self.release(errors)
			self.release(code)


def patch_shader(text):
	if "mov r8.w, c254.w" in text and "dp4 r9.z, r8, c252" in text:
		return text
	if any(register in text for register in
			("c250", "c251", "c252", "c253", "c254", "c255")):
		return None
	if re.search(r"\br[89](?:\.|\b)", text):
		return None
	lines = text.splitlines()
	anchor = -1
	position = None
	last_transform = (-1, None)
	for index, line in enumerate(lines):
		match = re.match(r"\s*add (r\d+)\.xyz, .*, c20\[a0\.x\]\s*$", line)
		if match:
			anchor, position = index, match.group(1)
		match = re.match(r"\s*dp4 \S+, c(?:9|10|11|12), (r\d+)", line)
		if match:
			last_transform = index, match.group(1)
	if anchor < 0 or last_transform[0] < anchor or last_transform[1] != position:
		return None
	lines[anchor + 1:anchor + 1] = BLOCK.format(position=position).splitlines()
	return "\n".join(lines) + "\n"


def dot(left, right):
	return sum(a * b for a, b in zip(left, right))


def matrix_vector(matrix, vector):
	return [dot(row, vector) for row in matrix]


def transpose(matrix):
	return list(map(list, zip(*matrix)))


def matrix_multiply(left, right):
	columns = transpose(right)
	return [[dot(row, column) for column in columns] for row in left]


def validate_transform_math():
	yaw = 0.73
	pitch = -0.19
	roll = 0.11
	rotation_z = [
		[math.cos(yaw), -math.sin(yaw), 0.0],
		[math.sin(yaw), math.cos(yaw), 0.0],
		[0.0, 0.0, 1.0],
	]
	rotation_y = [
		[math.cos(pitch), 0.0, math.sin(pitch)],
		[0.0, 1.0, 0.0],
		[-math.sin(pitch), 0.0, math.cos(pitch)],
	]
	rotation_x = [
		[1.0, 0.0, 0.0],
		[0.0, math.cos(roll), -math.sin(roll)],
		[0.0, math.sin(roll), math.cos(roll)],
	]
	vehicle_rotation = matrix_multiply(matrix_multiply(rotation_z, rotation_y), rotation_x)
	batch_rotation = [
		[math.cos(pitch), 0.0, math.sin(pitch)],
		[0.0, 1.0, 0.0],
		[-math.sin(pitch), 0.0, math.cos(pitch)],
	]
	vehicle_scale = 1.35
	batch_scale = 0.8
	vehicle_origin = [310.0, -720.0, 95.0]
	axis_x, axis_y, axis_z = transpose(vehicle_rotation)
	centre = [vehicle_origin[i] + axis_x[i] * -32.02 * vehicle_scale for i in range(3)]
	batch_origin = [125.0, -402.0, 31.0]
	basis = [[batch_rotation[row][column] * batch_scale for row in range(3)]
		for column in range(3)]
	offset = [batch_origin[i] - centre[i] for i in range(3)]
	x_plane = [dot(column, axis_x) / vehicle_scale for column in basis]
	x_plane.append(dot(offset, axis_x) / vehicle_scale)
	y_plane = [dot(column, axis_y) / vehicle_scale for column in basis]
	y_plane.append(dot(offset, axis_y) / vehicle_scale)
	z_plane = [dot(column, axis_z) / vehicle_scale for column in basis]
	z_plane.append(dot(offset, axis_z) / vehicle_scale)
	vehicle_local_source = [15.0, -8.0, 40.0]
	world = matrix_vector(vehicle_rotation,
		[value * vehicle_scale for value in vehicle_local_source])
	world = [vehicle_origin[i] + world[i] for i in range(3)]
	point = matrix_vector(transpose(batch_rotation),
		[world[i] - batch_origin[i] for i in range(3)])
	point = [value / batch_scale for value in point]
	world = matrix_vector(batch_rotation, point)
	world = [batch_origin[i] + world[i] * batch_scale for i in range(3)]
	vehicle_local = matrix_vector(transpose(vehicle_rotation),
		[world[i] - centre[i] for i in range(3)])
	vehicle_local = [value / vehicle_scale for value in vehicle_local]
	shader_point = point + [1.0]
	if not math.isclose(dot(shader_point, x_plane), vehicle_local[0], abs_tol=1e-5):
		raise RuntimeError("x-plane transform disagrees with direct inverse")
	if not math.isclose(dot(shader_point, y_plane), vehicle_local[1], abs_tol=1e-5):
		raise RuntimeError("y-plane transform disagrees with direct inverse")
	if not math.isclose(dot(shader_point, z_plane), vehicle_local[2], abs_tol=1e-5):
		raise RuntimeError("z-plane transform disagrees with direct inverse")
	cap_z = 15.0
	excess = vehicle_local[2] - cap_z
	drop_scale = vehicle_scale / axis_z[2]
	lower = [-drop_scale * batch_rotation[2][axis] / batch_scale for axis in range(3)]
	trimmed_point = [point[i] + lower[i] * excess for i in range(3)]
	trimmed_world = matrix_vector(batch_rotation, trimmed_point)
	trimmed_world = [batch_origin[i] + trimmed_world[i] * batch_scale for i in range(3)]
	trimmed_local = matrix_vector(transpose(vehicle_rotation),
		[trimmed_world[i] - vehicle_origin[i] for i in range(3)])
	trimmed_local = [value / vehicle_scale for value in trimmed_local]
	if not math.isclose(trimmed_local[2], cap_z, abs_tol=1e-5):
		raise RuntimeError(f"trimmed local Z becomes {trimmed_local[2]}")
	if any(not math.isclose(trimmed_world[i], world[i], abs_tol=1e-5) for i in (0, 1)):
		raise RuntimeError("trim moved the vertex laterally in world space")
	print("transform math: direct inverse and underside height trim PASS")


def validate_set(d3dx, entries, label):
	failures = []
	matched = 0
	for name, bytecode in sorted(entries.items()):
		if not re.match(r"^GRASS2(?:3x)?\d{3}\.vso$", name, re.IGNORECASE):
			continue
		matched += 1
		try:
			patched = patch_shader(d3dx.disassemble(bytecode))
			if patched is None:
				raise RuntimeError("pattern or r8/r9 conflict")
			d3dx.assemble(patched)
		except Exception as error:
			failures.append(f"{label}/{name}: {error}")
	print(f"{label}: assembled {matched - len(failures)}/{matched}")
	return matched, failures


def main():
	parser = argparse.ArgumentParser()
	parser.add_argument("--package", required=True, type=Path)
	parser.add_argument("--extra-bytecode", type=Path)
	args = parser.parse_args()
	validate_transform_math()
	d3dx = D3DX()
	sets = [(args.package.name, parse_package(args.package))]
	if args.extra_bytecode:
		sets.append((args.extra_bytecode.name, {
			path.name: path.read_bytes()
			for path in args.extra_bytecode.glob("GRASS*.vso")
		}))
	failures = []
	for label, entries in sets:
		matched, rejected = validate_set(d3dx, entries, label)
		if matched != 48:
			failures.append(f"{label}: found {matched} grass vertex shaders, expected 48")
		failures.extend(rejected)
	if failures:
		raise RuntimeError("\n".join(failures))


if __name__ == "__main__":
	main()
