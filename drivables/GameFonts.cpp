#include <Windows.h>
#include <d3d9.h>
#include <d3dx9.h>
#include "GameFonts.h"
#include "GameFiles.h"
#include "TexturePool.h"
#include "Log.h"

#include <cstdio>
#include <cstring>
#include <vector>

namespace Drivables::GameFonts
{
	constexpr uint32_t kFontManager = 0x11F33F8;
	constexpr uint32_t kFaceCount = 8;
	constexpr uint32_t kInfoPath = 0x04;
	constexpr uint32_t kInfoBuffer = 0x38;
	constexpr uint32_t kBufferTextureCount = 0x04;
	constexpr uint32_t kBufferTextureNames = 0x0C;
	constexpr uint32_t kTextureNameStride = 0x24;
	constexpr uint32_t kBufferGlyphs = 0x128;
	constexpr uint32_t kGlyphStride = 0x38;
	constexpr uint32_t kMaxTextures = 8;

	struct Glyph
	{
		float u0, v0, u1, v1;
		float width, height, advance, ascent;
		uint32_t texture;
	};

	struct Font
	{
		const void* info = nullptr;
		const void* buffer = nullptr;
		bool loaded = false;
		bool failed = false;
		float line = 0, ascent = 0, capAscent = 0;
		Glyph glyphs[256] = {};
		IDirect3DTexture9* textures[kMaxTextures] = {};
		uint32_t textureCount = 0;
	};

	static Font s_fonts[kFaceCount];
	static IDirect3DDevice9* s_device = nullptr;

	static void Unload(Font& font)
	{
		for (uint32_t i = 0; i < kMaxTextures; i++) {
			if (font.textures[i]) font.textures[i]->Release();
			font.textures[i] = nullptr;
		}
		font.textureCount = 0;
		font.loaded = false;
	}

	void SetDevice(void* device)
	{
		if (device == s_device) return;
		Release();
		s_device = (IDirect3DDevice9*)device;
	}

	void Release()
	{
		for (Font& font : s_fonts) {
			Unload(font);
			font.failed = false;
			font.info = font.buffer = nullptr;
		}
		s_device = nullptr;
	}

	//.tex is width, height, then 32-bit RGBA rows
	static IDirect3DTexture9* LoadTexture(const char* name)
	{
		char path[MAX_PATH];
		sprintf_s(path, "Textures\\Fonts\\%s.tex", name);
		std::vector<uint8_t> data;
		if (!GameFiles::Read(path, GameFiles::kTextures, data)) return nullptr;
		if (data.size() < 8) {
			Log("game fonts: truncated header: %s (%u bytes)", path, (unsigned)data.size());
			return nullptr;
		}
		uint32_t width = *(uint32_t*)&data[0], height = *(uint32_t*)&data[4];
		if (!width || !height || width > 4096 || height > 4096
			|| data.size() < 8 + (size_t)width * height * 4) {
			Log("game fonts: invalid atlas: %s (%ux%u, %u bytes)", path, width, height, (unsigned)data.size());
			return nullptr;
		}
		IDirect3DTexture9* texture = nullptr;
		HRESULT result = s_device->CreateTexture(width, height, 0, TextureUsage(), D3DFMT_A8R8G8B8, TexturePool(), &texture, nullptr);
		if (FAILED(result)) {
			Log("game fonts: texture creation failed: %s (HRESULT %08X)", path, (unsigned)result);
			return nullptr;
		}
		D3DLOCKED_RECT locked = {};
		result = texture->LockRect(0, &locked, nullptr, 0);
		if (FAILED(result)) {
			Log("game fonts: texture lock failed: %s (HRESULT %08X)", path, (unsigned)result);
			texture->Release();
			return nullptr;
		}
		const uint8_t* source = &data[8];
		for (uint32_t y = 0; y < height; y++) {
			uint8_t* row = (uint8_t*)locked.pBits + y * locked.Pitch;
			for (uint32_t x = 0; x < width; x++, source += 4, row += 4) {
				row[0] = source[2];
				row[1] = source[1];
				row[2] = source[0];
				row[3] = source[3];
			}
		}
		texture->UnlockRect(0);
		D3DXFilterTexture(texture, nullptr, 0, D3DX_FILTER_BOX);
		return texture;
	}

	static bool Load(Font& font, const uint8_t* info, const uint8_t* buffer)
	{
		font.info = info;
		font.buffer = buffer;
		font.failed = true;
		font.line = *(const float*)buffer;
		uint32_t textureCount = *(const uint32_t*)(buffer + kBufferTextureCount);
		if (font.line <= 0 || !textureCount || textureCount > kMaxTextures) return false;
		for (uint32_t i = 0; i < textureCount; i++) {
			char name[0x21] = {};
			memcpy(name, buffer + kBufferTextureNames + i * kTextureNameStride, 0x20);
			font.textures[i] = LoadTexture(name);
			if (!font.textures[i]) {
				Log("game fonts: atlas %s unavailable; using fallback font", name);
				Unload(font);
				return false;
			}
		}
		font.textureCount = textureCount;
		font.ascent = 0;
		for (uint32_t c = 0; c < 256; c++) {
			const float* f = (const float*)(buffer + kBufferGlyphs + c * kGlyphStride);
			//the index is stored as an integer in the shipped files, tolerate a float
			uint32_t index = *(const uint32_t*)f;
			if (index >= kMaxTextures) index = (uint32_t)f[0];
			Glyph& glyph = font.glyphs[c];
			glyph = { f[1], f[2], f[7], f[8], f[9], f[10], f[9] + f[12], f[13], index < textureCount ? index : 0 };
			if (c > 32 && glyph.ascent > font.ascent) font.ascent = glyph.ascent;
		}
		font.capAscent = font.glyphs['H'].ascent > 0 ? font.glyphs['H'].ascent : font.ascent;
		font.failed = false;
		font.loaded = true;
		const char* path = *(const char* const*)(info + kInfoPath);
		Log("game fonts: face loaded from %s, %u texture(s), line %.0f", path ? path : "?", textureCount, font.line);
		return true;
	}

	static Font* Get(Face face)
	{
		if (face < 1 || face > kFaceCount || !s_device) return nullptr;
		const uint8_t* const* infos = *(const uint8_t* const**)kFontManager;
		if (!infos) return nullptr;
		const uint8_t* info = infos[face - 1];
		const uint8_t* buffer = info ? *(const uint8_t* const*)(info + kInfoBuffer) : nullptr;
		Font& font = s_fonts[face - 1];
		if (!buffer) return nullptr;
		if (font.info != info || font.buffer != buffer) {
			Unload(font);
			Load(font, info, buffer);
		}
		return font.loaded ? &font : nullptr;
	}

	bool Ready(Face face)
	{
		return Get(face) != nullptr;
	}

	float CapCentre(Face face, float size)
	{
		Font* font = Get(face);
		if (!font) return 0;
		float scale = size / font->line;
		return (size - font->capAscent * scale) * 0.5f - (font->ascent - font->capAscent) * scale;
	}

	static const Glyph& GlyphFor(const Font& font, unsigned char c)
	{
		const Glyph& glyph = font.glyphs[c];
		//caps-only faces keep empty lowercase slots with a small advance, draw the capital instead
		if (glyph.width <= 0 && c >= 'a' && c <= 'z') return font.glyphs[c - 32];
		return glyph;
	}

	float Width(Face face, float size, const char* text, const char* end)
	{
		Font* font = Get(face);
		if (!font || !text) return 0;
		float scale = size / font->line, width = 0;
		for (const char* at = text; *at && at != end; at++)
			width += GlyphFor(*font, (unsigned char)*at).advance * scale;
		return width;
	}

	float Draw(ImDrawList* draw, Face face, float x, float y, float size, ImU32 color, const char* text,
		const char* end)
	{
		Font* font = Get(face);
		if (!font || !text) return 0;
		float scale = size / font->line;
		float baseline = y + font->ascent * scale;
		float pen = x;
		for (const char* at = text; *at && at != end; at++) {
			const Glyph& glyph = GlyphFor(*font, (unsigned char)*at);
			if (glyph.width > 0 && glyph.height > 0) {
				float top = baseline - glyph.ascent * scale;
				draw->AddImage((ImTextureID)(uintptr_t)font->textures[glyph.texture], ImVec2(pen, top),
					ImVec2(pen + glyph.width * scale, top + glyph.height * scale),
					ImVec2(glyph.u0, glyph.v0), ImVec2(glyph.u1, glyph.v1), color);
			}
			pen += glyph.advance * scale;
		}
		return pen - x;
	}

	//calls line(start, end) for each wrapped line
	template <typename Emit>
	static unsigned Wrap(Face face, float size, float width, const char* text, Emit line)
	{
		unsigned lines = 0;
		const char* start = text;
		while (start && *start) {
			const char* cut = nullptr;
			const char* at = start;
			while (*at && *at != '\n') {
				const char* next = at;
				while (*next && *next != ' ' && *next != '\n') next++;
				if (Width(face, size, start, next) > width && cut) break;
				cut = next;
				at = next;
				while (*at == ' ') at++;
			}
			if (!cut) cut = at;
			line(start, cut);
			lines++;
			start = cut;
			while (*start == ' ') start++;
			if (*start == '\n') start++;
		}
		return lines;
	}

	unsigned DrawWrapped(ImDrawList* draw, Face face, float x, float y, float size, float lineHeight,
		float width, ImU32 color, const char* text)
	{
		if (!Get(face) || !text) return 0;
		float row = y;
		return Wrap(face, size, width, text, [&](const char* start, const char* end) {
			Draw(draw, face, x, row, size, color, start, end);
			row += lineHeight;
		});
	}

	unsigned CountLines(Face face, float size, float width, const char* text)
	{
		if (!Get(face) || !text) return 0;
		return Wrap(face, size, width, text, [](const char*, const char*) {});
	}
}
