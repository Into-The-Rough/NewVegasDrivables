#pragma once
#include <cstdint>
#include <cstdlib>
#include <string>
#include <utility>
#include <vector>

//just enough json to read scenarios and statics files
namespace Sim {
	struct Json {
		enum class Type : uint8_t {
			Null,
			Bool,
			Number,
			String,
			Array,
			Object
		};
		Type type = Type::Null;
		bool flag = false;
		double number = 0;
		std::string text;
		std::vector<Json> items;
		std::vector<std::pair<std::string, Json>> fields;

		const Json* Get(const char* key) const
		{
			for (const auto& f : fields)
				if (f.first == key) return &f.second;
			return nullptr;
		}

		bool Has(const char* key) const
		{
			const Json* j = Get(key);
			return j && j->type != Type::Null;
		}

		double Num(const char* key, double fallback) const
		{
			const Json* j = Get(key);
			return j && j->type == Type::Number ? j->number : fallback;
		}

		bool Bool(const char* key, bool fallback) const
		{
			const Json* j = Get(key);
			return j && j->type == Type::Bool ? j->flag : fallback;
		}

		std::string Str(const char* key, const char* fallback) const
		{
			const Json* j = Get(key);
			return j && j->type == Type::String ? j->text : std::string(fallback);
		}
	};

	class JsonReader {
	public:
		explicit JsonReader(const std::string& source) : s(source) {}

		bool Read(Json& out)
		{
			bool ok = Value(out);
			Space();
			return ok && p == s.size();
		}

	private:
		const std::string& s;
		size_t p = 0;

		void Space()
		{
			while (p < s.size() && (s[p] == ' ' || s[p] == '\t' || s[p] == '\n' || s[p] == '\r')) ++p;
		}

		bool Literal(const char* word)
		{
			size_t n = 0;
			while (word[n]) ++n;
			if (s.compare(p, n, word) != 0) return false;
			p += n;
			return true;
		}

		bool String(std::string& out)
		{
			if (s[p] != '"') return false;
			++p;
			while (p < s.size() && s[p] != '"') {
				char c = s[p++];
				if (c == '\\' && p < s.size()) {
					char e = s[p++];
					if (e == 'n') c = '\n';
					else if (e == 't') c = '\t';
					else if (e == 'u') {
						c = '?';
						p += 4;
					} else c = e;
				}
				out.push_back(c);
			}
			if (p >= s.size()) return false;
			++p;
			return true;
		}

		bool Value(Json& out)
		{
			Space();
			if (p >= s.size()) return false;
			char c = s[p];
			if (c == '{') {
				out.type = Json::Type::Object;
				++p;
				Space();
				if (p < s.size() && s[p] == '}') {
					++p;
					return true;
				}
				for (;;) {
					Space();
					std::string key;
					if (p >= s.size() || !String(key)) return false;
					Space();
					if (p >= s.size() || s[p] != ':') return false;
					++p;
					out.fields.emplace_back(std::move(key), Json{});
					if (!Value(out.fields.back().second)) return false;
					Space();
					if (p < s.size() && s[p] == ',') {
						++p;
						continue;
					}
					if (p < s.size() && s[p] == '}') {
						++p;
						return true;
					}
					return false;
				}
			}
			if (c == '[') {
				out.type = Json::Type::Array;
				++p;
				Space();
				if (p < s.size() && s[p] == ']') {
					++p;
					return true;
				}
				for (;;) {
					out.items.emplace_back();
					if (!Value(out.items.back())) return false;
					Space();
					if (p < s.size() && s[p] == ',') {
						++p;
						continue;
					}
					if (p < s.size() && s[p] == ']') {
						++p;
						return true;
					}
					return false;
				}
			}
			if (c == '"') {
				out.type = Json::Type::String;
				return String(out.text);
			}
			if (Literal("true")) {
				out.type = Json::Type::Bool;
				out.flag = true;
				return true;
			}
			if (Literal("false")) {
				out.type = Json::Type::Bool;
				return true;
			}
			if (Literal("null")) return true;
			char* end = nullptr;
			out.number = std::strtod(s.c_str() + p, &end);
			if (end == s.c_str() + p) return false;
			out.type = Json::Type::Number;
			p = size_t(end - s.c_str());
			return true;
		}
	};
}
