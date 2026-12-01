#include "../dynamics/BodyDent.h"
#include <cassert>
#include <cstdio>
#include <fstream>
#include <vector>
#include <array>
#include <cstdint>

struct Mesh {
	std::vector<BodyDent::Vector> vertices,normals,binormals,tangents;
	std::vector<std::array<uint16_t,3>> faces;
};

int main(int argc,char** argv)
{
	assert(argc==2);std::ifstream file(argv[1],std::ios::binary);assert(file);
	uint32_t count=0;file.read((char*)&count,4);assert(count==7);
	std::vector<Mesh> meshes(count);
	for(auto& mesh:meshes) {
		uint32_t vertices,faces;file.read((char*)&vertices,4);file.read((char*)&faces,4);
		assert(vertices&&vertices<=32768&&faces&&faces<=65535);
		for(auto array:{&mesh.vertices,&mesh.normals,&mesh.binormals,&mesh.tangents}) {
			array->resize(vertices);file.read((char*)array->data(),vertices*sizeof(BodyDent::Vector));
		}
		mesh.faces.resize(faces);file.read((char*)mesh.faces.data(),faces*6);
	}
	assert(file);
	using namespace BodyDent;
	const Vector hits[]={{345,15,130},{80,400,120},{80,-400,120},{25,255,118}};
	const Vector normals[]={{1,0,0},{0,0,1},{0,0,1},{0,0,1}};
	for(unsigned h=0;h<4;++h) {
		Field field;assert(Impact(kPlaneProfile,hits[h],normals[h],10,0,field));
		unsigned moved=0;float peak=0;
		for(auto& mesh:meshes) {
			std::vector<Vector> bent(mesh.vertices.size());
			for(unsigned i=0;i<mesh.vertices.size();++i) {
				auto p=Evaluate(mesh.vertices[i],field);bent[i]=p.position;
				auto delta=Add(p.position,mesh.vertices[i],-1);
				float distance=std::sqrt(Dot(delta,delta));if(distance>.001f)++moved;
				if(distance>peak)peak=distance;
				assert(p.determinant>=.25f&&distance<=10.001f);
				if(Dot(p.gradient,p.gradient)>0) {
					auto n=mesh.normals[i],b=mesh.binormals[i],t=mesh.tangents[i];
					assert(Frame(p,n,b,t)&&std::fabs(Dot(n,n)-1)<.0001f);
				}
			}
			for(auto face:mesh.faces) {
				unsigned a=face[0],b=face[1],c=face[2];
				assert(PreservesFace(mesh.vertices[a],mesh.vertices[b],mesh.vertices[c],bent[a],bent[b],bent[c]));
			}
		}
		std::printf("plane dent %u: moved %u vertices, peak %.2f gu\n",h,moved,peak);
		assert(moved>20&&peak>3);
	}
	std::puts("PASS serialized plane dent buffers: real fuselage/wing/flap geometry, positive Jacobians, transported frames and preserved triangle winding/area");
}
