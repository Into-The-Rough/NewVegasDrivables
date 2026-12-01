#pragma once

#include <string>
#include <vector>
#include <regex>
#include <sstream>

namespace TreeBendShader
{
	inline std::string Normal(const std::string& input)
	{
		return "    mov r6, "+input+"\n"
			"    rcp r10.x, r9.x\n"
			"    mul r6.xy, r6, r10.x\n"
			"    mul r10.y, r6.x, r9.y\n"
			"    mad r10.y, r6.y, r9.z, r10.y\n"
			"    add r6.z, r6.z, -r10.y\n"
			"    rcp r10.x, r9.w\n"
			"    mul r6.z, r6.z, r10.x\n"
			"    dp3 r10.x, r6, r6\n"
			"    rsq r10.x, r10.x\n"
			"    mul r6.xyz, r6, r10.x\n";
	}
	inline std::string Tangent(const std::string& input, const std::string& output)
	{
		return "    mov "+output+", "+input+"\n"
			"    mul "+output+".xy, "+input+", r9.x\n"
			"    mad "+output+".xy, "+input+".z, r9.yzzw, "+output+"\n"
			"    mul "+output+".z, "+input+".z, r9.w\n"
			"    dp3 r10.x, "+output+", "+output+"\n"
			"    rsq r10.x, r10.x\n"
			"    mul "+output+".xyz, "+output+", r10.x\n";
	}
	inline std::string Bend(const std::string& p, bool frame)
	{
		std::string out=
			"    max r10.x, "+p+".z, c92.x\n"
			"    mul r10.y, r10.x, c90.x\n"
			"    mov r11.x, c92.y\n"
			"    mad r10.z, r10.y, c91.x, r11.x\n"
			"    rcp r10.z, r10.z\n"
			"    mul r9.w, r10.z, r10.z\n"
			"    mul r10.z, r10.z, r10.x\n"
			"    add r10.z, r10.x, -r10.z\n"
			"    add r10.w, r10.x, c91.z\n"
			"    rcp r10.w, r10.w\n"
			"    mul r10.y, r10.y, c91.y\n"
			"    mul r10.y, r10.y, r10.w\n"
			"    add r9.x, r10.y, c92.y\n";
		if (frame) out+=
			"    mul r10.y, r10.w, r10.w\n"
			"    mul r10.y, r10.y, c91.z\n"
			"    mul r10.y, r10.y, c91.y\n"
			"    mul r10.y, r10.y, c90.x\n"
			"    mul r9.yz, "+p+".xxyw, r10.y\n"
			"    add r10.y, -r9.w, c92.y\n"
			"    mul r10.y, r10.y, c91.w\n"
			"    mad r9.yz, r10.y, c90, r9\n"
			"    slt r10.y, c92.x, "+p+".z\n"
			"    mul r9.yz, r9, r10.y\n";
		out+=
			"    mul r10.w, r10.z, c91.w\n"
			"    mul "+p+".xy, "+p+", r9.x\n"
			"    mad "+p+".xy, r10.w, c90.yzzw, "+p+"\n"
			"    add "+p+".z, "+p+".z, -r10.z\n";
		return out;
	}
	inline bool Patch(const std::string& text, bool leaf, std::string& output)
	{
		output.clear();
		std::vector<std::string> lines;
		std::istringstream stream(text);
		std::string line, position, normal, tangent, binormal, leafNormalRegister;
		int version=-1, anchor=-1, leafNormal=-1;
		bool used[9]{};
		const std::regex registers(R"(\b([rc])([0-9]+)\b)");
		const std::regex blend(R"(^    (?:mad (r[0-5]), \1, (?:v[0-9]+\.x, r[0-5]|r[0-5]\.x, v0)|lrp (r[0-5]), v[0-9]+\.x, r[0-5], r[0-5])$)");
		const std::regex declaration(R"(^    dcl_(normal|tangent|binormal) (v[0-9]+)$)");
		const std::regex normalise(R"(^    nrm (r[0-5])\.xyz, r[0-5]$)");
		const std::regex relative(R"(\bc([0-9]+)\[a0\.([xy])\])");
		while (std::getline(stream,line)) {
			while (!line.empty() && (line.back()=='\r' || line.back()=='\0' || line.back()==' ')) line.pop_back();
			if (line.empty() || line.find("//")!=std::string::npos) continue;
			if (lines.size()>=256) return false;
			for (std::sregex_iterator it(line.begin(),line.end(),registers),end;it!=end;++it) {
				int n=std::stoi((*it)[2]);
				if ((*it)[1]=="r") {
					if (n>=6 && n!=8) return false;
					used[n]=true;
				}
				else if (n>=90) return false;
			}
			if (line.find('[')!=std::string::npos) {
				std::smatch access;
				if (!std::regex_search(line,access,relative)) return false;
				int base=std::stoi(access[1]);
				bool known=leaf ? (base==34 && access[2]=="x") || (base>=18 && base<=21 && access[2]=="y")
					: base>=43 && base<=46 && access[2]=="x";
				if (!known) return false;
			}
			int i=(int)lines.size();
			if (line=="    vs_1_1" || line=="    vs_2_0") {
				if (version>=0) return false;
				version=i;
			}
			std::smatch match;
			if (std::regex_match(line,match,blend)) {
				if (anchor>=0) return false;
				anchor=i; position=match[1].matched ? match[1].str() : match[2].str();
			}
			if (std::regex_match(line,match,declaration)) {
				if (match[1]=="normal") normal=match[2];
				else if (match[1]=="tangent") tangent=match[2];
				else binormal=match[2];
			}
			if (leaf && std::regex_match(line,match,normalise)) {
				if (leafNormal>=0) return false;
				leafNormal=i; leafNormalRegister=match[1];
			}
			lines.push_back(line);
		}
		if (version!=0 || anchor<0 || (leaf && (leafNormal<=anchor || normal.empty()))
			|| (tangent.empty()!=binormal.empty()) || (!tangent.empty() && normal.empty())) return false;
		//lod flicker fix keeps clip position in r8 across lighting; preserve it outside our transported frame
		std::string clipRegister;
		if (used[8] && !binormal.empty()) {
			for (unsigned i=0;i<6;++i) if (!used[i]) { clipRegister="r"+std::to_string(i); break; }
			if (clipRegister.empty()) return false;
		}
		const std::regex clip(R"(\br8\b)");
		for (int i=0;i<(int)lines.size();++i) {
			line=lines[i];
			if (!clipRegister.empty()) line=std::regex_replace(line,clip,clipRegister);
			if (!leaf && i>anchor) {
				for (const auto& entry : {std::make_pair(normal,"r6"),std::make_pair(tangent,"r7"),std::make_pair(binormal,"r8")})
					if (!entry.first.empty()) line=std::regex_replace(line,std::regex("\\b"+entry.first+"\\b"),entry.second);
			}
			output+=line+"\n";
			if (i==version) output+="    def c91, 0.08, 0.2, 24, 0.7\n    def c92, 0, 1, 0, 0\n";
			if (i==anchor) {
				output+=Bend(position,!normal.empty());
				if (!leaf && !normal.empty()) output+=Normal(normal);
				if (!tangent.empty()) {
					output+=Tangent(tangent,"r7")+Tangent(binormal,"r8");
					//orthonormalize the transported frame while retaining its source handedness
					output+="    mul r11.xyz, r6.yzxw, r7.zxyw\n"
						"    mad r11.xyz, -r6.zxyw, r7.yzxw, r11\n"
						"    dp3 r10.x, r11, r8\n"
						"    sge r10.x, r10.x, c92.x\n"
						"    add r10.x, r10.x, r10.x\n"
						"    add r10.x, r10.x, -c92.y\n"
						"    mul r8.xyz, r11, r10.x\n";
				}
			}
			if (i==leafNormal) output+=Normal(leafNormalRegister)+"    mov "+leafNormalRegister+".xyz, r6\n";
		}
		return true;
	}
}
